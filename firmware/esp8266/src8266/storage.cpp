#include <ArduinoJson.h>
#include <LittleFS.h>
#include "storage.h"
#include "config.h"

String cfgSSID, cfgPass, cfgServer, cfgConfigJson, cfgDeviceToken, cfgPendingPairCode;
int cfgSleepMin = 60; // Legacy name: refresh INTERVAL only; this port never sleeps.
static String ssids[MAX_WIFI_NETWORKS], passwords[MAX_WIFI_NETWORKS];
static int wifiCount = 0;
static bool fsReady = false, lastWriteOk = true;

bool storageBegin() {
    LittleFSConfig fsConfig; fsConfig.setAutoFormat(true);
    LittleFS.setConfig(fsConfig);
    fsReady = LittleFS.begin();
    Serial.printf("[FS] LittleFS %s (4MB flash / 1MB filesystem)\n", fsReady ? "mounted" : "FAILED");
    return fsReady;
}
bool configWriteHealthy() { return lastWriteOk; }
static void syncPrimary() {
    cfgSSID = wifiCount ? ssids[0] : "";
    cfgPass = wifiCount ? passwords[0] : "";
}
static void persist() {
    lastWriteOk = false;
    if (!fsReady) return;
    DynamicJsonDocument doc(4096);
    doc["version"] = 1; doc["server"] = cfgServer; doc["refresh_min"] = cfgSleepMin;
    doc["config"] = cfgConfigJson; doc["token"] = cfgDeviceToken; doc["pair_code"] = cfgPendingPairCode;
    JsonArray networks = doc.createNestedArray("networks");
    for (int i = 0; i < wifiCount; ++i) {
        JsonObject item = networks.createNestedObject();
        item["ssid"] = ssids[i]; item["pass"] = passwords[i];
    }
    if (doc.overflowed()) { Serial.println("[CONFIG] JSON capacity exceeded"); return; }
    File file = LittleFS.open("/config.tmp", "w");
    if (!file) return;
    size_t expected = measureJson(doc), written = serializeJson(doc, file);
    file.flush(); size_t actual = file.size(); file.close();
    if (written == expected && actual == expected && LittleFS.rename("/config.tmp", "/config.json"))
        lastWriteOk = true;
    else Serial.println("[CONFIG] save FAILED; existing config retained");
}
void loadConfig() {
    cfgServer = DEFAULT_SERVER; cfgSleepMin = 60; wifiCount = 0;
    File file = LittleFS.open("/config.json", "r");
    if (!file) { syncPrimary(); return; }
    DynamicJsonDocument doc(4096);
    if (file.size() > 8192 || deserializeJson(doc, file) || doc["version"].as<int>() != 1) {
        Serial.println("[CONFIG] Invalid config; entering setup without overwriting it");
        syncPrimary(); return;
    }
    String server = doc["server"] | DEFAULT_SERVER;
    if (server.length() <= 200 && (server.startsWith("http://") || server.startsWith("https://"))) cfgServer = server;
    cfgSleepMin = constrain(doc["refresh_min"] | 60, 10, 1440);
    cfgConfigJson = String(doc["config"] | "");
    cfgDeviceToken = String(doc["token"] | "");
    cfgPendingPairCode = String(doc["pair_code"] | "");
    if (cfgConfigJson.length() > 2048) cfgConfigJson = "";
    if (cfgDeviceToken.length() > 256) cfgDeviceToken = "";
    if (cfgPendingPairCode.length() != 6) cfgPendingPairCode = "";
    for (JsonObject item : doc["networks"].as<JsonArray>()) {
        String ssid = item["ssid"] | "", pass = item["pass"] | "";
        if (!ssid.length() || ssid.length() > 32 || pass.length() > 64) continue;
        ssids[wifiCount] = ssid; passwords[wifiCount++] = pass;
        if (wifiCount == MAX_WIFI_NETWORKS) break;
    }
    syncPrimary();
}
int getWiFiCount() { return wifiCount; }
bool getWiFiAt(int i, String &ssid, String &pass) {
    if (i < 0 || i >= wifiCount) return false;
    ssid = ssids[i]; pass = passwords[i]; return true;
}
void getWiFiSSIDList(String out[], int &count) {
    count = wifiCount; for (int i = 0; i < count; ++i) out[i] = ssids[i];
}
bool addWiFiConfig(const String &ssid, const String &pass) {
    if (!ssid.length() || ssid.length() > 32 || pass.length() > 64) return false;
    int index = -1;
    for (int i = 0; i < wifiCount; ++i) if (ssids[i] == ssid) { index = i; break; }
    if (index < 0) { if (wifiCount == MAX_WIFI_NETWORKS) return false; index = wifiCount++; }
    for (int i = index; i > 0; --i) { ssids[i] = ssids[i - 1]; passwords[i] = passwords[i - 1]; }
    ssids[0] = ssid; passwords[0] = pass; syncPrimary(); persist(); return lastWriteOk;
}
void saveWiFiConfig(const String &ssid, const String &pass) { addWiFiConfig(ssid, pass); }
bool deleteWiFiBySSID(const String &ssid) {
    for (int i = 0; i < wifiCount; ++i) if (ssids[i] == ssid) {
        for (int j = i; j + 1 < wifiCount; ++j) { ssids[j] = ssids[j + 1]; passwords[j] = passwords[j + 1]; }
        --wifiCount; ssids[wifiCount] = ""; passwords[wifiCount] = "";
        syncPrimary(); persist(); return lastWriteOk;
    }
    return false;
}
void saveServerUrl(const String &url) {
    if (url == cfgServer) return;
    cfgServer = url; cfgDeviceToken = ""; persist();
}
void saveSleepMin(int minutes) {
    minutes = constrain(minutes, 10, 1440);
    if (cfgSleepMin != minutes) { cfgSleepMin = minutes; persist(); }
}
void saveUserConfig(const String &config) {
    if (config.length() > 2048) return;
    cfgConfigJson = config;
    if (config.length()) {
        DynamicJsonDocument doc(4096);
        if (!deserializeJson(doc, config)) {
            int interval = doc["refresh_interval"] | (doc["refreshInterval"] | cfgSleepMin);
            cfgSleepMin = constrain(interval, 10, 1440);
        }
    }
    persist();
}
void saveDeviceToken(const String &token) { cfgDeviceToken = token; persist(); }
void clearDeviceToken() { cfgDeviceToken = ""; persist(); }
void savePendingPairCode(const String &code) { cfgPendingPairCode = code; persist(); }
void clearPendingPairCode() { cfgPendingPairCode = ""; persist(); }
