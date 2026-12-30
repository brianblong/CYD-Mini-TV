#pragma once
#include <stdint.h>
// Test build only: once a minute, prints what kinds of Wi-Fi data arrived. See wifi_count.cpp.
namespace wifi_count {
void arrived(const uint8_t* data, uint16_t length);
void update();
}
