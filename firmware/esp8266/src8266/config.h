#pragma once
#include <Arduino.h>

// GPIO numbers, not NodeMCU D-pin labels. This bus is SPI, not I2C.
constexpr uint8_t PIN_EPD_SCK = 14;
constexpr uint8_t PIN_EPD_MOSI = 13;
constexpr uint8_t PIN_EPD_RST = 2;
constexpr uint8_t PIN_EPD_DC = 4;
constexpr uint8_t PIN_EPD_CS = 15;
constexpr uint8_t PIN_EPD_BUSY = 5;
constexpr uint16_t W = 400, H = 300;
constexpr size_t COLOR_BUF_LEN = size_t(W) * H / 4;
constexpr size_t MAX_IMAGE_BYTES = 400000;
constexpr int MAX_WIFI_NETWORKS = 5;
constexpr uint32_t WIFI_TIMEOUT = 15000;
constexpr uint32_t HTTP_TIMEOUT = 60000;
constexpr uint32_t STATE_HTTP_TIMEOUT = 10000;
constexpr uint32_t WIFI_RETRY_MS = 30000;
constexpr uint32_t APP_STALL_TIMEOUT_MS = 180000;
// Backend considers an active device fresh only within 8 seconds of /state.
constexpr uint32_t STATE_POLL_MS = 2000;
constexpr uint32_t HEARTBEAT_INTERVAL_MS = 600000;
constexpr uint32_t EPD_BUSY_TIMEOUT_MS = 120000;
constexpr uint32_t EPD_SPI_HZ = 2000000;
constexpr char DEFAULT_SERVER[] = "https://web.inksight.site";
constexpr char FRAME_FILE[] = "/frame.img";
constexpr char INCOMING_FILE[] = "/incoming.img";
constexpr char FIRMWARE_VERSION[] = "0.1.5-esp8266-wft-bwr";
// USB-only board: presentation value for the backend's battery icon, not ADC.
constexpr float FIXED_BATTERY_VOLTAGE = 4.20f;

// Tested panel: black plane 0=black, red plane 0=red, BUSY low=busy.
// Red polarity was established from the three-color hardware test.
#ifndef EPD_RED_ACTIVE_HIGH
#define EPD_RED_ACTIVE_HIGH 0
#endif
#ifndef EPD_BUSY_ACTIVE_LOW
#define EPD_BUSY_ACTIVE_LOW 1
#endif
