#pragma once
#include "touch_input.h"
// Test build only: presses and screenshots over USB. See tools/ui_driver.py.
namespace ui_test {
void update();
bool reading(touch_input::Reading& out);
}
