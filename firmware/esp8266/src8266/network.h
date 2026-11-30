#pragma once
#include <Arduino.h>

bool connectWiFi();
bool ensureDeviceToken();
bool prepareBackend();
bool postRuntimeActive();
void closeStateConnection();
void postConfigToBackend();
bool postHeartbeat(bool force = false);
bool hasPendingRemoteAction();
bool fetchFrame(bool nextMode, bool &changed);
float readBatteryVoltage();
void printMemory(const char *phase);
bool testFrameUrl(const String &url);
