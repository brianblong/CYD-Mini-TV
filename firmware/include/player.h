#pragma once
#include <Arduino.h>
#include "ui_logic.h"
// The network worker. It owns every connection and all flash storage of pictures. The screen
// (ui.cpp) asks for things here and never waits: answers come back through take() and hear().
namespace player {
void begin();
bool healthy();  // A picture was shown and the portal answered.

// What the screen is doing, so the worker knows what to fetch by itself.
enum class Mode : uint8_t { Photos, Clock, Menu, Messages };
void setMode(Mode mode);

// The picture memory is lent out with one of these and must always be given back.
enum class Kind : uint8_t { Photo, Card, Lines, Paper };
struct Loan {
  Kind kind;
  uint8_t ticket;  // Matches the request it answers. 0 for a photo.
  uint32_t id;
  size_t length;  // For Lines and Paper.
  uint8_t sender;  // For a card: one of the kTo values.
  bool replay;
  char from[16];
};
bool take(Loan& loan);  // Never waits.
void giveBack(bool shown);
void keepDrawing(size_t length);  // Gives Paper back and saves it for later.
void sendDrawing(size_t length, uint8_t to);  // Gives Paper back and sends it.

constexpr uint8_t kToWebsite = 1, kToOtherTv = 2;
// Requests return a ticket. A new request replaces one that hasn't started.
uint8_t askInbox(uint32_t before);
uint8_t askCard(uint32_t id);
uint8_t askLines(uint32_t id);
uint8_t askPaper();
void previousPhoto();
void needPicture();  // The glass shows no photo, so an old one will do.
void opened(uint32_t id);  // The person saw this message.
bool sendReply(uint32_t reply, uint8_t to);  // False while another message is waiting.
bool sendBusy();

enum class News : uint8_t { Inbox, Failed, Sent, Waiting, Refused, NotSaved };
struct Item { News news; uint8_t ticket; };
bool hear(Item& item);

void inbox(ui_logic::Inbox& out);
void clock(ui_logic::Clock& out);
uint16_t unread(uint32_t& newest);
bool quiet();  // No secure connection is open.
bool closeMenus();  // An update has waited a day for the menus to close.
}
