#pragma once
#include <Arduino.h>
#include <XPT2046_Bitbang.h>

// Touch wiring of the ESP32-2432S028, separate from the screen's pins. Source:
// https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md
namespace touch_input {
constexpr uint8_t kClock = 25, kMosi = 32, kCs = 33, kMiso = 39;
constexpr uint16_t kPressed = 300;  // Pressure needed to count as a press.

enum class State { Idle, Pressed, NoAnswer };
struct Reading { State state; uint16_t x, y, z; };

inline XPT2046_Bitbang& chip() {
  static XPT2046_Bitbang instance(kMosi, kMiso, kClock, kCs);
  return instance;
}

inline void begin() { chip().begin(); }

// Takes about 1 ms. Uses the raw values only: the library's own scaling sends a press
// just past the left or top edge to the opposite side.
inline Reading read() {
  const TouchPoint point = chip().getTouch();
  digitalWrite(kCs, HIGH);  // The library leaves the chip selected when nothing is pressed.
  // A missing or different chip leaves the data line stuck, which reads as a hard press
  // with every value at 0 or at 4095.
  const bool stuck = point.zRaw > 0 && ((point.xRaw == 0 && point.yRaw == 0) ||
                                        (point.xRaw == 4095 && point.yRaw == 4095));
  const State state = stuck ? State::NoAnswer
                            : point.zRaw >= kPressed ? State::Pressed : State::Idle;
  return {state, point.xRaw, point.yRaw, point.zRaw};
}

inline const char* name(State state) {
  return state == State::Pressed ? "PRESSED" : state == State::Idle ? "idle" : "NO ANSWER";
}
}  // namespace touch_input
