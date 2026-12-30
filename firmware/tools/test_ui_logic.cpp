// Compiled and run by test_ui_logic.py. Prints nothing when everything passes.
#include <assert.h>
#include <vector>
#include "ui_logic.h"
using namespace ui_logic;
struct Bytes {
  std::vector<uint8_t> data = std::vector<uint8_t>(kMaxDrawing + 64, 0xEE);
  uint8_t read(size_t at) const { return data.at(at); }
  void write(size_t at, uint8_t value) { data.at(at) = value; }
};
static void gestures() {
  assert(gesture({100, 100}, {110, 95}) == Gesture::Tap);
  assert(gesture({200, 100}, {120, 110}) == Gesture::Left);
  assert(gesture({100, 100}, {190, 90}) == Gesture::Right);
  assert(gesture({100, 200}, {110, 100}) == Gesture::Up);
  assert(gesture({100, 20}, {110, 100}) == Gesture::Down);
  assert(gesture({100, 100}, {160, 160}) == Gesture::None);
  assert(gesture({100, 100}, {130, 100}) == Gesture::None);
  assert((Box{10, 10, 5, 5}.has({14, 14})) && !(Box{10, 10, 5, 5}.has({15, 14})));
}
static void lines() {
  Bytes bytes;
  PenLines<Bytes> pen(bytes, 0);
  assert(!pen.undo() && !pen.extend({1, 1}));
  assert(pen.begin(3, 6, {300, 200}) && pen.extend({319, 239}) && pen.length() == 10);
  const uint8_t expected[] = {3, 6, 0, 2, 1, 44, 200, 1, 63, 239};
  assert(!memcmp(bytes.data.data(), expected, 10));
  assert(pen.stamp(5, {10, 20}) && !(bytes.data[10] != 0x80) && pen.valid());
  size_t at = 0;
  Record r;
  assert(pen.next(at, r) && !r.stamp && r.count == 2 && pen.point(r, 1).x == 319 && pen.point(r, 1).y == 239);
  assert(pen.next(at, r) && r.stamp && r.size == 5 && !pen.next(at, r));
  assert(pen.undo() && pen.length() == 10 && !pen.extend({1, 1}));  // An undone line can't grow.
  assert(pen.undo() && pen.length() == 0 && !pen.undo());
  assert(pen.begin(0, 1, {0, 0}));
  int points = 1;
  while (pen.extend({int16_t(points % 320), 5})) ++points;
  assert(pen.length() <= kMaxDrawing && pen.length() > kMaxDrawing - 3 && pen.valid());
  assert(!pen.begin(0, 1, {0, 0}) && !pen.stamp(0, {0, 0}));
  at = 0;
  assert(pen.next(at, r) && r.count == points);
  assert(pen.undo() && pen.length() == 0);
  for (const auto& bad : std::vector<std::vector<uint8_t>>{
           {8, 3, 0, 1, 0, 0, 0}, {1, 0, 0, 1, 0, 0, 0}, {1, 25, 0, 1, 0, 0, 0}, {1, 3, 0, 0, 0, 0, 0},
           {1, 3, 0, 2, 0, 0, 0}, {0x80, 6, 0, 1, 0, 0, 0}, {0x80, 1, 0, 2, 0, 0, 0, 0, 0, 0}, {1, 3, 0}}) {
    Bytes b;
    std::copy(bad.begin(), bad.end(), b.data.begin());
    assert(!PenLines<Bytes>(b, bad.size()).valid());
  }
}
static void text() {
  char inbox[] = "12\t3\n9\t1\t0\twords\t6:42\tWebsite\tGood luck today!\textra\n8\t0\t1\tdrawing\tFri\tDisplay 2\tDrawing\n";
  Inbox box;
  assert(parseInbox(inbox, box) && box.total == 12 && box.unread == 3 && box.count == 2);
  assert(box.rows[0].id == 9 && box.rows[0].unread && !box.rows[0].replay && !strcmp(box.rows[0].summary, "Good luck today!"));
  assert(box.rows[1].replay && !strcmp(box.rows[1].from, "Display 2") && !strcmp(box.rows[1].time, "Fri"));
  char empty[] = "0\t0\n", page[] = "<html>\n", none[] = "";
  assert(parseInbox(empty, box) && !box.count && !parseInbox(page, box) && !parseInbox(none, box));
  char huge[] = "1\t1\n99999999999\t1\t0\twords\t1\ta\tb\n";
  assert(!parseInbox(huge, box));
  char replies[] = "4\tOn my way\n7\tThis phrase is much longer than allowed\n";
  Replies list = {};
  assert(parseReplies(replies, list) && list.count == 2 && list.list[1].id == 7 && strlen(list.list[1].phrase) == 19);
  char bad[] = "<html>\n";
  assert(!parseReplies(bad, list) && list.count == 2);  // The saved list survives a bad answer.
  char clock[] = "offset\t-18000\nnew\tthing\nweather\tDisplay 1\t-4\train\t1893456000\nweather\tDisplay 2\t58\t\t1893456000\ncredit\tx\n";
  Clock c;
  parseClock(clock, c);
  assert(c.hasOffset && c.offset == -18000 && c.count == 2 && c.homes[0].degrees == -4 && !c.homes[1].words[0]);
  assert(fresh(c.homes[0], 1893456000 + 10799) && !fresh(c.homes[0], 1893456000 + 10800));
}
static void clocks() {
  char line[40];
  Moment m = localTime(1798328640, -18000);  // 2026-12-26 23:44 UTC
  timeText(line, sizeof line, m, true);
  assert(!strcmp(line, "6:44 PM"));
  dateText(line, sizeof line, m);
  assert(!strcmp(line, "Saturday, December 26") && m.year == 2026);
  m = localTime(1835395200, 0);  // Leap day, 2028-02-29 00:00 UTC
  timeText(line, sizeof line, m, true);
  assert(!strcmp(line, "12:00 AM") && m.day == 29 && m.month == 2);
  timeText(line, sizeof line, localTime(1835395200, 43200), false);
  assert(!strcmp(line, "12:00"));
}
static void answers() {
  for (int code : {200, 201}) assert(sendAnswer(code) == Answer::Sent);
  for (int code : {-1, 0, 302, 401, 403, 404, 405, 408, 429, 500, 502}) assert(sendAnswer(code) == Answer::Retry);
  for (int code : {400, 413, 422}) assert(sendAnswer(code) == Answer::Refused);
}
int main() { gestures(); lines(); text(); clocks(); answers(); }
