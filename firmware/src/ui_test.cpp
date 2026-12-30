#ifdef MINI_TV_UI_TEST
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <atomic>
#include <esp_task_wdt.h>
#include "ota.h"
#include "ui.h"
#include "ui_test.h"

// Commands, one per line: "d x y" presses, "m x y" moves, "u" lets go, "shot" sends a picture.
namespace ui_test {
namespace {
touch_input::Reading scripted = {touch_input::State::Idle, 0, 0, 0};
char line[40];
size_t used = 0;

// A memory shortage for the next connection: only one of the two pieces it needs is left.
std::atomic<uint32_t> squeezeFor{0}, squeezedAt{0};
void* held[8] = {};
void releaseMemory() {
  if (!squeezedAt || millis() - squeezedAt < squeezeFor) return;
  for (void*& piece : held) { heap_caps_free(piece); piece = nullptr; }
  squeezeFor = 0;
  squeezedAt = 0;
  Serial.println("[Test] Memory released");
}

// The panel can't be read back, so this draws the screen again into strips and sends those.
// It proves the drawing code, not the panel.
void screenshot() {
  TFT_eSprite strip(&ui::display());
  constexpr int kStrip = 8;
  if (!strip.createSprite(320, kStrip)) { Serial.println("[Shot] no memory"); return; }
  Serial.printf("[Shot] begin %s\n", ui::screenName());
  for (int top = 0; top < 240; top += kStrip) {
    strip.fillSprite(0xF81F);
    strip.setViewport(0, -top, 320, 240);
    ui::paint(strip);
    strip.resetViewport();
    for (int y = 0; y < kStrip; ++y) {
      Serial.printf("[Shot] %d", top + y);
      for (int x = 0; x < 320;) {
        const uint16_t color = strip.readPixel(x, y);
        int run = 1;
        while (x + run < 320 && strip.readPixel(x + run, y) == color) ++run;
        Serial.printf(" %x*%d", color, run);
        x += run;
      }
      Serial.println();
      esp_task_wdt_reset();
    }
  }
  Serial.println("[Shot] end");
}
void run() {
  int x, y;
  if (sscanf(line, "squeeze %d", &x) == 1) { squeezeFor = x; return; }
  if (sscanf(line, "fill %d", &x) == 1) { ui::fillPaper(x); return; }
  if (sscanf(line + 1, "%d %d", &x, &y) == 2 && (line[0] == 'd' || line[0] == 'm'))
    scripted = {touch_input::State::Pressed, uint16_t(x), uint16_t(y), 1000};
  else if (!strcmp(line, "u")) scripted.state = touch_input::State::Idle;
  else if (!strcmp(line, "shot")) screenshot();
  else if (!strcmp(line, "pending")) ota::pretendPending(true);  // As if just updated.
  else if (!strcmp(line, "offline")) WiFi.disconnect();
}
}  // namespace
bool reading(touch_input::Reading& out) { out = scripted; return true; }
void squeezeMemory() {
  if (!squeezeFor || squeezedAt) return;
  int count = 0;
  while (count < 8 && (held[count] = heap_caps_malloc(17000, MALLOC_CAP_8BIT))) ++count;
  if (count) { heap_caps_free(held[--count]); held[count] = nullptr; }
  Serial.printf("[Test] Memory squeezed: %u bytes free, largest %u\n", heap_caps_get_free_size(MALLOC_CAP_8BIT),
                heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  squeezedAt = millis();
}
void update() {
  releaseMemory();
  // A press needs a few readings to count, even when commands queued up during a slow repaint.
  static int wait = 0;
  if (wait > 0) { --wait; return; }
  while (Serial.available()) {
    const char c = Serial.read();
    if (c != '\n') { if (used < sizeof(line) - 1) line[used++] = c; continue; }
    line[used] = 0;
    used = 0;
    run();
    wait = 4;
    return;
  }
}
}  // namespace ui_test
#endif
