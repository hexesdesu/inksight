#include <ESP8266WiFi.h>
#include "config.h"
#include "storage.h"
#include "network.h"
#include "portal.h"
#include "epd.h"
#include "frame_store.h"
#include "progress_watch.h"

static bool fsOk = false, needRefresh = true, nextMode = false, forceDisplay = true;
static bool backendReady = false, wantTest = false, testShown = false;
static uint32_t nextRefresh = 0, lastPoll = 0, nextConnect = 0;
static unsigned failures = 0;
static bool diagnostics = false;
static WiFiEventHandler disconnectHandler;
static volatile bool disconnected = false;
static volatile uint8_t disconnectReason = 0;
static unsigned wifiFailures = 0;
static uint32_t wifiTestUntil = 0;
static bool due(uint32_t when) { return int32_t(millis() - when) >= 0; }

static void info() {
    Serial.printf("\nInkSight %s\nMAC=%s IP=%s Flash=%u (configured %u)\n",
        FIRMWARE_VERSION, WiFi.macAddress().c_str(), WiFi.localIP().toString().c_str(),
        ESP.getFlashChipRealSize(), ESP.getFlashChipSize());
    Serial.printf("Pins SCK=14 MOSI=13 RST=2 DC=4 CS=15 BUSY=5\nServer=%s interval=%d min\n",
        cfgServer.c_str(), cfgSleepMin);
    printMemory("status");
    Serial.printf("[WIFI] status=%d mode=%d sleep=%d state poll interval=%u ms\n",
                  WiFi.status(), WiFi.getMode(), WiFi.getSleepMode(), STATE_POLL_MS);
    Serial.printf("[APP] uptime=%lu ms portal=%d paused=%d backend=%d failures=%u wifi_failures=%u\n",
                  millis(), portalActive, diagnostics, backendReady, failures, wifiFailures);
    Serial.printf("[APP] phase=%s age=%u ms refresh_in=%d s connect_in=%d s\n",
                  progressPhaseName(), progressAge(), int32_t(nextRefresh - millis()) / 1000,
                  int32_t(nextConnect - millis()) / 1000);
    Serial.printf("[POWER] USB-only board; battery icon fixed at 100%% (backend value %.2fV; no ADC)\n", readBatteryVoltage());
    Serial.println("Commands: t=test, r=refresh, n=next, c=cache, p=setup, i=info, d=pause/resume, s=GPIO SPI test, h=HSPI test");
    Serial.println("Bench: f <image URL> followed by newline (pauses backend; d resumes)");
    Serial.println("Recovery bench: z wifi-off / z stall followed by newline (automatic recovery)");
    Serial.println("No MCU sleep, no audio, no OTA, no battery ADC in this build.");
}
static void startPortal() {
    if (!portalActive && fsOk) { closeStateConnection(); startCaptivePortal(); backendReady = false; }
}
static void serialCommands() {
    while (Serial.available()) {
        switch (Serial.read()) {
        case 'i': case '?': info(); break;
        case 'p': startPortal(); break;
        case 'd': diagnostics = !diagnostics; if (diagnostics) closeStateConnection(); Serial.printf("[DIAG] Backend paused=%d\n", diagnostics); break;
        case 's': closeStateConnection(); epdUseSoftwareSpi(true); diagnostics = true; wantTest = true; break;
        case 'h': closeStateConnection(); epdUseSoftwareSpi(false); diagnostics = true; wantTest = true; break;
        case 'f': {
            Serial.setTimeout(2000);
            String url = Serial.readStringUntil('\n'); url.trim();
            diagnostics = true;
            if (fsOk && url.length() <= 200 && (url.startsWith("http://") || url.startsWith("https://")))
                testFrameUrl(url);
            else Serial.println("[BENCH] Expected f <http(s) image URL>");
            break;
        }
        case 'z': {
            Serial.setTimeout(2000);
            String fault = Serial.readStringUntil('\n'); fault.trim();
            if (fault == "wifi-off" && getWiFiCount() && !portalActive) {
                closeStateConnection(); backendReady = false;
                diagnostics = false; testShown = false; needRefresh = true;
                wifiTestUntil = millis() + 45000; nextConnect = millis();
                WiFi.mode(WIFI_OFF);
                Serial.println("[FAULT] Wi-Fi radio off for 45 seconds; normal retry path remains active");
            } else if (fault == "stall") {
                closeStateConnection(); markProgress(AppPhase::TestStall);
                Serial.println("[FAULT] Yielding stall; application watchdog must reboot within 181 seconds");
                Serial.flush();
                while (true) delay(10);
            } else Serial.println("[FAULT] Expected z wifi-off (outside setup) or z stall");
            break;
        }
        case 't': wantTest = true; break;
        case 'r': needRefresh = true; forceDisplay = true; break;
        case 'n': needRefresh = true; nextMode = true; break;
        case 'c':
            closeStateConnection();
            if (fsOk && validateFrame(FRAME_FILE)) {
                bool ok = epdDisplayFile(FRAME_FILE);
                Serial.printf("[EPD] Cache display %s\n", ok ? "OK" : "FAILED");
                if (ok) testShown = false;
            } else Serial.println("[CACHE] No valid cached image");
            break;
        default: break;
        }
    }
}
void setup() {
    Serial.begin(115200); delay(250);
    Serial.printf("[BOOT] Reset reason: %s\n", ESP.getResetReason().c_str());
    startProgressWatch();
    WiFi.persistent(false); WiFi.setAutoReconnect(true); WiFi.mode(WIFI_STA);
    // USB power, always active: explicitly disable ESP8266 modem/light sleep.
    WiFi.setSleepMode(WIFI_NONE_SLEEP);
    disconnectHandler = WiFi.onStationModeDisconnected([](const WiFiEventStationModeDisconnected &event) {
        disconnectReason = event.reason;
        disconnected = true;
    });
    fsOk = storageBegin();
    if (fsOk) { loadConfig(); LittleFS.remove(INCOMING_FILE); }
    epdBegin(); info();
    Serial.println("[BOOT] 5 seconds for serial diagnostics: d=pause backend, s=GPIO SPI test, h=HSPI test");
    nextConnect = millis() + 5000;
    if (ESP.getFlashChipRealSize() != 4194304) {
        Serial.println("[FLASH] This image requires a 4MB ESP8266 module"); fsOk = false;
    }
    // The physical screen retains its last image; no startup clearing is needed.
    if (fsOk && getWiFiCount() == 0) startPortal();
}
void loop() {
    markProgress(AppPhase::Loop);
    serialCommands();
    if (disconnected) {
        uint8_t reason = disconnectReason; disconnected = false;
        closeStateConnection(); backendReady = false;
        Serial.printf("[WIFI] Disconnected reason=%u status=%d; saved networks retained\n", reason, WiFi.status());
    }
    if (wantTest) {
        closeStateConnection();
        wantTest = false;
        markProgress(AppPhase::Display);
        bool ok = epdTestPattern();
        Serial.printf("[EPD] Offline transfer %s; visual verification still required: BLACK | WHITE | RED\n", ok ? "ACKNOWLEDGED" : "FAILED");
        if (ok) { testShown = true; needRefresh = false; nextMode = false; }
        printMemory("after offline test");
    }
    if (!fsOk) { delay(10); return; }
    if (diagnostics) { markProgress(AppPhase::Diagnostics); delay(5); return; }
    if (portalActive) { markProgress(AppPhase::Portal); handlePortalClients(); delay(2); return; }
    if (!backendReady || WiFi.status() != WL_CONNECTED) {
        if (!due(nextConnect)) { delay(10); return; }
        markProgress(AppPhase::WiFi);
        bool radioHeldOff = wifiTestUntil && !due(wifiTestUntil);
        if (wifiTestUntil && !radioHeldOff) {
            wifiTestUntil = 0;
            Serial.println("[FAULT] Wi-Fi outage ended; retrying saved networks");
        }
        bool associated = !radioHeldOff && connectWiFi();
        if (!associated) {
            backendReady = false;
            if (getWiFiCount() == 0) startPortal();
            else {
                ++wifiFailures;
                nextConnect = millis() + WIFI_RETRY_MS;
                Serial.printf("[WIFI] Retry %u in %u seconds; no automatic setup mode\n",
                              wifiFailures, WIFI_RETRY_MS / 1000);
            }
            return;
        }
        wifiFailures = 0;
        markProgress(AppPhase::Backend);
        backendReady = prepareBackend();
        if (!backendReady) { nextConnect = millis() + 60000; delay(10); return; }
        needRefresh = true;
        markProgress(AppPhase::Config); postConfigToBackend();
        markProgress(AppPhase::Heartbeat); postHeartbeat(true);
    }
    if (millis() - lastPoll >= STATE_POLL_MS) {
        markProgress(AppPhase::State);
        if (hasPendingRemoteAction() && failures == 0) needRefresh = true;
        markProgress(AppPhase::Heartbeat); postHeartbeat();
        // Leave two seconds between completed polls, even after a slow server.
        lastPoll = millis();
    }
    // Test image remains visible until r/n/c, a real remote action, or reboot.
    if ((needRefresh || (!testShown && due(nextRefresh))) && due(nextConnect)) {
        bool changed = false;
        markProgress(AppPhase::Download);
        bool ok = fetchFrame(nextMode, changed);
        if (ok && (changed || forceDisplay || testShown)) {
            printMemory("before display, no TLS");
            markProgress(AppPhase::Display);
            ok = epdDisplayFile(FRAME_FILE);
            Serial.printf("[EPD] File full refresh %s\n", ok ? "OK" : "FAILED");
        }
        if (ok) {
            failures = 0; needRefresh = false; nextMode = false; forceDisplay = false; testShown = false;
            nextRefresh = millis() + uint32_t(cfgSleepMin) * 60000UL;
            nextConnect = millis();
        } else {
            failures = min(failures + 1, 5u);
            uint32_t retry = min(60000UL * failures, 300000UL);
            nextConnect = millis() + retry; nextRefresh = nextConnect;
            forceDisplay = true; // A partial panel transfer is retried even if the file is unchanged.
            Serial.printf("[RETRY] In %u seconds; previous complete file retained\n", unsigned(retry / 1000));
        }
        printMemory("cycle complete");
    }
    delay(5);
}
