#pragma once
#include "touch_calibration.h"
#include "ui_logic.h"
// Small settings that survive a power cut.
namespace settings {
void begin();
bool calibration(TouchCalibration2D& out);
void saveCalibration(const TouchCalibration2D& value);
uint8_t brightness();  // Step 0 to 4.
void saveBrightness(uint8_t step);
bool sound();
void saveSound(bool on);
int32_t offset();  // Seconds to add to UTC.
void saveOffset(int32_t seconds);
void replies(ui_logic::Replies& out);
void saveReplies(const ui_logic::Replies& value);
uint32_t chimed();  // The newest message that has made a sound.
void saveChimed(uint32_t id);
// Messages opened on this TV that the portal hasn't been told about yet.
bool nextRead(uint32_t& id);
void addRead(uint32_t id);
void doneRead(uint32_t id);
}
