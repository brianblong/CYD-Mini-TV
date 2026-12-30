#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <time.h>
#include <atomic>
#include "player.h"
#include "frame.h"
#include "saved.h"
#include "secure_http.h"
#include "settings.h"
#include "ota.h"
#include "memory_report.h"
#ifdef MINI_TV_UI_TEST
#include "ui_test.h"
#endif

namespace player {
namespace {
using namespace ui_logic;
constexpr uint32_t kStack = 10240;  // Check "Least unused stack" in the log before lowering it.
constexpr uint32_t kIdleLinkMs = 50000;  // The proxy closes unused connections after about a minute.
constexpr size_t kLinkPiece = 17000;  // The TLS library's buffers are 16 KB and a little more.
enum class Ask : uint8_t { Inbox, Card, Lines, Paper, Previous };
struct Request { Ask ask; uint8_t ticket; uint32_t id; };
enum class Use : uint8_t { Nothing, Keep, Send };
struct Return { bool shown; Use use; uint8_t to; uint16_t length; };
QueueHandle_t readyQueue = nullptr, freeQueue = nullptr, requests = nullptr, newsQueue = nullptr;

// Shared with the screen.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Inbox sharedInbox = {};
Clock sharedClock = {};
std::atomic<Mode> mode{Mode::Photos};
std::atomic<uint32_t> unreadId{0};
std::atomic<uint16_t> unreadCount{0};
std::atomic<bool> displayed{false}, serverVerified{false}, connected{false}, sending{false}, blank{false};
std::atomic<uint32_t> replyId{0};
std::atomic<uint8_t> replyTo{0};
uint8_t lastTicket = 0;  // Only the screen uses this.

std::atomic<bool> closing{false};

// Only the worker uses the rest.
struct Link { WiFiClientSecure tls; HTTPClient http; };
Link* kept = nullptr;
uint32_t lastUsed = 0;
bool ownsFrame = true, goingBack = false, cardUnsaved = false;
Loan lent = {};
String offeredId;
saved::Card shownCard = {};
constexpr size_t kHistory = 8;
char history[kHistory][33] = {};  // Photos shown, the current one last.
size_t historyCount = 0;

bool interrupted() { return uxQueueMessagesWaiting(requests) > 0; }
void tell(News news, uint8_t ticket = 0) {
  const Item item{news, ticket};
  xQueueSend(newsQueue, &item, 0);
}

// --- Connections ---
void hangUp() {
  delete kept;
  kept = nullptr;
  connected = false;
}
bool keepLink() { return mode == Mode::Messages; }

// A secure connection needs two large pieces of memory at once. The last one's leftovers can be in
// the way for a moment, so give them time to clear instead of failing.
bool roomForLink() {
  void* in = heap_caps_malloc(kLinkPiece, MALLOC_CAP_8BIT);
  void* out = in ? heap_caps_malloc(kLinkPiece, MALLOC_CAP_8BIT) : nullptr;
  heap_caps_free(out);
  heap_caps_free(in);
  return out != nullptr;
}
void waitForMemory() {
#ifdef MINI_TV_UI_TEST
  ui_test::squeezeMemory();
#endif
  const uint32_t started = millis();
  bool room;
  while (!(room = roomForLink()) && millis() - started < 3000) vTaskDelay(pdMS_TO_TICKS(50));
  if (!room || millis() - started >= 50)
    Serial.printf("[HTTPS] Waited %lu ms for memory: %s.\n", millis() - started, room ? "enough" : "still too little");
}

// Sends one request and returns the HTTP code. While messages are open the connection stays
// up, because a new one takes about nine seconds.
int call(const char* name, const char* method, const String& path, size_t bodyLength = 0) {
  const bool reused = kept && kept->tls.connected() && millis() - lastUsed < kIdleLinkMs;
  if (kept && !reused) hangUp();
  for (bool again = reused;; again = false) {
    if (!kept) {
      waitForMemory();
      kept = new Link;
    }
    connected = true;
    HTTPClient& http = kept->http;
    if (!prepareHttp(http, kept->tls, path)) return -1;
    if (keepLink()) {
      http.useHTTP10(false);
      http.setReuse(true);
    }
    // Set again each time, because old values would otherwise survive into the next answer.
    static const char* const wanted[] = {"X-Photo-ID", "X-Frame-SHA256", "X-Unread-Count", "X-Unread-ID",
                                         "X-Message-Sender", "X-Message-From", "X-Message-Replay"};
    http.collectHeaders(const_cast<const char**>(wanted), sizeof(wanted) / sizeof(wanted[0]));
    const uint32_t started = millis();
    int code;
    if (bodyLength) {
      saved::OutgoingBody body(bodyLength);
      http.addHeader("Content-Type", "application/octet-stream");
      code = http.sendRequest(method, &body, bodyLength);
    } else code = http.sendRequest(method, static_cast<uint8_t*>(nullptr), 0);
    reportHttpAttempt(name, code, started, kept->tls);
    lastUsed = millis();
    if (code >= 0 || !again) return code;
    hangUp();  // The portal closed the kept connection. Every request here is safe to repeat.
  }
}
void finish() {
  if (!kept) return;
  kept->http.end();
  if (!keepLink()) hangUp();
}

// Reads the whole answer in pieces. False if it stops early, takes too long or stop() says so.
template <class Sink, class Stop> bool readBody(size_t size, Sink sink, Stop stop) {
  uint8_t scratch[1024];
  size_t received = 0;
  const uint32_t started = millis();
  uint32_t active = started;
  auto* stream = kept->http.getStreamPtr();
  while (received < size) {
    if (!stream || stop() || millis() - started > 60000) return false;
    const int available = stream->available();
    if (available > 0) {
      const int count = stream->read(scratch, min(sizeof(scratch), min(static_cast<size_t>(available), size - received)));
      if (count <= 0) return false;
      sink(received, scratch, static_cast<size_t>(count));
      received += count;
      active = millis();
    } else {
      if (!stream->connected() || millis() - active > 5000) return false;
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
  return true;
}
// An answer that wasn't read to its end would be mistaken for the next one's start.
void finish(bool complete) {
  if (complete) finish();
  else hangUp();
}
// Reads and ignores a short answer, so a kept connection can be used again.
void skipBody(int code) {
  const int size = code == 204 ? 0 : code > 0 ? kept->http.getSize() : -1;
  finish(size >= 0 && size < 1024 && readBody(size, [](size_t, const uint8_t*, size_t) {}, [] { return false; }));
}
void toFrame(size_t offset, const uint8_t* data, size_t count) { frame::store(offset, data, count); }

int getText(const char* name, const String& path, char* out, size_t capacity) {
  int code = call(name, "GET", path);
  const int size = code == 200 ? kept->http.getSize() : 0;
  bool good = code == 200 && size >= 0 && static_cast<size_t>(size) < capacity;
  if (good) {
    good = readBody(size, [out](size_t offset, const uint8_t* data, size_t count) { memcpy(out + offset, data, count); },
                    [] { return false; });
    out[good ? size : 0] = 0;
    finish(good);
    return good ? 200 : -1;
  }
  skipBody(code);
  return code == 200 ? -1 : code;
}

// Reads a picture and checks its hash.
template <class Stop> bool readPicture(int code, Stop stop) {
  uint8_t expected[32], actual[32];
  if (code != 200 || kept->http.getSize() != static_cast<int>(frame::kBytes) ||
      !hexBytes(kept->http.header("X-Frame-SHA256"), expected, 32) || !readBody(frame::kBytes, toFrame, stop)) return false;
  frame::hash(actual);
  return memcmp(actual, expected, 32) == 0;
}

// --- Photos ---
void lend(const Loan& loan) {
  lent = loan;
  ownsFrame = false;
  xQueueSend(readyQueue, &loan, portMAX_DELAY);
}
const char* cursor() {
  if (!goingBack) return historyCount ? history[historyCount - 1] : "";
  return historyCount >= 3 ? history[historyCount - 3] : "";
}
void noteUnread() {
  uint32_t count, newest;
  if (!number(kept->http.header("X-Unread-Count").c_str(), count) ||
      !number(kept->http.header("X-Unread-ID").c_str(), newest)) return;
  unreadCount = min<uint32_t>(count, 9999);
  unreadId = newest;
}
enum class Photo : uint8_t { New, Same, Failed };
Photo fetchPhoto() {
  memory_report::Step step("photo connect");
  const int code = call("frame", "GET", String("/device/next?after=") + cursor());
  if (code == 200 || code == 204) noteUnread();
  if (code == 204) serverVerified = true;
  memory_report::step("photo download");
  uint8_t id[16];
  const String next = code == 200 ? kept->http.header("X-Photo-ID") : String();
  const bool good = hexBytes(next, id, sizeof(id)) && readPicture(code, interrupted);
  finish(good || code == 204);
  if (good) {
    offeredId = next;
    serverVerified = true;
  } else if (code != 204 && !interrupted())
    Serial.printf("[Player] Frame unavailable or incomplete (HTTP %d); keeping current picture.\n", code);
  return good ? Photo::New : code == 204 ? Photo::Same : Photo::Failed;
}
// After a menu or a swipe the glass has no photo on it. Any saved one beats static.
void lendSaved() {
  String id;
  if (!ownsFrame || interrupted() || !saved::loadPhoto(id)) return;
  Loan loan = {};
  loan.id = 1;  // Not part of the order.
  Serial.println("[Player] Offline photo lent.");
  lend(loan);
}
void photoShown() {
  if (!lent.id) {  // 0 is the offline photo from startup. It isn't part of the order.
    if (goingBack && historyCount >= 2) historyCount -= 2;
    goingBack = false;
    if (historyCount == kHistory) memmove(history, history + 1, sizeof(history[0]) * --historyCount);
    strlcpy(history[historyCount++], offeredId.c_str(), sizeof(history[0]));
  }
}

// --- Messages ---
bool fetchCard(uint32_t id, saved::Card& card, bool stoppable) {
  memory_report::Step step("message");
  const int code = call("message", "GET", String("/device/messages/") + id + "/frame");
  card = {};
  card.id = id;
  if (code == 200) {
    const String sender = kept->http.header("X-Message-Sender");
    card.sender = sender == "website" ? kToWebsite : kToOtherTv;
    card.replay = kept->http.header("X-Message-Replay") == "1";
    copyText(card.from, kept->http.header("X-Message-From").c_str());
  }
  const bool good = readPicture(code, [stoppable] { return stoppable && interrupted(); });
  if (code == 200) finish(good);
  else skipBody(code);
  return good;
}
bool fetchInbox(uint32_t before) {
  memory_report::Step step("inbox");
  char text[512];
  if (getText("inbox", before ? String("/device/messages?before=") + before : String("/device/messages"), text, sizeof(text)) != 200)
    return false;
  Inbox found;
  if (!parseInbox(text, found)) return false;
  portENTER_CRITICAL(&lock);
  sharedInbox = found;
  portEXIT_CRITICAL(&lock);
  unreadCount = found.unread;
  if (!before) {
    uint32_t newest = 0;
    for (int i = found.count - 1; i >= 0; --i) if (found.rows[i].unread) newest = found.rows[i].id;
    if (newest || !found.unread) unreadId = newest;
  }
  return true;
}
void fetchReplies() {
  memory_report::Step step("replies");
  char text[160];
  Replies list = {};
  if (getText("replies", "/device/replies", text, sizeof(text)) == 200 && parseReplies(text, list)) settings::saveReplies(list);
}
// Returns when to try again, in milliseconds.
uint32_t fetchClock() {
  memory_report::Step step("clock");
  char text[384];
  const int code = getText("clock", "/device/clock", text, sizeof(text));
  if (code != 200) return code == 404 ? 3600000 : 300000;
  Clock found;
  parseClock(text, found);
  if (found.hasOffset) settings::saveOffset(found.offset);
  else found.offset = settings::offset();
  portENTER_CRITICAL(&lock);
  sharedClock = found;
  portEXIT_CRITICAL(&lock);
  return 1800000;
}
// True unless it should be tried again later.
bool sendRead(uint32_t id) {
  memory_report::Step step("read receipt");
  const int code = call("read", "POST", String("/device/messages/") + id + "/read");
  skipBody(code);
  if (code != 204 && code != 404) return false;
  settings::doneRead(id);
  return true;
}
bool sendOutgoing(const saved::Outgoing& message) {
  memory_report::Step step("send");
  String path = "/device/messages?to=";
  if (message.to & kToWebsite) path += "website";
  if (message.to == (kToWebsite | kToOtherTv)) path += ",";
  if (message.to & kToOtherTv) path += strcmp(TV_SERVER_USER, "tv-local") ? "tv-local" : "tv-remote";
  path += String("&send_id=") + message.sendId;
  if (message.reply) path += String("&reply=") + message.reply;
  const int code = call("send", "POST", path, message.reply ? 0 : message.length);
  skipBody(code);
  const Answer answer = sendAnswer(code);
  if (answer == Answer::Retry) { tell(News::Waiting); return false; }
  saved::clearOutgoing();
  sending = false;
  tell(answer == Answer::Sent ? News::Sent : News::Refused);
  return true;
}

// --- The picture memory coming back ---
void returned(const Return& back) {
  ownsFrame = true;
  if (lent.kind == Kind::Photo && back.shown) photoShown();
  if (lent.kind == Kind::Card && cardUnsaved) saved::saveCard(shownCard);  // For replay, and offline.
  cardUnsaved = false;
  if (back.use == Use::Keep) {
    if (!saved::saveDraft(back.length)) Serial.println("[Draw] Could not save the drawing.");
  } else if (back.use == Use::Send) {
    if (saved::saveOutgoing(back.to, 0, back.length)) saved::saveDraft(0);
    else {
      saved::saveDraft(back.length);
      sending = false;
      tell(News::NotSaved);
    }
  }
}

void answer(const Request& request, bool online) {
  Loan loan = {};
  loan.ticket = request.ticket;
  loan.id = request.id;
  switch (request.ask) {
    case Ask::Inbox: {
      const bool good = online && fetchInbox(request.id);
      tell(good ? News::Inbox : News::Failed, request.ticket);
      if (good && !request.id && !interrupted()) fetchReplies();
      return;
    }
    case Ask::Card: {
      saved::Card card = {};
      bool good = saved::cardId() == request.id && saved::loadCard(card);
      if (!good && online) good = cardUnsaved = fetchCard(request.id, card, true);
      if (!good) { tell(News::Failed, request.ticket); return; }
      shownCard = card;
      loan.kind = Kind::Card;
      loan.sender = card.sender;
      loan.replay = card.replay;
      memcpy(loan.from, card.from, sizeof(loan.from));
      break;
    }
    case Ask::Lines: {
      memory_report::Step step("replay");
      const int code = online ? call("strokes", "GET", String("/device/messages/") + request.id + "/strokes") : -1;
      const int size = code == 200 ? kept->http.getSize() : 0;
      const bool good = size > 0 && size <= 32768 && readBody(size, toFrame, interrupted);
      if (online) finish(good);
      if (!good) { tell(News::Failed, request.ticket); return; }
      loan.kind = Kind::Lines;
      loan.length = size;
      break;
    }
    case Ask::Paper:
      loan.kind = Kind::Paper;
      loan.length = saved::loadDraft();
      break;
    case Ask::Previous:
      goingBack = historyCount >= 3;
      return;
  }
  lend(loan);
}

void heartbeat() {
  memory_report::Step step("check-in");
  const int code = call("heartbeat", "POST", "/device/heartbeat");
  skipBody(code);
  Serial.printf("[Server] Check-in HTTP %d.\n", code);
}

// Work the screen left behind: the picture memory, and quick replies to save.
saved::Outgoing outgoing;
bool outgoingWaiting = false;
uint32_t lastSend = 0;
void collect() {
  Return back;
  if (!ownsFrame && xQueueReceive(freeQueue, &back, 0) == pdTRUE) {
    returned(back);
    if (back.use == Use::Send) {
      outgoingWaiting = saved::waiting(outgoing);
      lastSend = millis() - 60000;
    }
  }
  if (replyId) {
    const uint32_t reply = replyId;
    outgoingWaiting = saved::saveOutgoing(replyTo, reply, 0) && saved::waiting(outgoing);
    lastSend = millis() - 60000;
    if (!outgoingWaiting) { sending = false; tell(News::NotSaved); }
    replyId = 0;
  }
}

// Menus put updates off, but not forever: a faulty touch chip could keep opening them.
#ifdef MINI_TV_UI_TEST
constexpr uint32_t kOverdueMs = 720000;  // 3 minutes after startup.
#else
constexpr uint32_t kOverdueMs = 24 * 3600000UL;
#endif
uint32_t lastOta = 0;
bool overdue() { return millis() - lastOta >= kOverdueMs; }
// An update is downloaded and wants to restart. Nothing may be left unsaved.
bool readyToRestart() {
  collect();
  if (overdue()) closing = true;  // The screen puts an open drawing away and goes back to photos.
  if (mode != Mode::Photos && mode != Mode::Clock) return false;
  Loan unclaimed;  // Lent after the person moved on. It is already in flash.
  if (!ownsFrame && take(unclaimed)) ownsFrame = true;
  return !replyId && (ownsFrame || lent.kind != Kind::Paper);
}

void worker(void*) {
  bool networkReported = false;
  uint32_t lastBeat = millis() - 30000, lastPhoto = millis() - 5000;
  uint32_t lastClock = 0, clockWait = 0, lastRead = millis() - 60000;
  lastOta = millis() - 540000;
  lastSend = millis() - 60000;
  uint32_t lastCard = millis() - 60000, lastLook = 0;
  saved::begin();
  String cachedId;
  if (saved::loadPhoto(cachedId)) {
    Loan loan = {};
    loan.id = 1;  // Not part of the order; ask for the first picture on startup.
    lend(loan);
  }
  outgoingWaiting = saved::waiting(outgoing);
  sending = outgoingWaiting;
  memory_report::step("idle");
  for (;; vTaskDelay(pdMS_TO_TICKS(mode == Mode::Photos ? 100 : 20))) {
    collect();
    const bool online = WiFi.status() == WL_CONNECTED && time(nullptr) >= 1735689600;
    Request request;
    // An overdue update check goes first, or endless requests could keep it from ever running.
    if (!(online && overdue()) && xQueuePeek(requests, &request, 0) == pdTRUE && (ownsFrame || request.ask == Ask::Inbox)) {
      if (xQueueReceive(requests, &request, 0) != pdTRUE) continue;
      // The screen may have replaced the request since the check above.
      if (ownsFrame || request.ask == Ask::Inbox) answer(request, online);
      else xQueueSend(requests, &request, 0);
      continue;
    }
    if (kept && (!keepLink() || !online || millis() - lastUsed > kIdleLinkMs)) hangUp();
    if (!online) {
      if (outgoingWaiting && millis() - lastSend >= 30000) { lastSend = millis(); tell(News::Waiting); }
      if (blank && mode == Mode::Photos) lendSaved();
      continue;
    }
    if (!networkReported) {
      IPAddress resolved;
      if (WiFi.hostByName(TV_SERVER_HOST, resolved)) {
        Serial.print("[HTTPS] Server resolves to ");
        Serial.println(resolved);
      } else Serial.println("[HTTPS] Server DNS lookup failed.");
      Serial.printf("[HTTPS] Clock epoch=%lld; free byte RAM=%u; largest=%u.\n",
                    static_cast<long long>(time(nullptr)), heap_caps_get_free_size(MALLOC_CAP_8BIT),
                    heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
      networkReported = true;
    }
    if (millis() - lastBeat >= 30000) { heartbeat(); lastBeat = millis(); continue; }
    if (outgoingWaiting && millis() - lastSend >= 30000) {
      outgoingWaiting = !sendOutgoing(outgoing);
      lastSend = millis();
      continue;
    }
    uint32_t read;
    if (settings::nextRead(read) && millis() - lastRead >= 10000) {
      if (!sendRead(read)) lastRead = millis();
      continue;
    }
    if ((mode == Mode::Menu || mode == Mode::Messages) && !overdue()) continue;
    // Before the clock and photos, which could otherwise always be due and never let it run.
    if (millis() - lastOta >= 600000) {
      hangUp();
      ota::check(readyToRestart);
      closing = false;
      lastOta = millis();
      continue;
    }
    if (millis() - lastClock >= clockWait) { clockWait = fetchClock(); lastClock = millis(); continue; }
    if (mode == Mode::Clock) {  // Photos bring the unread count. Without them, look once a minute.
      if (millis() - lastLook >= 60000) { lastLook = millis(); fetchInbox(0); }
      continue;
    }
    if (ownsFrame && unreadId && unreadId != saved::cardId() && millis() - lastCard >= 60000) {
      lastCard = millis();  // Fetch the newest unread message early, so it opens at once.
      saved::Card card;
      if (fetchCard(unreadId, card, true)) saved::saveCard(card);
      continue;
    }
    if (ownsFrame && millis() - lastPhoto >= 5000) {
      Photo result = fetchPhoto();
      if (result == Photo::Same && blank) {  // The only photo. Ask for it again as if it were new.
        historyCount = 0;
        goingBack = false;
        result = fetchPhoto();
      }
      lastPhoto = millis();
      if (result == Photo::New) {
        {
          memory_report::Step step("offline save");
          saved::savePhoto(offeredId);
        }
        if (!interrupted()) lend(Loan{});
      } else {
        if (blank) lendSaved();
        vTaskDelay(pdMS_TO_TICKS(1000));  // Includes empty/single-picture catalogues.
      }
    }
  }
}

uint8_t ask(Ask what, uint32_t id) {
  if (!requests) return 0;
  if (!++lastTicket) ++lastTicket;
  // A photo waiting to be shown holds the memory that the answer may need.
  Loan loan;
  if (what != Ask::Inbox && xQueuePeek(readyQueue, &loan, 0) == pdTRUE && take(loan)) giveBack(false);
  const Request request{what, lastTicket, id};
  xQueueReset(requests);
  xQueueSend(requests, &request, 0);
  return lastTicket;
}
void giveBack(const Return& back) { xQueueSend(freeQueue, &back, portMAX_DELAY); }
}  // namespace

void begin() {
  if (!frame::begin()) return;
  Serial.printf("[Player] Free byte RAM=%u; largest block=%u (before Wi-Fi).\n",
                heap_caps_get_free_size(MALLOC_CAP_8BIT), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  sharedClock.offset = settings::offset();
  readyQueue = xQueueCreate(1, sizeof(Loan));
  freeQueue = xQueueCreate(1, sizeof(Return));
  requests = xQueueCreate(1, sizeof(Request));
  newsQueue = xQueueCreate(6, sizeof(Item));
  if (!readyQueue || !freeQueue || !requests || !newsQueue ||
      xTaskCreatePinnedToCore(worker, "tv-network", kStack, nullptr, 1, nullptr, 0) != pdPASS)
    Serial.println("[Player] Could not start network worker.");
}

bool healthy() { return displayed && serverVerified; }
void setMode(Mode wanted) { mode = wanted; }
bool take(Loan& loan) { return readyQueue && xQueueReceive(readyQueue, &loan, 0) == pdTRUE; }
void giveBack(bool shown) {
  if (shown) displayed = true;
  if (shown) blank = false;
  giveBack(Return{shown, Use::Nothing, 0, 0});
}
void keepDrawing(size_t length) { giveBack(Return{false, Use::Keep, 0, uint16_t(length)}); }
void sendDrawing(size_t length, uint8_t to) {
  sending = true;
  giveBack(Return{false, Use::Send, to, uint16_t(length)});
}
uint8_t askInbox(uint32_t before) { return ask(Ask::Inbox, before); }
uint8_t askCard(uint32_t id) { return ask(Ask::Card, id); }
uint8_t askLines(uint32_t id) { return ask(Ask::Lines, id); }
uint8_t askPaper() { return ask(Ask::Paper, 0); }
void needPicture() { blank = true; }
void previousPhoto() { ask(Ask::Previous, 0); }
void opened(uint32_t id) {
  if (unreadId == id) { unreadId = 0; if (unreadCount) --unreadCount; }
  settings::addRead(id);
}
bool sendBusy() { return sending; }
bool sendReply(uint32_t reply, uint8_t to) {
  if (sending || replyId) return false;
  sending = true;
  replyTo = to;
  replyId = reply;
  return true;
}
bool hear(Item& item) { return newsQueue && xQueueReceive(newsQueue, &item, 0) == pdTRUE; }
void inbox(Inbox& out) {
  portENTER_CRITICAL(&lock);
  out = sharedInbox;
  portEXIT_CRITICAL(&lock);
}
void clock(Clock& out) {
  portENTER_CRITICAL(&lock);
  out = sharedClock;
  portEXIT_CRITICAL(&lock);
}
uint16_t unread(uint32_t& newest) { newest = unreadId; return unreadCount; }
bool quiet() { return !connected; }
bool closeMenus() { return closing; }
}  // namespace player
