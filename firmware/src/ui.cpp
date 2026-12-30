#include <Arduino.h>
#include <esp_task_wdt.h>
#include <time.h>
#include "art.h"
#include "frame.h"
#include "ota.h"
#include "player.h"
#include "settings.h"
#include "sound.h"
#include "touch.h"
#include "ui.h"

namespace ui {
namespace {
using namespace ui_logic;
using art::Face;
using player::Kind;
using player::Loan;
using player::Mode;
using player::News;

constexpr uint32_t kIdleMs = 60000, kPhotoMs = 5000, kHoldMs = 5000, kButtonsMs = 5000;
constexpr uint8_t kLightChannel = 0, kLights[] = {30, 65, 110, 170, 255};
constexpr int kFootTop = 190, kCanvas = kFootTop;

enum class Screen : uint8_t { Start, Photos, Home, Clock, Inbox, Card, Replies, Draw, SendTo, Sent, Calibrate };
enum class Panel : uint8_t { None, Colors, Pens };
enum class Wait : uint8_t { None, Page, Card, Lines, Paper };  // What the screen has asked for.

TFT_eSPI* tft = nullptr;
Screen screen = Screen::Start;
uint32_t lastTouch = 0, lastPhoto = 0, screenSince = 0;
Point pressedAt = {};
uint32_t pressedSince = 0;
bool pressIgnored = false;  // The rest of a press that already did something.

// The loan in hand, if any, and the answer being waited for.
bool holding = false;
Loan loan = {};
Wait waiting = Wait::None;
uint8_t ticket = 0;
bool failed = false;

// Inbox. pages[n] is where page n starts.
Inbox inbox = {};
constexpr int kPages = 24;
uint32_t pages[kPages] = {};
int page = 0, openRow = 0;
bool openFirst = false;

// Reading a message.
bool buttonsShown = false, replaying = false;
uint32_t buttonsSince = 0;
size_t replayAt = 0, replayPoint = 0;
Record replayRecord = {};
Point replayFrom = {};

// Drawing. The pen lines live in the borrowed picture memory.
frame::Memory memory;
PenLines<frame::Memory> pen(memory, 0);
Panel panel = Panel::None;
uint8_t color = 1, width = 5, stampChosen = 0xFF, sendTo = 0;
bool penDown = false, drawFull = false, afterReply = false;
uint32_t clearAsked = 0, fullSince = 0;
Point penAt = {};
Replies replies = {};
enum class Outcome : uint8_t { Sending, Sent, Waiting, Refused, NotSaved } outcome = Outcome::Sending;

uint8_t light = 4;
bool soundOn = true;
int shownMinute = -1;
uint32_t envelopeFor = 0, chimed = 0;
bool photoOnGlass = false;

// Calibration.
TouchPair rawCorners[4];
int corner = 0;
float sumX = 0, sumY = 0;
int samples = 0;
const char* calibrationNote = "";

void paintHere() { paint(*tft); }
void setLight(int step) {
  light = constrain(step, 0, 4);
  ledcWrite(kLightChannel, kLights[light]);
}
Moment now() {
  ui_logic::Clock clock;
  player::clock(clock);
  return localTime(time(nullptr), clock.offset);
}
bool timeKnown() { return time(nullptr) >= 1735689600; }

void release(bool shown) {
  if (!holding) return;
  holding = false;
  player::giveBack(shown);
}
// Puts an unfinished drawing away safely before the memory is used for something else.
void leaveDrawing() {
  if (!holding || loan.kind != Kind::Paper) return;
  holding = false;
  player::keepDrawing(pen.length());
}
void show(Screen next) {
  if (screen == Screen::Draw || screen == Screen::SendTo) {
    if (next != Screen::Draw && next != Screen::SendTo) leaveDrawing();
  }
  if (next != Screen::Card && (loan.kind == Kind::Card || loan.kind == Kind::Lines)) release(true);
  if (next != Screen::Draw && next != Screen::SendTo && next != Screen::Card) waiting = Wait::None;
  screen = next;
  screenSince = millis();
  panel = Panel::None;
  replaying = false;
  Serial.printf("[UI] Screen: %s\n", screenName());
}
void go(Screen next) { show(next); paintHere(); }

// The next photo appears as soon as it is ready.
void staticOnScreen() {
  lastPhoto = 0;
  envelopeFor = 0;
  photoOnGlass = false;
  player::needPicture();
}
void toPhotos() {
  player::setMode(Mode::Photos);
  show(Screen::Photos);
  staticOnScreen();
  art::snow(*tft, "CH 03");
}
void toClock() {
  player::setMode(Mode::Clock);
  art::snow(*tft, "CH 04");
  delay(150);
  go(Screen::Clock);
}
void toHome() {
  player::setMode(Mode::Menu);
  go(Screen::Home);
}

// --- Messages ---
void openPage(int wanted) {
  page = constrain(wanted, 0, kPages - 1);
  openFirst = false;
  player::setMode(Mode::Messages);
  show(Screen::Inbox);
  inbox = {};
  failed = false;
  waiting = Wait::Page;
  ticket = player::askInbox(pages[page]);
  paintHere();
}
void openCard(int row) {
  openRow = row;
  const uint32_t id = inbox.rows[row].id;
  show(Screen::Card);
  release(true);
  failed = false;
  waiting = Wait::Card;
  ticket = player::askCard(id);
  paintHere();
}
bool hasOlder() { return inbox.count == 3 && page * 3 + 3 < inbox.total && page + 1 < kPages; }
void olderPage() {
  pages[page + 1] = inbox.rows[inbox.count - 1].id;
  openPage(page + 1);
}
bool hasNext() { return openRow + 1 < inbox.count || hasOlder(); }

const char* kCardButtons[] = {"Back", "Replay", "Next", "Reply"};
int cardButtons(uint8_t* which) {
  int count = 0;
  which[count++] = 0;
  if (loan.replay) which[count++] = 1;
  if (hasNext()) which[count++] = 2;
  which[count++] = 3;
  return count;
}
void paintCardButtons(TFT_eSPI& d) {
  uint8_t which[4];
  const int count = cardButtons(which);
  for (int i = 0; i < count; ++i) {
    const Box box{int16_t(320 * i / count), kFootTop, int16_t(320 * (i + 1) / count - 320 * i / count), 50};
    art::button(d, box, kCardButtons[which[i]], which[i] == 3);
  }
}

// --- Pen lines ---
void drawPoint(TFT_eSPI& d, const Record& r, Point from, Point to) {
  if (r.stamp) art::stamp(d, r.size, to.x, to.y, 40);
  else art::line(d, from, to, r.size, art::inks[r.color]);
}
void paintCanvas(TFT_eSPI& d) {
  d.fillRect(0, 0, 320, 240, art::kPaper);  // Lines may run under the buttons, which are painted afterward.
  size_t at = 0;
  Record r;
  while (pen.next(at, r)) {
    Point from = pen.point(r, 0);
    drawPoint(d, r, from, from);
    for (size_t i = 1; i < r.count; ++i) {
      const Point to = pen.point(r, i);
      drawPoint(d, r, from, to);
      from = to;
      if (i % 32 == 0) esp_task_wdt_reset();
    }
    esp_task_wdt_reset();
  }
}
constexpr int kToolWidth[] = {48, 48, 56, 56, 54, 58};
Box tool(int index) {
  int x = 0;
  for (int i = 0; i < index; ++i) x += kToolWidth[i];
  return {int16_t(x), kFootTop, int16_t(kToolWidth[index]), 50};
}
bool clearSure() { return clearAsked && millis() - clearAsked < 3000; }
void paintTools(TFT_eSPI& d) {
  art::button(d, tool(0), "", false, panel == Panel::Colors);
  d.fillCircle(24, 214, 13, art::kInk);
  d.fillCircle(24, 214, 12, art::inks[color]);
  art::button(d, tool(1), "Pen", false, panel == Panel::Pens);
  art::button(d, tool(2), "Undo");
  art::button(d, tool(3), clearSure() ? "Sure?" : "Clear", clearSure());
  art::button(d, tool(4), "Close");
  art::button(d, tool(5), "Send", true);
}
constexpr uint8_t kWidths[] = {5, 11, 22};
Box swatch(int i) { return {int16_t(i % 4 * 80), int16_t(78 + i / 4 * 56), 80, 56}; }
Box penBox(int i) { return i < 3 ? Box{int16_t(i * 107), 78, 107, 50} : Box{int16_t((i - 3) * 53), 128, 53, 62}; }
void paintPanel(TFT_eSPI& d) {
  if (panel == Panel::None) return;
  d.fillRect(0, 76, 320, 114, art::kTan);
  d.fillRect(0, 76, 320, 2, art::kInk);
  if (panel == Panel::Colors) {
    for (int i = 0; i < kColors; ++i) {
      const Box b = swatch(i);
      const int x = b.x + 40, y = b.y + 28;
      d.fillCircle(x, y, 20, i == color ? art::kPale : art::kTan);
      d.fillCircle(x, y, 17, art::kInk);
      d.fillCircle(x, y, 16, art::inks[i]);
      if (i == kEraser) art::text(d, "Erase", x, y - 1, Face::Small, art::kInk);
    }
    return;
  }
  for (int i = 0; i < 3; ++i) {
    const Box b = penBox(i);
    if (width == kWidths[i] && stampChosen == 0xFF) d.fillRect(b.x + 4, b.y + 4, b.w - 8, b.h - 8, art::kPale);
    d.fillCircle(b.x + b.w / 2, b.y + b.h / 2, kWidths[i] / 2, art::kInk);
  }
  for (int i = 0; i < kStamps; ++i) {
    const Box b = penBox(i + 3);
    if (stampChosen == i) d.fillRect(b.x + 2, b.y + 4, b.w - 4, b.h - 8, art::kPale);
    art::stamp(d, i, b.x + b.w / 2, b.y + b.h / 2, 38);
  }
}
void openDrawing(uint8_t to) {
  sendTo = to;
  player::setMode(Mode::Menu);
  show(Screen::Draw);
  release(true);
  pen = PenLines<frame::Memory>(memory, 0);
  failed = drawFull = false;
  clearAsked = 0;
  waiting = Wait::Paper;
  ticket = player::askPaper();
  paintHere();
}

// --- Painting ---
void message(TFT_eSPI& d, const char* first, const char* second, uint16_t ink) {
  art::text(d, first, 160, second ? 100 : 112, Face::Title, ink);
  if (second) art::text(d, second, 160, 128, Face::Text, ink);
}
void paintHome(TFT_eSPI& d) {
  static const char* const names[] = {"Pictures", "Messages", "Draw", "Clock"};
  d.fillRect(0, 0, 320, 240, art::kNight);
  art::text(d, "Mini TV", 12, 22, Face::Title, art::kCream, ML_DATUM);
  if (timeKnown()) {
    char clock[12];
    timeText(clock, sizeof(clock), now(), true);
    art::text(d, clock, 308, 22, Face::Text, art::kCream, MR_DATUM);
  }
  uint32_t newest;
  const int unread = player::unread(newest);
  for (int i = 0; i < 4; ++i) {
    const int x = i % 2 ? 164 : 12, y = i < 2 ? 44 : 117;
    d.fillRoundRect(x, y, 144, 65, 6, art::kTan);
    art::icon(d, art::Icon(i), x + 10, y + 17);
    art::text(d, names[i], x + 56, y + 31, Face::Text, art::kInk, ML_DATUM);
    if (i == 1 && unread) art::badge(d, x + 130, y + 14, unread);
  }
  art::button(d, {0, kFootTop, 107, 50}, "Dimmer");
  art::button(d, {107, kFootTop, 107, 50}, "Brighter");
  art::button(d, {214, kFootTop, 106, 50}, soundOn ? "Sound on" : "Sound off");
}
void paintClock(TFT_eSPI& d) {
  d.fillRect(0, 0, 320, 240, art::kNight);
  art::text(d, "CH 04", 308, 18, Face::Title, art::kGreen, MR_DATUM);
  if (!timeKnown()) { message(d, "Finding the time...", nullptr, art::kCream); return; }
  const Moment m = now();
  char line[48];
  timeText(line, sizeof(line), m, false);
  art::text(d, line, 160, 78, Face::Huge, art::kCream);
  dateText(line, sizeof(line), m);
  art::text(d, line, 160, 134, Face::Text, art::kCream);
  ui_logic::Clock clock;
  player::clock(clock);
  int count = 0;
  for (int i = 0; i < clock.count; ++i) count += fresh(clock.homes[i], time(nullptr));
  for (int i = 0, shown = 0; i < clock.count; ++i) {
    const Weather& w = clock.homes[i];
    if (!fresh(w, time(nullptr))) continue;
    const int x = count == 1 ? 160 : shown ? 240 : 80;
    ++shown;
    snprintf(line, sizeof(line), "%d", w.degrees);
    art::text(d, line, x, 172, Face::Title, art::kCream);
    d.drawCircle(x + d.textWidth(line) / 2 + 6, 165, 3, art::kCream);
    snprintf(line, sizeof(line), w.words[0] ? "%s, %s" : "%s", w.name, w.words);
    art::fitted(d, line, x, 196, 152, Face::Text, art::kCream, MC_DATUM);
  }
  if (count) art::text(d, "Weather data by Open-Meteo.com", 160, 228, Face::Small, art::kRule);
}
void paintInbox(TFT_eSPI& d) {
  d.fillRect(0, 0, 320, 240, art::kPaper);
  art::text(d, "Messages", 12, 20, Face::Title, art::kInk, ML_DATUM);
  if (waiting == Wait::Page) message(d, "Loading...", nullptr, art::kInk);
  else if (failed) message(d, "Can't reach the website.", "Go back and try again.", art::kInk);
  else if (!inbox.count) message(d, "No messages yet.", nullptr, art::kInk);
  else {
    char line[24];
    snprintf(line, sizeof(line), "%d of %d", page + 1, (inbox.total + 2) / 3);
    art::text(d, line, 308, 20, Face::Small, art::kMuted, MR_DATUM);
  }
  for (int i = 0; i < inbox.count; ++i) {
    const Row& row = inbox.rows[i];
    const int y = 40 + i * 50;
    d.drawFastHLine(0, y, 320, art::kRule);
    if (row.unread) d.fillCircle(14, y + 16, 4, art::kRust);
    art::text(d, row.from, 26, y + 15, Face::Bold, art::kInk, ML_DATUM);
    art::text(d, row.time, 308, y + 16, Face::Small, art::kMuted, MR_DATUM);
    art::fitted(d, row.summary, 26, y + 35, 282, Face::Text, art::kInk, ML_DATUM);
  }
  art::button(d, {0, kFootTop, 107, 50}, "Back");
  if (page) art::button(d, {107, kFootTop, 107, 50}, "Newer");
  if (hasOlder()) art::button(d, {214, kFootTop, 106, 50}, "Older");
}
void paintCard(TFT_eSPI& d) {
  if (waiting == Wait::Card || failed) {
    d.fillRect(0, 0, 320, 240, art::kPaper);
    if (failed) message(d, "Can't open this message.", "Tap to go back.", art::kInk);
    else message(d, "Loading...", nullptr, art::kInk);
    return;
  }
  if (holding && loan.kind == Kind::Card) frame::draw(d, 0, buttonsShown ? kFootTop : 240);
  if (buttonsShown) paintCardButtons(d);
}
void paintReplies(TFT_eSPI& d) {
  d.fillRect(0, 0, 320, 240, art::kNight);
  art::text(d, "Reply", 12, 22, Face::Title, art::kCream, ML_DATUM);
  if (player::sendBusy()) message(d, "The last message is", "still waiting to be sent.", art::kCream);
  else if (!replies.count) message(d, "No quick replies yet.", "They are set on the website.", art::kCream);
  else for (int i = 0; i < replies.count; ++i) {
    const int x = i % 2 ? 164 : 10, y = i < 2 ? 44 : 114;
    d.fillRoundRect(x, y, 146, 62, 6, art::kTan);
    art::fitted(d, replies.list[i].phrase, x + 73, y + 30, 138, Face::Text, art::kInk, MC_DATUM);
  }
  art::button(d, {0, kFootTop, 130, 50}, "Back");
  art::button(d, {130, kFootTop, 190, 50}, "Draw a reply", true);
}
void paintDraw(TFT_eSPI& d) {
  if (waiting == Wait::Paper) {
    d.fillRect(0, 0, 320, 240, art::kPaper);
    message(d, "Getting the paper...", nullptr, art::kInk);
    return;
  }
  paintCanvas(d);
  paintPanel(d);
  paintTools(d);
}
void paintSendTo(TFT_eSPI& d) {
  static const char* const names[] = {"The website", "The other TV", "Both"};
  d.fillRect(0, 0, 320, 240, art::kNight);
  art::text(d, "Send it to", 12, 22, Face::Title, art::kCream, ML_DATUM);
  if (player::sendBusy()) message(d, "The last message is still waiting.", "This drawing is saved for later.", art::kCream);
  else for (int i = 0; i < 3; ++i) {
    d.fillRoundRect(12, 44 + i * 48, 296, 43, 6, art::kTan);
    art::text(d, names[i], 160, 64 + i * 48, Face::Text, art::kInk);
  }
  art::button(d, {0, kFootTop, 320, 50}, "Back");
}
void paintSent(TFT_eSPI& d) {
  d.fillRect(0, 0, 320, 240, art::kNight);
  switch (outcome) {
    case Outcome::Sending: message(d, "Sending...", nullptr, art::kCream); break;
    case Outcome::Sent: art::stamp(d, 0, 160, 56, 40); message(d, "Sent!", nullptr, art::kCream); break;
    case Outcome::Waiting: message(d, "Saved.", "It will send later.", art::kCream); break;
    case Outcome::Refused: message(d, "The website didn't accept it.", nullptr, art::kCream); break;
    case Outcome::NotSaved: message(d, "Couldn't save it.", "Please try again.", art::kCream); break;
  }
  art::button(d, {0, kFootTop, 160, 50}, "Pictures");
  art::button(d, {160, kFootTop, 160, 50}, afterReply ? "Messages" : "Draw another");
}
constexpr int kInset = 30;
const TouchPair corners[] = {{kInset, kInset}, {320 - kInset, kInset}, {320 - kInset, 240 - kInset}, {kInset, 240 - kInset}};
void paintCalibrate(TFT_eSPI& d) {
  d.fillRect(0, 0, 320, 240, art::kNight);
  art::text(d, "Set up touch", 160, 88, Face::Title, art::kCream);
  art::text(d, "Hold on each cross until it moves.", 160, 118, Face::Text, art::kCream);
  if (calibrationNote[0]) art::text(d, calibrationNote, 160, 146, Face::Text, art::kStar);
  const int x = corners[corner].x, y = corners[corner].y;
  d.drawFastHLine(x - 11, y, 23, art::kGreen);
  d.drawFastVLine(x, y - 11, 23, art::kGreen);
  d.drawCircle(x, y, 6, art::kGreen);
}

// --- Taps ---
int thirds(Point at) { return at.x < 107 ? 0 : at.x < 214 ? 1 : 2; }
void tapHome(Point at) {
  if (at.y >= kFootTop) {
    const int which = thirds(at);
    if (which == 2) { soundOn = !soundOn; settings::saveSound(soundOn); if (soundOn) sound::chime(); paintHere(); return; }
    setLight(light + (which ? 1 : -1));
    settings::saveBrightness(light);
    return;
  }
  if (at.y < 44) return;
  switch ((at.y >= 113 ? 2 : 0) + (at.x >= 160)) {
    case 0: toPhotos(); break;
    case 1: pages[0] = 0; openPage(0); break;
    case 2: openDrawing(0); break;
    case 3: toClock(); break;
  }
}
void tapInbox(Point at) {
  if (at.y >= kFootTop) {
    const int which = thirds(at);
    if (which == 0) toHome();
    else if (which == 1 && page) openPage(page - 1);
    else if (which == 2 && hasOlder()) olderPage();
    return;
  }
  const int row = (at.y - 40) / 50;
  if (at.y >= 40 && row < inbox.count) openCard(row);
}
void tapCard(Point at) {
  if (failed) { openPage(page); return; }
  if (waiting == Wait::Card) return;
  if (replaying || waiting == Wait::Lines) { openCard(openRow); return; }  // Skip to the finished card.
  if (!buttonsShown || at.y < kFootTop) {
    buttonsShown = !buttonsShown;
    buttonsSince = millis();
    if (holding) { frame::draw(*tft, kFootTop, 240); if (buttonsShown) paintCardButtons(*tft); }
    return;
  }
  uint8_t which[4];
  const int count = cardButtons(which);
  switch (which[min(at.x * count / 320, count - 1)]) {
    case 0: openPage(page); break;
    case 1: {
      const uint32_t id = loan.id;
      buttonsShown = false;
      release(true);
      waiting = Wait::Lines;
      ticket = player::askLines(id);
      tft->fillRect(0, kFootTop, 320, 50, art::kTan);
      art::text(*tft, "Loading...", 160, 214, Face::Text, art::kInk);
      break;
    }
    case 2:
      if (openRow + 1 < inbox.count) openCard(openRow + 1);
      else { olderPage(); openFirst = true; }
      break;
    case 3:
      sendTo = loan.sender;
      settings::replies(replies);
      go(Screen::Replies);
      break;
  }
}
void sentScreen(bool reply) {
  afterReply = reply;
  outcome = Outcome::Sending;
  go(Screen::Sent);
}
void tapReplies(Point at) {
  if (at.y >= kFootTop) {
    if (at.x < 130) openPage(page);
    else openDrawing(sendTo);
    return;
  }
  const int which = (at.y >= 110 ? 2 : 0) + (at.x >= 160);
  if (at.y < 44 || which >= replies.count || player::sendBusy()) return;
  if (player::sendReply(replies.list[which].id, sendTo)) sentScreen(true);
}
void send(uint8_t to) {
  if (player::sendBusy() || !holding || !pen.length()) return;
  holding = false;
  player::sendDrawing(pen.length(), to);
  sentScreen(false);
}
void tapTools(Point at) {
  int which = 0;
  while (which < 5 && !tool(which).has(at)) ++which;
  const Panel before = panel;
  panel = Panel::None;
  const bool sure = clearSure();
  clearAsked = 0;
  switch (which) {
    case 0: if (before != Panel::Colors) panel = Panel::Colors; break;
    case 1: if (before != Panel::Pens) panel = Panel::Pens; break;
    case 2: pen.undo(); drawFull = false; break;
    case 3:
      if (sure) { pen.clear(); drawFull = false; }
      else if (pen.length()) clearAsked = millis();
      break;
    case 4: toHome(); return;
    case 5:
      if (!pen.length()) break;
      if (sendTo && !player::sendBusy()) send(sendTo);
      else go(Screen::SendTo);
      return;
  }
  if (which == 3 && clearAsked && before == Panel::None) paintTools(*tft);  // Nothing else changed.
  else paintHere();
}
void tapPanel(Point at) {
  if (panel == Panel::Colors) {
    for (int i = 0; i < kColors; ++i) if (swatch(i).has(at)) { color = i; stampChosen = 0xFF; }
  } else {
    for (int i = 0; i < 9; ++i) {
      if (!penBox(i).has(at)) continue;
      if (i < 3) { width = kWidths[i]; stampChosen = 0xFF; }
      else stampChosen = i - 3;
    }
  }
  panel = Panel::None;
  paintHere();
}
void sayFull() {
  tft->fillRect(0, kFootTop, 320, 50, art::kInk);
  art::text(*tft, "The paper is full. Send, undo or clear.", 160, 213, Face::Text, art::kCream);
  fullSince = millis();
}
void penStart(Point at) {
  drawFull = stampChosen != 0xFF ? !pen.stamp(stampChosen, at) : !pen.begin(color, width, at);
  if (drawFull) { sayFull(); return; }
  penDown = stampChosen == 0xFF;
  penAt = at;
  const Record r{stampChosen != 0xFF, color, stampChosen != 0xFF ? stampChosen : width, 1, 0};
  tft->setViewport(0, 0, 320, kCanvas);
  drawPoint(*tft, r, at, at);
  tft->resetViewport();
}
void penMove(Point at) {
  // Points a few pixels apart keep the drawing small. The portal smooths them.
  if (!penDown || at.y >= kCanvas || (abs(at.x - penAt.x) < 3 && abs(at.y - penAt.y) < 3)) return;
  if (!pen.extend(at)) { penDown = false; drawFull = true; sayFull(); return; }
  tft->setViewport(0, 0, 320, kCanvas);
  art::line(*tft, penAt, at, width, art::inks[color]);
  tft->resetViewport();
  penAt = at;
}
void tapSendTo(Point at) {
  if (at.y >= kFootTop) { go(Screen::Draw); return; }
  if (at.y >= 44 && !player::sendBusy()) send(min((at.y - 44) / 48, 2) + 1);  // Matches the kTo values.
}
void tapSent(Point at) {
  if (at.y < kFootTop) return;
  if (at.x < 160) toPhotos();
  else if (afterReply) openPage(page);
  else openDrawing(0);
}
void swipePhotos(Gesture gesture) {
  switch (gesture) {
    case Gesture::Tap: toHome(); break;
    case Gesture::Right:
      player::previousPhoto();
      art::snow(*tft, "CH 03");
      staticOnScreen();
      break;
    case Gesture::Left:
      art::snow(*tft, "CH 03");
      staticOnScreen();
      break;
    case Gesture::Up:
    case Gesture::Down: toClock(); break;
    case Gesture::None: break;
  }
}
void startCalibration(const char* note) {
  player::setMode(Mode::Menu);
  corner = samples = 0;
  sumX = sumY = 0;
  calibrationNote = note;
  pressIgnored = true;
  go(Screen::Calibrate);
}
void calibrate(const touch::Press& press) {
  if (press.phase == touch::Phase::Up || press.phase == touch::Phase::Cancel) { samples = 0; sumX = sumY = 0; pressIgnored = false; return; }
  if (pressIgnored || press.phase == touch::Phase::None) return;
  // The first readings are skipped because they wander while the pressure builds up.
  if (++samples <= 8) return;
  sumX += press.raw.x;
  sumY += press.raw.y;
  if (samples < 32) return;
  rawCorners[corner] = {sumX / 24, sumY / 24};
  samples = 0;
  sumX = sumY = 0;
  pressIgnored = true;
  if (++corner < 4) { paintHere(); return; }
  corner = 0;
  TouchCalibration2D fit;
  float worst = 0;
  if (!fitTouch(rawCorners, corners, 4, fit, worst) || worst > 6) {
    startCalibration("That didn't line up. Try again.");
    return;
  }
  Serial.printf("[Touch] Calibrated, corners agree within %.1f px.\n", worst);
  touch::setCalibration(fit);
  toHome();
}

bool onPhotos() { return screen == Screen::Photos || screen == Screen::Start; }
void onPress(const touch::Press& press) {
  if (press.phase == touch::Phase::None) return;
  // New firmware must show a photo soon after an update or it is undone for good. Nothing may
  // get in the way of that, not even a person.
  if (ota::testing()) return;
  lastTouch = millis();
  if (screen == Screen::Calibrate) { calibrate(press); return; }
  if (press.phase == touch::Phase::Down) {
    pressIgnored = false;
    pressedAt = press.at;
    pressedSince = millis();
    if (onPhotos() && !touch::calibrated()) { startCalibration(""); return; }
    if (screen == Screen::Draw && holding && panel == Panel::None && press.at.y < kCanvas) {
      pressIgnored = true;
      penStart(press.at);
    }
    return;
  }
  if (press.phase == touch::Phase::Move) {
    if (penDown) penMove(press.at);
    // Works even when the calibration is badly off, because it doesn't matter where you press.
    if (onPhotos() && !pressIgnored && gesture(pressedAt, press.at) == Gesture::Tap &&
        millis() - pressedSince >= kHoldMs) startCalibration("");
    return;
  }
  penDown = false;
  if (press.phase == touch::Phase::Cancel) { pressIgnored = false; return; }
  if (pressIgnored) { pressIgnored = false; return; }
  const Gesture made = gesture(pressedAt, press.at);
  if (onPhotos()) { swipePhotos(made); return; }
  if (screen == Screen::Clock) {
    if (made == Gesture::Up || made == Gesture::Down) toPhotos();
    else if (made == Gesture::Tap) toHome();
    return;
  }
  if (made != Gesture::Tap) return;
  switch (screen) {
    case Screen::Home: tapHome(pressedAt); break;
    case Screen::Inbox: tapInbox(pressedAt); break;
    case Screen::Card: tapCard(pressedAt); break;
    case Screen::Replies: tapReplies(pressedAt); break;
    case Screen::Draw:
      if (waiting == Wait::Paper) break;
      if (pressedAt.y >= kFootTop) tapTools(pressedAt);
      else if (panel != Panel::None) { if (pressedAt.y >= 78) tapPanel(pressedAt); else { panel = Panel::None; paintHere(); } }
      break;
    case Screen::SendTo: tapSendTo(pressedAt); break;
    case Screen::Sent: tapSent(pressedAt); break;
    default: break;
  }
}

// --- Things that happen by themselves ---
void showEnvelope() {
  uint32_t newest;
  const int unread = player::unread(newest);
  envelopeFor = unread;
  if (unread) art::envelope(*tft, unread);
}
void showPhoto() {
  frame::draw(*tft, 0, 240);
  lastPhoto = millis();
  if (!lastPhoto) lastPhoto = 1;
  release(true);
  photoOnGlass = true;
  showEnvelope();
}
void updateLoans() {
  if (holding) return;
  if (onPhotos()) {
    if (lastPhoto && millis() - lastPhoto < kPhotoMs) return;
  } else if (waiting == Wait::None || waiting == Wait::Page) return;  // A photo can wait in the queue.
  if (!player::take(loan)) return;
  holding = true;
  if (onPhotos()) {
    if (loan.kind != Kind::Photo) {  // An answer that came too late.
      release(false);
      return;
    }
    if (screen == Screen::Start) show(Screen::Photos);
    showPhoto();
    return;
  }
  const Kind wanted = waiting == Wait::Card ? Kind::Card : waiting == Wait::Lines ? Kind::Lines : Kind::Paper;
  if (loan.kind != wanted || loan.ticket != ticket) { release(false); return; }
  waiting = Wait::None;
  if (wanted == Kind::Card) {
    buttonsShown = true;
    buttonsSince = millis();
    paintHere();
    if (inbox.rows[openRow].unread) player::opened(loan.id);
    inbox.rows[openRow].unread = false;
  } else if (wanted == Kind::Lines) {
    pen = PenLines<frame::Memory>(memory, loan.length);
    replaying = true;
    replayAt = replayPoint = 0;
    replayRecord = {};
    tft->fillRect(0, 0, 320, 240, art::kPaper);
  } else {
    pen = PenLines<frame::Memory>(memory, loan.length);
    if (!pen.valid()) pen.clear();
    paintHere();
  }
}
void updateReplay() {
  if (!replaying) return;
  static uint32_t last = 0;
  if (millis() - last < 16) return;
  last = millis();
  // Long drawings go faster, so every replay takes under about ten seconds.
  for (int budget = 1 + loan.length / 1800; budget > 0; --budget) {
    if (replayPoint >= replayRecord.count) {
      if (!pen.next(replayAt, replayRecord)) {
        replaying = false;
        openCard(openRow);  // Lines don't include the words or picture, so show the card again.
        return;
      }
      replayPoint = 0;
      replayFrom = pen.point(replayRecord, 0);
    }
    const Point to = pen.point(replayRecord, replayPoint++);
    drawPoint(*tft, replayRecord, replayFrom, to);
    replayFrom = to;
  }
}
void updateNews() {
  player::Item item;
  while (player::hear(item)) {
    if (item.news == News::Inbox || item.news == News::Failed) {
      if (item.ticket != ticket || waiting == Wait::None) continue;
      const Wait was = waiting;
      waiting = Wait::None;
      if (item.news == News::Failed) {
        failed = true;
        openFirst = false;
        if (was == Wait::Lines) { openCard(openRow); continue; }
      } else {
        player::inbox(inbox);
        if (openFirst && inbox.count) { openFirst = false; openCard(0); continue; }
      }
      paintHere();
      continue;
    }
    if (screen != Screen::Sent) continue;
    outcome = item.news == News::Sent ? Outcome::Sent : item.news == News::Waiting ? Outcome::Waiting
              : item.news == News::Refused ? Outcome::Refused : Outcome::NotSaved;
    paintHere();
  }
}
void updateClock() {
  uint32_t waitingId;
  if (onPhotos() && photoOnGlass && player::unread(waitingId) > envelopeFor) showEnvelope();
  if (screen != Screen::Clock && screen != Screen::Home) return;
  const int minute = timeKnown() ? now().minute : -1;
  uint32_t newest;
  const uint32_t unread = player::unread(newest);
  if (minute == shownMinute && unread == envelopeFor) return;
  shownMinute = minute;
  envelopeFor = unread;
  paintHere();
}
void updateChime() {
  uint32_t newest;
  if (!player::unread(newest) || newest <= chimed || penDown) return;
  if (soundOn && !player::quiet()) return;  // Wait until no secure connection is open.
  chimed = newest;
  settings::saveChimed(newest);
  if (soundOn) sound::chime();
}
void updateIdle() {
  if (fullSince && millis() - fullSince >= 2000) {
    fullSince = 0;
    if (screen == Screen::Draw && holding && !penDown) paintTools(*tft);
  }
  if (screen == Screen::Photos || screen == Screen::Clock || screen == Screen::Start) return;
  if (player::closeMenus()) { toPhotos(); return; }
  if (millis() - lastTouch >= kIdleMs && !replaying) { toPhotos(); return; }
  if (screen == Screen::Card && buttonsShown && holding && millis() - buttonsSince >= kButtonsMs) {
    buttonsShown = false;
    frame::draw(*tft, kFootTop, 240);
  }
  if (screen == Screen::Draw && clearAsked && !clearSure() && panel == Panel::None && !penDown && holding) {
    clearAsked = 0;
    paintTools(*tft);
  }
}
}  // namespace

const char* screenName() {
  static const char* const names[] = {"start", "photos", "home", "clock", "inbox", "card", "replies", "draw", "send to", "sent", "calibrate"};
  return names[int(screen)];
}
void paint(TFT_eSPI& d) {
  switch (screen) {
    case Screen::Home: paintHome(d); break;
    case Screen::Clock: paintClock(d); break;
    case Screen::Inbox: paintInbox(d); break;
    case Screen::Card: paintCard(d); break;
    case Screen::Replies: paintReplies(d); break;
    case Screen::Draw: paintDraw(d); break;
    case Screen::SendTo: paintSendTo(d); break;
    case Screen::Sent: paintSent(d); break;
    case Screen::Calibrate: paintCalibrate(d); break;
    default: break;
  }
}
TFT_eSPI& display() { return *tft; }
#ifdef MINI_TV_UI_TEST
// The slowest drawing possible: the widest pen in long jumps across the page.
void fillPaper(int points) {
  if (screen != Screen::Draw || !holding) return;
  pen.clear();
  pen.begin(1, 22, {10, 10});
  while (--points > 0 && pen.extend({int16_t(10 + esp_random() % 300), int16_t(10 + esp_random() % 170)})) {}
  const uint32_t started = millis();
  paintHere();
  Serial.printf("[Test] %u bytes repainted in %lu ms\n", pen.length(), millis() - started);
}
#endif
void begin(TFT_eSPI& display) {
  tft = &display;
  settings::begin();
  touch::begin();
  ledcSetup(kLightChannel, 5000, 8);
  ledcAttachPin(TFT_BL, kLightChannel);  // After init(), which sets the pin itself.
  setLight(settings::brightness());
  soundOn = settings::sound();
  chimed = settings::chimed();
}
void update() {
  onPress(touch::poll());
  updateNews();
  updateLoans();
  updateReplay();
  updateClock();
  updateChime();
  updateIdle();
  sound::update();
}
}  // namespace ui
