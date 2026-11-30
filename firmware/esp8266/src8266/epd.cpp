#include <SPI.h>
#include "config.h"
#include "frame_store.h"
#include "epd.h"

// Same UC WFT042 bwr init/refresh sequence as upstream EPD_Init_4in2b/EPD_showB.
static bool softwareSpi = false;
static void transfer(uint8_t value) {
    if (!softwareSpi) { SPI.transfer(value); return; }
    // Diagnostic path matches upstream's MSB-first GPIO SPI and CS per byte.
    for (unsigned bit = 0; bit < 8; ++bit) {
        digitalWrite(PIN_EPD_MOSI, value & 0x80 ? HIGH : LOW);
        delayMicroseconds(1);
        digitalWrite(PIN_EPD_SCK, HIGH); delayMicroseconds(1);
        digitalWrite(PIN_EPD_SCK, LOW); value <<= 1;
    }
}
void epdUseSoftwareSpi(bool enabled) {
    SPI.end(); softwareSpi = enabled;
    if (enabled) {
        pinMode(PIN_EPD_SCK, OUTPUT); digitalWrite(PIN_EPD_SCK, LOW);
        pinMode(PIN_EPD_MOSI, OUTPUT);
    } else SPI.begin();
    Serial.printf("[EPD] Bus=%s BUSY=%d RST=%d\n", enabled ? "GPIO SPI" : "HSPI",
                  digitalRead(PIN_EPD_BUSY), digitalRead(PIN_EPD_RST));
}
static void command(uint8_t value) {
    if (!softwareSpi) SPI.beginTransaction(SPISettings(EPD_SPI_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(PIN_EPD_DC, LOW); digitalWrite(PIN_EPD_CS, LOW);
    transfer(value);
    digitalWrite(PIN_EPD_CS, HIGH); if (!softwareSpi) SPI.endTransaction();
}
static void data(const uint8_t *bytes, size_t length) {
    if (!softwareSpi) SPI.beginTransaction(SPISettings(EPD_SPI_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(PIN_EPD_DC, HIGH); digitalWrite(PIN_EPD_CS, LOW);
    for (size_t i = 0; i < length; ++i) {
        if (softwareSpi) digitalWrite(PIN_EPD_CS, LOW);
        transfer(bytes[i]);
        if (softwareSpi) digitalWrite(PIN_EPD_CS, HIGH);
    }
    digitalWrite(PIN_EPD_CS, HIGH); if (!softwareSpi) SPI.endTransaction();
}
static void argument(uint8_t cmd, uint8_t value) { command(cmd); data(&value, 1); }
static bool waitReady(const char *phase, bool requireBusy = false) {
    const uint32_t start = millis();
    bool sawBusy = false;
    // Observe assertion too: a permanently idle pin cannot prove a refresh.
    while (digitalRead(PIN_EPD_BUSY) != (EPD_BUSY_ACTIVE_LOW ? LOW : HIGH) &&
           millis() - start < 500) delay(1);
    while (digitalRead(PIN_EPD_BUSY) == (EPD_BUSY_ACTIVE_LOW ? LOW : HIGH)) {
        sawBusy = true;
        if (millis() - start >= EPD_BUSY_TIMEOUT_MS) {
            Serial.printf("[EPD] BUSY timeout during %s, GPIO5=%d\n", phase, digitalRead(PIN_EPD_BUSY));
            return false;
        }
        delay(10);
    }
    Serial.printf("[EPD] %s: elapsed=%lu ms BUSY=%d assertion=%s\n", phase,
                  millis() - start, digitalRead(PIN_EPD_BUSY), sawBusy ? "YES" : "NO");
    if (requireBusy && !sawBusy) Serial.println("[EPD] No refresh acknowledgement; check panel/driver/power/reset");
    return !requireBusy || sawBusy;
}
static bool panelInit() {
    digitalWrite(PIN_EPD_RST, HIGH); delay(200);
    digitalWrite(PIN_EPD_RST, LOW); delay(2);
    Serial.printf("[EPD] Reset low BUSY=%d\n", digitalRead(PIN_EPD_BUSY));
    digitalWrite(PIN_EPD_RST, HIGH); delay(200);
    Serial.printf("[EPD] Reset released BUSY=%d\n", digitalRead(PIN_EPD_BUSY));
    command(0x06);
    const uint8_t booster[] = {0x17, 0x17, 0x17}; data(booster, 3);
    command(0x04);
    if (!waitReady("power-on")) return false;
    argument(0x00, 0x0f); argument(0x50, 0xf7);
    return true;
}
static bool refresh() {
    command(0x12);
    if (!waitReady("full refresh", true)) { command(0x02); return false; }
    // Power off the PANEL's high-voltage supplies. The ESP8266 remains awake.
    argument(0x50, 0x17); argument(0x82, 0x00);
    command(0x01); const uint8_t power[] = {0x02, 0x00, 0x00, 0x00}; data(power, 4);
    command(0x02); delay(100);
    return waitReady("power-off");
}
void epdBegin() {
    digitalWrite(PIN_EPD_CS, HIGH); pinMode(PIN_EPD_CS, OUTPUT);
    digitalWrite(PIN_EPD_RST, HIGH); pinMode(PIN_EPD_RST, OUTPUT);
    pinMode(PIN_EPD_DC, OUTPUT); pinMode(PIN_EPD_BUSY, INPUT);
    SPI.begin();  // ESP8266 HSPI GPIO14 SCK, GPIO13 MOSI. No MISO required.
}
bool epdDisplayFile(const char *path) {
    FileImage source(path); image::Info info;
    if (!image::inspect(source, info) || !panelInit()) return false;
    uint8_t black[image::PlaneRowBytes], red[image::PlaneRowBytes];
    for (unsigned plane = 0; plane < 2; ++plane) {
        command(plane == 0 ? 0x10 : 0x13); delay(2);
        for (unsigned y = 0; y < H; ++y) {
            if (!image::decodeRow(source, info, y, black, red)) { command(0x02); return false; }
            if (plane && !EPD_RED_ACTIVE_HIGH)
                for (auto &value : red) value = ~value;
            data(plane ? red : black, sizeof(black));
            yield();
        }
    }
    return refresh();
}
bool epdTestPattern() {
    if (!panelInit()) return false;
    // Left third BLACK, center WHITE, right third RED. White orientation marker.
    uint8_t row[image::PlaneRowBytes];
    for (unsigned plane = 0; plane < 2; ++plane) {
        command(plane == 0 ? 0x10 : 0x13); delay(2);
        for (unsigned y = 0; y < H; ++y) {
            memset(row, plane ? 0 : 0xff, sizeof(row));
            for (unsigned x = 0; x < W; ++x) {
                if (!plane && x < W / 3 && !(x >= 16 && x < 40 && y >= 16 && y < 40))
                    row[x / 8] &= ~(0x80 >> (x % 8));
                if (plane && x >= W * 2 / 3) row[x / 8] |= 0x80 >> (x % 8);
            }
            if (plane && !EPD_RED_ACTIVE_HIGH) for (auto &value : row) value = ~value;
            data(row, sizeof(row)); yield();
        }
    }
    return refresh();
}
