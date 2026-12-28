// Test build only: the normal player with touch being read all the time. A press shows
// the running totals until the next photo covers them. See ../touch_test/README.md.
#ifdef MINI_TV_TOUCH_SOAK
#include <Arduino.h>
#include <esp_heap_caps.h>
#include "touch_input.h"
#include "touch_soak.h"

namespace touch_soak {
namespace {
uint32_t photos = 0, presses = 0, lastPhoto = 0, longestWait = 0, lastRead = 0, lastLog = 0;
int held = 0, quiet = 0;

void summary(char* line, size_t size, const touch_input::Reading& now) {
  const uint32_t wait = max<uint32_t>(longestWait, millis() - lastPhoto);
  snprintf(line, size, "%lu min  %lu photos  gap %lus  press %lu  %uK",
           millis() / 60000, static_cast<unsigned long>(photos), static_cast<unsigned long>(wait / 1000),
           static_cast<unsigned long>(presses), heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT) / 1024);
  if (now.state == touch_input::State::NoAnswer) strlcpy(line, "Touch chip not answering", size);
}
}  // namespace

void begin() { touch_input::begin(); }

void onPhoto() {
  const uint32_t now = millis();
  longestWait = max(longestWait, now - lastPhoto);
  lastPhoto = now;
  ++photos;
}

void update(TFT_eSPI& display) {
  if (millis() - lastRead < 20) return;
  lastRead = millis();
  const touch_input::Reading now = touch_input::read();
  char line[96];
  if (millis() - lastLog >= 60000) {
    lastLog = millis();
    summary(line, sizeof(line), now);
    Serial.printf("[Soak] %s\n", line);
  }
  if (now.state == touch_input::State::Idle) {
    if (++quiet >= 3) held = 0;
    return;
  }
  quiet = 0;
  if (++held != 3) return;
  if (now.state == touch_input::State::Pressed) ++presses;
  summary(line, sizeof(line), now);
  Serial.printf("[Soak] %s; raw %u, %u, pressure %u\n", line, now.x, now.y, now.z);
  display.fillRect(0, 216, 320, 24, TFT_BLACK);
  display.setTextDatum(MC_DATUM);
  display.setTextColor(TFT_WHITE, TFT_BLACK);
  display.drawString(line, 160, 228, 2);
}
}  // namespace touch_soak
#endif
