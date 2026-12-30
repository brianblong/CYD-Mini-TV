#pragma once
#include <TFT_eSPI.h>
#include "ui_logic.h"
// Everything on the glass: photos, menus, messages and drawing. Runs in the main loop only.
namespace ui {
void begin(TFT_eSPI& display);
void update();
TFT_eSPI& display();
const char* screenName();
#ifdef MINI_TV_UI_TEST
void fillPaper(int points);
#endif
void paint(TFT_eSPI& target);  // Draws the current screen again, for test screenshots.
}
