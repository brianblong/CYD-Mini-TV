#pragma once
#include <Arduino.h>
// Everything kept in the "tvcache" flash area. The partition map can't change, because a
// wireless update can't replace it. Only the network worker may call these.
//   0x00000, 0x27000  offline photos, as in firmware 1.0.2
//   0x4E000           one message card: the newest unread, or the last one opened
//   0x75000           one message waiting to be sent
//   0x78000, 0x7B000  the unfinished drawing, written in turns so a power cut keeps one
namespace saved {
void begin();
bool loadPhoto(String& id);
void savePhoto(const String& id);  // At most every six hours, to spare the flash.

struct Card { uint32_t id; char from[16]; uint8_t sender; bool replay; };
uint32_t cardId();  // 0 when there is none.
bool loadCard(Card& card);  // Into the picture memory.
void saveCard(const Card& card);  // From the picture memory.
void forgetCard();

size_t loadDraft();  // Into the start of the picture memory. Returns its length.
bool saveDraft(size_t length);

struct Outgoing { char sendId[33]; uint8_t to; uint32_t reply; uint16_t length; };
bool waiting(Outgoing& message);
bool saveOutgoing(uint8_t to, uint32_t reply, size_t length);  // Pen lines, unless it's a reply.
void clearOutgoing();
class OutgoingBody : public Stream {  // The pen lines, read straight from flash.
 public:
  explicit OutgoingBody(size_t length) : length_(length) {}
  int available() override { return length_ - at_; }
  int read() override;
  int peek() override { return -1; }
  size_t readBytes(char* buffer, size_t length) override;
  size_t write(uint8_t) override { return 0; }
 private:
  size_t length_, at_ = 0;
};
}
