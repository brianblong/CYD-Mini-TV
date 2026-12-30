#pragma once
#include "touch_calibration.h"
#include "ui_logic.h"
// Presses on the screen, in pixels once the TV has been calibrated.
namespace touch {
enum class Phase : uint8_t { None, Down, Move, Up };
struct Press { Phase phase; ui_logic::Point at; TouchPair raw; };
void begin();
bool calibrated();
void setCalibration(const TouchCalibration2D& value);
Press poll();  // Call every few milliseconds.
}
