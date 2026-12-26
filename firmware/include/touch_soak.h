#pragma once
#include <TFT_eSPI.h>
// Only in the cyd_st7789_touch_soak build.
namespace touch_soak {
void begin();
void onPhoto();
void update(TFT_eSPI& display);
}
