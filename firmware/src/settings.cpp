#include <Arduino.h>
#include <Preferences.h>
#include "settings.h"

namespace settings {
namespace {
Preferences store;
constexpr size_t kReads = 8;
uint32_t reads[kReads] = {};  // Shared by the screen and the network worker.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
void saveReads() {
  uint32_t copy[kReads];
  portENTER_CRITICAL(&lock);
  memcpy(copy, reads, sizeof(copy));
  portEXIT_CRITICAL(&lock);
  store.putBytes("reads", copy, sizeof(copy));
}
}  // namespace

void begin() {
  store.begin("mini-tv-ui", false);
  if (store.getBytesLength("reads") == sizeof(reads)) store.getBytes("reads", reads, sizeof(reads));
}
bool calibration(TouchCalibration2D& out) {
  return store.getBytesLength("touch") == sizeof(out) && store.getBytes("touch", &out, sizeof(out)) == sizeof(out);
}
void saveCalibration(const TouchCalibration2D& value) { store.putBytes("touch", &value, sizeof(value)); }
uint8_t brightness() { return min<uint8_t>(store.getUChar("light", 4), 4); }
void saveBrightness(uint8_t step) { store.putUChar("light", step); }
bool sound() { return store.getBool("sound", true); }
void saveSound(bool on) { store.putBool("sound", on); }
int32_t offset() { return store.getInt("offset", 0); }
void saveOffset(int32_t seconds) { if (seconds != offset()) store.putInt("offset", seconds); }
void replies(ui_logic::Replies& out) {
  out = {};
  if (store.getBytesLength("replies") == sizeof(out)) store.getBytes("replies", &out, sizeof(out));
  if (out.count > 4) out.count = 0;
}
void saveReplies(const ui_logic::Replies& value) {
  ui_logic::Replies old;
  replies(old);
  if (memcmp(&old, &value, sizeof(old))) store.putBytes("replies", &value, sizeof(value));
}
uint32_t chimed() { return store.getUInt("chimed", 0); }
void saveChimed(uint32_t id) { store.putUInt("chimed", id); }

bool nextRead(uint32_t& id) {
  id = 0;
  portENTER_CRITICAL(&lock);
  for (uint32_t value : reads) if (value && !id) id = value;
  portEXIT_CRITICAL(&lock);
  return id;
}
void addRead(uint32_t id) {
  bool added = false, known = false;
  portENTER_CRITICAL(&lock);
  for (uint32_t value : reads) known = known || value == id;
  for (auto& value : reads) if (!known && !added && !value) { value = id; added = true; }
  if (!known && !added) { reads[0] = id; added = true; }  // Full: the oldest stays unread on the website.
  portEXIT_CRITICAL(&lock);
  if (added) saveReads();
}
void doneRead(uint32_t id) {
  portENTER_CRITICAL(&lock);
  for (auto& value : reads) if (value == id) value = 0;
  portEXIT_CRITICAL(&lock);
  saveReads();
}
}  // namespace settings
