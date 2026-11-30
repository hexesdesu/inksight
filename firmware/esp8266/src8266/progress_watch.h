#pragma once
#include <Arduino.h>

enum class AppPhase : uint32_t {
    Setup, Loop, WiFi, Backend, Config, Heartbeat, State, Download,
    Display, Portal, Diagnostics, TestStall
};

void startProgressWatch();
void markProgress(AppPhase phase);
const char *progressPhaseName();
uint32_t progressAge();
