#include <ArduinoJson.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <StreamString.h>
#include <memory>
#include <time.h>
#include "config.h"
#include "storage.h"
#include "network.h"
#include "certs.h"
#include "frame_store.h"
#include "epd.h"

// Frequent active-state polling should resume the official server's TLS
// session when supported, rather than redo certificate/key exchange each time.
static BearSSL::Session backendSession;

void printMemory(const char *phase) {
    Serial.printf("[MEM] %s heap=%u maxblock=%u fragmentation=%u%%\n", phase,
                  ESP.getFreeHeap(), ESP.getMaxFreeBlockSize(), ESP.getHeapFragmentation());
}
// A hard limit also applies to unknown-length/chunked responses. HTTPClient does
// transfer decoding; we never mistake chunk framing for image bytes.
class BoundedSink final : public Stream {
    Print &destination;
    const size_t limit;
public:
    size_t written = 0;
    bool failed = false;
    BoundedSink(Print &target, size_t maximum) : destination(target), limit(maximum) {}
    size_t write(uint8_t byte) override { return write(&byte, 1); }
    size_t write(const uint8_t *bytes, size_t length) override {
        if (length > limit - written) { failed = true; return 0; }
        size_t n = destination.write(bytes, length); written += n;
        if (n != length) failed = true;
        yield(); return n;
    }
    int availableForWrite() override { return failed ? 0 : int(limit - written); }
    bool outputCanTimeout() override { return false; }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    void flush() override {}
};

class Request {
    // Member order makes HTTPClient die before its transport and trust anchors.
    std::unique_ptr<BearSSL::X509List> roots;
    std::unique_ptr<WiFiClient> transport;
    BearSSL::WiFiClientSecure *secureClient = nullptr;
public:
    HTTPClient http;
    ~Request() { http.end(); }
    bool begin(const String &url, bool authenticated = true, bool reuse = false) {
        Serial.printf("[HTTP] Begin %s time=%lld cpu=%uMHz can_yield=%d stack=%u\n",
                      url.substring(0, url.indexOf('/', 8)).c_str(),
                      static_cast<long long>(time(nullptr)), ESP.getCpuFreqMHz(),
                      can_yield(), ESP.getFreeContStack());
        printMemory("before transport");
        if (url.startsWith("https://")) {
            if (time(nullptr) < 1700000000) {
                Serial.println("[TLS] Waiting for NTP; certificate verification remains enabled");
                return false;
            }
            // No large image buffer exists during the TLS connection. Use default
            // RX size for compatibility; do NOT assume server MFLN support.
            roots.reset(new (std::nothrow) BearSSL::X509List(ROOT_CA));
            auto secure = new (std::nothrow) BearSSL::WiFiClientSecure;
            if (!roots || !secure) { delete secure; return false; }
            secure->setTrustAnchors(roots.get());
            if (url.startsWith(cfgServer + "/")) secure->setSession(&backendSession);
            secure->setTimeout(HTTP_TIMEOUT);
            secureClient = secure;
            transport.reset(secure);
            printMemory("TLS allocated");
        } else if (url.startsWith("http://")) transport.reset(new (std::nothrow) WiFiClient);
        else return false;
        if (!transport || !http.begin(*transport, url)) return false;
        http.setTimeout(reuse ? STATE_HTTP_TIMEOUT : HTTP_TIMEOUT); http.setReuse(reuse);
        // Preserve the authenticated endpoint; never forward a token to a
        // cross-origin redirect. Configure the backend URL directly in setup.
        http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
        const char *headers[] = {"Content-Type", "X-Refresh-Minutes", "X-Mode-Id"};
        http.collectHeaders(headers, 3);
        http.addHeader("Accept-Encoding", "identity");
        http.addHeader("Connection", reuse ? "keep-alive" : "close");
        if (authenticated && cfgDeviceToken.length()) http.addHeader("X-Device-Token", cfgDeviceToken);
        return true;
    }
    void logFailure(int code) {
        Serial.printf("[HTTP] status=%d %s\n", code, HTTPClient::errorToString(code).c_str());
        if (secureClient) {
            char error[160] = {};
            int value = secureClient->getLastSSLError(error, sizeof(error));
            if (value) Serial.printf("[TLS] %d %s\n", value, error);
        }
    }
};
// Keep only the lightweight /state polling connection alive between polls.
// Release it before any other request or image decode/refresh, so TLS clients
// and image decoding never overlap in the ESP8266's limited heap.
static std::unique_ptr<Request> stateRequest;
void closeStateConnection() { stateRequest.reset(); }

