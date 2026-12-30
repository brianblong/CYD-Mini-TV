#pragma once
// The parts of the touch screens that need no Arduino code, so a computer can test them.
// See tools/test_ui_logic.py and homelab/portal/DEVICE_PROTOCOL.md.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ui_logic {
struct Point { int16_t x, y; };
struct Box {
  int16_t x, y, w, h;
  bool has(Point p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
};

enum class Gesture : uint8_t { None, Tap, Left, Right, Up, Down };
inline Gesture gesture(Point from, Point to) {
  const int dx = to.x - from.x, dy = to.y - from.y, ax = abs(dx), ay = abs(dy);
  if (ax < 24 && ay < 24) return Gesture::Tap;
  if (ax >= 45 && ax * 2 >= ay * 3) return dx < 0 ? Gesture::Left : Gesture::Right;
  if (ay >= 45 && ay * 2 >= ax * 3) return dy < 0 ? Gesture::Up : Gesture::Down;
  return Gesture::None;  // Too short or too slanted to be sure.
}

// --- Pen lines ---
constexpr size_t kMaxDrawing = 8192;
constexpr uint8_t kColors = 8, kEraser = 7, kStamps = 6, kStampFlag = 0x80;
struct Record {
  bool stamp;
  uint8_t color, size;  // For a stamp, size is the stamp number.
  uint16_t count;
  size_t points;  // Where the points start.
};

// Pen lines in the device protocol's format. Memory has read(offset) and write(offset, byte),
// because the picture memory can't be used through ordinary byte pointers.
template <class Memory> class PenLines {
 public:
  PenLines(Memory& memory, size_t length) : memory_(&memory), length_(length) {}
  size_t length() const { return length_; }

  // Reads the record at offset and moves offset past it. False at the end or on bad data.
  bool next(size_t& offset, Record& record) const {
    if (offset + 7 > length_) return false;
    const uint8_t first = memory_->read(offset);
    record.stamp = first == kStampFlag;
    record.color = record.stamp ? 0 : first;
    record.size = memory_->read(offset + 1);
    record.count = memory_->read(offset + 2) << 8 | memory_->read(offset + 3);
    record.points = offset + 4;
    if (!record.count || record.color >= kColors ||
        (record.stamp ? record.size >= kStamps || record.count != 1 : !record.size || record.size > 24) ||
        record.points + record.count * 3u > length_) return false;
    offset = record.points + record.count * 3u;
    return true;
  }
  Point point(const Record& record, size_t index) const {
    const size_t at = record.points + index * 3;
    const int x = memory_->read(at) << 8 | memory_->read(at + 1), y = memory_->read(at + 2);
    return {int16_t(x > 319 ? 319 : x), int16_t(y > 239 ? 239 : y)};
  }

  bool begin(uint8_t color, uint8_t width, Point at) { return add(color, width, at); }
  bool stamp(uint8_t number, Point at) { return add(kStampFlag, number, at); }
  // Adds to the last line. False when the drawing is full.
  bool extend(Point at) {
    if (last_ >= length_ || length_ + 3 > kMaxDrawing) return false;
    const uint32_t count = (memory_->read(last_ + 2) << 8 | memory_->read(last_ + 3)) + 1;
    put(length_, at);
    length_ += 3;
    memory_->write(last_ + 2, count >> 8);
    memory_->write(last_ + 3, count);
    return true;
  }
  bool undo() {
    size_t offset = 0, start = 0;
    Record record;
    if (!length_) return false;
    while (true) {
      const size_t before = offset;
      if (!next(offset, record)) break;
      start = before;
    }
    length_ = start;
    last_ = kMaxDrawing;
    return true;
  }
  void clear() { length_ = 0; last_ = kMaxDrawing; }
  bool valid() const {
    size_t offset = 0;
    Record record;
    while (next(offset, record)) {}
    return offset == length_;
  }

 private:
  bool add(uint8_t first, uint8_t second, Point at) {
    if (length_ + 7 > kMaxDrawing) return false;
    last_ = length_;
    memory_->write(length_, first);
    memory_->write(length_ + 1, second);
    memory_->write(length_ + 2, 0);
    memory_->write(length_ + 3, 1);
    put(length_ + 4, at);
    length_ += 7;
    return true;
  }
  void put(size_t offset, Point p) {
    memory_->write(offset, p.x >> 8);
    memory_->write(offset + 1, p.x);
    memory_->write(offset + 2, p.y);
  }
  Memory* memory_;
  size_t length_, last_ = kMaxDrawing;
};

// --- Text from the portal ---
struct Row { uint32_t id; bool unread, replay; char time[12], from[16], summary[42]; };
struct Inbox { uint16_t total, unread; uint8_t count; Row rows[3]; };
struct Reply { uint32_t id; char phrase[20]; };
struct Replies { uint8_t count; Reply list[4]; };
struct Weather { char name[16]; int16_t degrees; char words[18]; uint32_t fetched; };
struct Clock { bool hasOffset; int32_t offset; uint8_t count; Weather homes[2]; };

template <size_t N> void copyText(char (&out)[N], const char* text) {
  size_t i = 0;
  for (; text && text[i] && i < N - 1; ++i) out[i] = text[i] >= 32 && text[i] < 127 ? text[i] : ' ';
  out[i] = 0;
}
// Splits one line into tab-separated fields and moves text to the next line. Extra fields are
// ignored. Returns how many were kept, or -1 at the end or for a line cut short.
inline int splitLine(char*& text, const char** fields, int limit) {
  char* end = strchr(text, '\n');
  if (!end) return -1;
  *end = 0;
  int count = 0;
  for (char* at = text; at && count < limit;) {
    fields[count++] = at;
    at = strchr(at, '\t');
    if (at) *at++ = 0;
  }
  text = end + 1;
  return count;
}
inline bool number(const char* text, uint32_t& value) {
  char* end = nullptr;
  if (*text < '0' || *text > '9') return false;
  const unsigned long long parsed = strtoull(text, &end, 10);
  if (*end || parsed > 0xffffffffULL) return false;
  value = parsed;
  return true;
}

inline bool parseInbox(char* text, Inbox& out) {
  out = Inbox{};
  const char* f[7];
  uint32_t total, unread;
  if (splitLine(text, f, 7) < 2 || !number(f[0], total) || !number(f[1], unread)) return false;
  out.total = total > 9999 ? 9999 : total;
  out.unread = unread > 9999 ? 9999 : unread;
  for (int fields; out.count < 3 && (fields = splitLine(text, f, 7)) >= 0;) {
    Row& row = out.rows[out.count];
    if (fields < 7 || !number(f[0], row.id) || !row.id) return false;
    row.unread = f[1][0] == '1';
    row.replay = f[2][0] == '1';
    copyText(row.time, f[4]);
    copyText(row.from, f[5]);
    copyText(row.summary, f[6]);
    ++out.count;
  }
  return true;
}
inline bool parseReplies(char* text, Replies& out) {
  Replies found = {};
  const char* f[2];
  for (int fields; found.count < 4 && (fields = splitLine(text, f, 2)) >= 0;) {
    if (fields < 2 || !number(f[0], found.list[found.count].id)) return false;
    copyText(found.list[found.count++].phrase, f[1]);
  }
  if (!found.count) return false;
  out = found;
  return true;
}
inline void parseClock(char* text, Clock& out) {
  out = Clock{};
  const char* f[5];
  for (int fields; (fields = splitLine(text, f, 5)) >= 0;) {
    if (fields >= 2 && !strcmp(f[0], "offset")) {
      out.offset = atoi(f[1]);
      out.hasOffset = out.offset >= -50400 && out.offset <= 50400;
    } else if (fields >= 5 && !strcmp(f[0], "weather") && out.count < 2) {
      Weather& w = out.homes[out.count];
      if (!number(f[4], w.fetched)) continue;
      copyText(w.name, f[1]);
      w.degrees = atoi(f[2]);
      copyText(w.words, f[3]);
      ++out.count;
    }
  }
}
constexpr uint32_t kWeatherAge = 3 * 60 * 60;
inline bool fresh(const Weather& w, uint32_t now) { return now < w.fetched + kWeatherAge; }

// --- Clock ---
struct Moment { int hour24, minute, weekday, day, month, year; };  // Weekday 0 is Sunday.
inline Moment localTime(uint32_t utc, int32_t offset) {
  const int64_t seconds = int64_t(utc) + offset;
  const int64_t days = seconds / 86400;
  const int rest = seconds % 86400;
  // Calendar date from a day count: Howard Hinnant's civil_from_days, for dates after 1970.
  const int64_t z = days + 719468, era = z / 146097;
  const unsigned doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  const int month = mp < 10 ? mp + 3 : mp - 9;
  return {rest / 3600, rest / 60 % 60, int((days + 4) % 7), int(doy - (153 * mp + 2) / 5 + 1), month,
          int(yoe + era * 400 + (month <= 2))};
}
inline void timeText(char* out, size_t size, const Moment& m, bool half) {
  snprintf(out, size, "%d:%02d%s", m.hour24 % 12 ? m.hour24 % 12 : 12, m.minute,
           !half ? "" : m.hour24 < 12 ? " AM" : " PM");
}
inline void dateText(char* out, size_t size, const Moment& m) {
  static const char* const days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char* const months[] = {"January", "February", "March", "April", "May", "June", "July",
                                       "August", "September", "October", "November", "December"};
  snprintf(out, size, "%s, %s %d", days[m.weekday], months[m.month - 1], m.day);
}

// What to do with an unsent message after the portal answers.
enum class Answer : uint8_t { Sent, Retry, Refused };
inline Answer sendAnswer(int code) {
  if (code == 200 || code == 201) return Answer::Sent;
  // 401 to 405 also come from a portal or proxy that doesn't have messages yet.
  if (code < 400 || code >= 500 || (code >= 401 && code <= 405) || code == 408 || code == 429)
    return Answer::Retry;
  return Answer::Refused;
}
}  // namespace ui_logic
