#include <Ticker.h>
#include "config.h"
#include "progress_watch.h"

static Ticker progressWatch;
static volatile uint32_t lastProgress = 0;
static volatile AppPhase currentPhase = AppPhase::Setup;
static constexpr uint32_t rtcWord = 96, magic = 0x49575335;
struct StallRecord { uint32_t tag, phase, elapsed, check; };
static const char *phaseName(AppPhase phase) {
    static const char *const names[] = {
        "setup", "loop", "wifi", "backend", "config", "heartbeat", "state",
        "download", "display", "portal", "diagnostics", "test-stall"
    };
    uint32_t index = static_cast<uint32_t>(phase);
    return index < sizeof(names) / sizeof(names[0]) ? names[index] : "unknown";
}
void markProgress(AppPhase phase) {
    currentPhase = phase;
    lastProgress = millis();
}
const char *progressPhaseName() { return phaseName(currentPhase); }
uint32_t progressAge() { return millis() - lastProgress; }
void startProgressWatch() {
    StallRecord previous = {};
    if (ESP.rtcUserMemoryRead(rtcWord, reinterpret_cast<uint32_t *>(&previous), sizeof(previous)) &&
        previous.tag == magic && previous.check == (magic ^ previous.phase ^ previous.elapsed)) {
        Serial.printf("[RECOVERY] Previous application stall: phase=%s elapsed=%u ms\n",
                      phaseName(static_cast<AppPhase>(previous.phase)), previous.elapsed);
    }
    StallRecord cleared = {};
    ESP.rtcUserMemoryWrite(rtcWord, reinterpret_cast<uint32_t *>(&cleared), sizeof(cleared));
    markProgress(AppPhase::Setup);
    // SYS timer still runs when a yielding library never returns to loop().
    // Do not access Serial, the filesystem or network from this callback.
    progressWatch.attach_ms(1000, []() {
        uint32_t elapsed = progressAge();
        if (elapsed < APP_STALL_TIMEOUT_MS) return;
        StallRecord record = {magic, static_cast<uint32_t>(currentPhase), elapsed, 0};
        record.check = magic ^ record.phase ^ record.elapsed;
        ESP.rtcUserMemoryWrite(rtcWord, reinterpret_cast<uint32_t *>(&record), sizeof(record));
        ESP.restart();
    });
    Serial.printf("[RECOVERY] Application stall limit=%u ms\n", APP_STALL_TIMEOUT_MS);
}