static int smallRequest(const String &path, const String *body, String &response, bool auth = true) {
    closeStateConnection();
    response = "";
    Request request;
    if (!request.begin(cfgServer + path, auth)) return -1;
    if (body) request.http.addHeader("Content-Type", "application/json");
    int code = body ? request.http.POST(*body) : request.http.GET();
    Serial.printf("[HTTP] Response=%d\n", code);
    if (code < 200 || code >= 300) { request.logFailure(code); return code; }
    if (request.http.getSize() > 2048) { Serial.println("[HTTP] JSON too large"); return -1; }
    StreamString text;
    BoundedSink sink(text, 2048);
    int bytes = request.http.writeToStream(&sink);
    if (bytes < 0 || sink.failed) return -1;
    response = String(text);
    return code;
}
bool ensureDeviceToken() {
    if (cfgDeviceToken.length()) return true;
    String body = "{}", response;
    int code = smallRequest("/api/device/" + WiFi.macAddress() + "/token", &body, response, false);
    if (code < 200 || code >= 300) return false;
    // Keep JSON arenas off the 4KB continuation stack. The compiler reserves
    // local storage across nested HTTPS calls even when parsing happens later.
    DynamicJsonDocument doc(768);
    if (deserializeJson(doc, response)) return false;
    String token = doc["token"] | "";
    if (!token.length() || token.length() > 256) return false;
    saveDeviceToken(token);
    return configWriteHealthy();
}
static int authenticatedRequest(const String &path, const String *body, String &response) {
    if (!ensureDeviceToken()) return -1;
    int code = smallRequest(path, body, response);
    if (code == 401) {
        // smallRequest has destroyed the TLS connection before another opens.
        clearDeviceToken();
        if (ensureDeviceToken()) code = smallRequest(path, body, response);
    }
    return code;
}
bool connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) return true;
    closeStateConnection();
    WiFi.mode(WIFI_STA);
    WiFi.setSleepMode(WIFI_NONE_SLEEP);
    for (int i = 0; i < getWiFiCount(); ++i) {
        String ssid, pass; getWiFiAt(i, ssid, pass);
        Serial.printf("[WIFI] Connecting to %s\n", ssid.c_str());
        WiFi.begin(ssid.c_str(), pass.c_str());
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_TIMEOUT) delay(25);
        if (WiFi.status() == WL_CONNECTED) {
            cfgSSID = ssid; cfgPass = pass;
            Serial.printf("[WIFI] IP=%s MAC=%s\n", WiFi.localIP().toString().c_str(), WiFi.macAddress().c_str());
            return true;
        }
        WiFi.disconnect(); delay(50);
    }
    return false;
}
bool prepareBackend() {
    if (!connectWiFi()) return false;
    if (cfgServer.startsWith("https://") && time(nullptr) < 1700000000) {
        configTime(0, 0, "ntp.aliyun.com", "pool.ntp.org", "time.cloudflare.com");
        uint32_t start = millis();
        while (time(nullptr) < 1700000000 && millis() - start < 20000) delay(50);
    }
    if (!ensureDeviceToken()) return false;
    if (cfgPendingPairCode.length()) {
        String body = "{\"pair_code\":\"" + cfgPendingPairCode + "\"}", response;
        int code = authenticatedRequest("/api/device/" + WiFi.macAddress() + "/claim-token", &body, response);
        if (code < 200 || code >= 300) return false;
        DynamicJsonDocument doc(1024);
        if (deserializeJson(doc, response) || String(doc["pair_code"] | "") != cfgPendingPairCode) return false;
        Serial.printf("[PAIR] Registered code=%s\n", cfgPendingPairCode.c_str());
        clearPendingPairCode();
    }
    return postRuntimeActive();
}
bool postRuntimeActive() {
    String body = "{\"mode\":\"active\"}", response;
    int code = authenticatedRequest("/api/device/" + WiFi.macAddress() + "/runtime", &body, response);
    DynamicJsonDocument doc(256);
    bool ok = code == 200 && !deserializeJson(doc, response) &&
              doc["ok"].as<bool>() && String(doc["runtime_mode"] | "") == "active";
    Serial.printf("[RUNTIME] Report active %s\n", ok ? "OK" : "FAILED");
    return ok;
}
// Explicit fixed-full display policy for this USB-only board, not a measurement.
float readBatteryVoltage() { return FIXED_BATTERY_VOLTAGE; }
bool postHeartbeat(bool force) {
    static uint32_t last = 0;
    if (!force && last && millis() - last < HEARTBEAT_INTERVAL_MS) return true;
    String body = "{\"battery_voltage\":" + String(readBatteryVoltage(), 2) +
                  ",\"wifi_rssi\":" + String(WiFi.RSSI()) + "}", response;
    int code = authenticatedRequest("/api/device/" + WiFi.macAddress() + "/heartbeat", &body, response);
    if (code >= 200 && code < 300) { last = millis(); return true; }
    return false;
}
bool hasPendingRemoteAction() {
    const uint32_t start = millis();
    if (!ensureDeviceToken()) return false;
    if (!stateRequest) {
        stateRequest.reset(new (std::nothrow) Request);
        if (!stateRequest || !stateRequest->begin(cfgServer + "/api/device/" + WiFi.macAddress() + "/state", true, true)) {
            closeStateConnection(); return false;
        }
    }
    // ESP8266 HTTPClient clears custom request headers when parsing a response,
    // including X-Device-Token. Reinstall auth on EVERY reused request.
    stateRequest->http.addHeader("X-Device-Token", cfgDeviceToken);
    stateRequest->http.addHeader("Accept-Encoding", "identity");
    int code = stateRequest->http.GET();
    if (code != 200 || stateRequest->http.getSize() > 2048) {
        stateRequest->logFailure(code);
        closeStateConnection();
        if (code == 401) clearDeviceToken();
        return false;
    }
    StreamString response;
    BoundedSink sink(response, 2048);
    if (stateRequest->http.writeToStream(&sink) < 0 || sink.failed) {
        closeStateConnection(); return false;
    }
    DynamicJsonDocument filter(256);
    filter["pending_refresh"] = true; filter["pending_mode"] = true;
    filter["runtime_mode"] = true; filter["is_online"] = true;
    DynamicJsonDocument doc(512);
    if (deserializeJson(doc, response.c_str(), DeserializationOption::Filter(filter))) {
        closeStateConnection(); return false;
    }
    Serial.printf("[STATE] runtime=%s online=%d request=%lu ms WiFi=%d sleep=%d\n",
                  doc["runtime_mode"] | "unknown", doc["is_online"].as<bool>(),
                  millis() - start, WiFi.status(), WiFi.getSleepMode());
    return doc["pending_refresh"].as<bool>() || String(doc["pending_mode"] | "").length();
}
void postConfigToBackend() {
    if (!cfgConfigJson.length()) return;
    DynamicJsonDocument doc(4096);
    if (deserializeJson(doc, cfgConfigJson)) return;
    doc["mac"] = WiFi.macAddress();
    String body, response; serializeJson(doc, body);
    int code = authenticatedRequest("/api/config", &body, response);
    if (code >= 200 && code < 300) saveUserConfig(""); // upload only once; keep later web edits
}
static int downloadImage(const String &url, bool authenticated, int &refreshMinutes) {
    closeStateConnection();
    Request request;
    if (!request.begin(url, authenticated)) return -1;
    printMemory("before GET");
    int code = request.http.GET();
    if (code != 200) { request.logFailure(code); return code; }
    String type = request.http.header("Content-Type");
    if (!type.startsWith("image/bmp") && !type.startsWith("application/octet-stream")) {
        Serial.printf("[IMAGE] Unexpected content type: %s\n", type.c_str()); return -1;
    }
    int expected = request.http.getSize();
    if (expected == 0 || expected > int(MAX_IMAGE_BYTES)) return -1;
    File file = LittleFS.open(INCOMING_FILE, "w");
    if (!file) return -1;
    BoundedSink sink(file, MAX_IMAGE_BYTES);
    int bytes = request.http.writeToStream(&sink);
    file.flush(); size_t stored = file.size(); file.close();
    printMemory("download complete, TLS still live");
    if (bytes <= 0 || sink.failed || stored != sink.written || stored != size_t(bytes) ||
        (expected >= 0 && stored != size_t(expected))) {
        Serial.println("[IMAGE] Truncated download / write failure; keeping previous image"); return -1;
    }
    // Do not confuse a raw image starting with 'BM' with a real BMP.
    if (type.startsWith("application/octet-stream") && stored != COLOR_BUF_LEN) return -1;
    if (type.startsWith("image/bmp")) {
        File check = LittleFS.open(INCOMING_FILE, "r");
        if (!check || check.read() != 'B' || check.read() != 'M' || stored == COLOR_BUF_LEN) return -1;
    }
    refreshMinutes = request.http.header("X-Refresh-Minutes").toInt();
    Serial.printf("[IMAGE] Downloaded %u bytes (%s)\n", unsigned(stored), type.c_str());
    return 200;
} // Request/HTTP/TLS all destroyed here, before validation or display.
static int downloadFrame(bool nextMode, int &refreshMinutes) {
    String url = cfgServer + "/api/render?mac=" + WiFi.macAddress() +
        "&v=" + String(readBatteryVoltage(), 2) +
        "&rssi=" + String(WiFi.RSSI()) + "&refresh_min=" + String(cfgSleepMin) +
        "&w=400&h=300&bpp=2&colors=3";
    if (nextMode) url += "&next=1";
    return downloadImage(url, true, refreshMinutes);
}
bool testFrameUrl(const String &url) {
    // One-shot bench test: no device token, no server/config changes, and no
    // replacement of the official cached image. Always remove the scratch file.
    int ignored = 0;
    bool ok = connectWiFi() && downloadImage(url, false, ignored) == 200 && validateFrame(INCOMING_FILE);
    if (ok) ok = epdDisplayFile(INCOMING_FILE);
    LittleFS.remove(INCOMING_FILE);
    Serial.printf("[BENCH] %s; official cache/config retained\n", ok ? "PASS (visual check required)" : "FAILED");
    printMemory("after bench");
    return ok;
}
bool fetchFrame(bool nextMode, bool &changed) {
    changed = false;
    if (!ensureDeviceToken()) return false;
    int interval = 0, code = downloadFrame(nextMode, interval);
    if (code == 401) {
        clearDeviceToken();
        if (ensureDeviceToken()) code = downloadFrame(nextMode, interval);
    }
    printMemory("TLS released");
    if (code != 200 || !validateFrame(INCOMING_FILE)) {
        LittleFS.remove(INCOMING_FILE);
        Serial.println("[IMAGE] Invalid image; existing frame retained"); return false;
    }
    if (interval >= 10 && interval <= 1440) saveSleepMin(interval);
    if (sameFrame(INCOMING_FILE, FRAME_FILE)) {
        LittleFS.remove(INCOMING_FILE); Serial.println("[IMAGE] Unchanged; skip refresh"); return true;
    }
    // LittleFS rename replaces the destination atomically; never unlink it first.
    if (!LittleFS.rename(INCOMING_FILE, FRAME_FILE)) return false;
    changed = true; return true;
}
