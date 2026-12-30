#include <Arduino.h>
#include "settings.h"
#include "touch.h"
#include "touch_input.h"
#ifdef MINI_TV_UI_TEST
#include "ui_test.h"
#endif

namespace touch {
namespace {
constexpr int kSettle = 3;  // The first readings of a press wander, and gaps this short are noise.
TouchCalibration2D fit = {};
constexpr uint32_t kStuckMs = 60000;  // Longer than anyone presses, so the chip must be wrong.
uint32_t downSince = 0;
bool ready = false, down = false, stuck = false;
int held = 0, quiet = 0;
Press last = {};

touch_input::Reading sample() {
#ifdef MINI_TV_UI_TEST
  touch_input::Reading scripted;
  if (ui_test::reading(scripted)) return scripted;
#endif
  return touch_input::read();
}
}  // namespace

void begin() {
  touch_input::begin();
#ifdef MINI_TV_UI_TEST
  fit = {1, 0, 0, 0, 1, 0};  // Scripted presses are already in pixels.
  ready = true;
#else
  ready = settings::calibration(fit);
#endif
}
bool calibrated() { return ready; }
void setCalibration(const TouchCalibration2D& value) {
  fit = value;
  ready = true;
  settings::saveCalibration(value);
}

Press poll() {
  const touch_input::Reading now = sample();
  if (now.state != touch_input::State::Pressed) {
    held = 0;
    if (stuck && ++quiet >= kSettle) stuck = false;
    if (!down || ++quiet < kSettle) return {Phase::None, last.at, last.raw};
    down = false;
    last.phase = Phase::Up;  // Where the last good reading was.
    return last;
  }
  quiet = 0;
  if (stuck) return {Phase::None, last.at, last.raw};
  if (down && millis() - downSince >= kStuckMs) {
    Serial.println("[Touch] Pressed for a minute; ignoring it until it lets go.");
    stuck = true;
    down = false;
    held = 0;
    last.phase = Phase::Cancel;
    return last;
  }
  if (!down && ++held < kSettle) return {Phase::None, last.at, last.raw};
  last.raw = {float(now.x), float(now.y)};
  const TouchPair at = fit.toScreen(last.raw);
  last.at = {int16_t(constrain(at.x, 0.0f, 319.0f)), int16_t(constrain(at.y, 0.0f, 239.0f))};
  if (!down) downSince = millis();
  last.phase = down ? Phase::Move : Phase::Down;
  down = true;
  return last;
}
}  // namespace touch
