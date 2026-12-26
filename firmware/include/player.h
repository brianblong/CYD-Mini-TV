#pragma once
#include <TFT_eSPI.h>
namespace player {
void begin();
// Returns true when it put a new picture on the screen.
bool drawReady(TFT_eSPI& display);
bool healthy();
}
