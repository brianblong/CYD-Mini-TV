#include <esp_partition.h>
#include <esp_rom_crc.h>
#include "frame.h"
#include "saved.h"
#include "ui_logic.h"

namespace saved {
namespace {
constexpr size_t kSector = 4096, kSlot = 0x27000, kCardAt = kSlot * 2;
constexpr size_t kOutgoingAt = 0x75000, kDraftAt = 0x78000, kSmall = 0x3000;
constexpr size_t kNeeded = kDraftAt + kSmall * 2;
static_assert(kCardAt + kSlot == kOutgoingAt && kOutgoingAt + kSmall == kDraftAt, "Areas must not overlap");
constexpr uint32_t kPhotoMagic = 0x4D545631;  // "MTV1"
constexpr uint32_t kCardMagic = 0x4D545643, kOutgoingMagic = 0x4D54564F, kDraftMagic = 0x4D545644;
struct PhotoRecord { uint32_t magic; uint32_t sequence; uint8_t digest[32]; char id[33]; };
struct CardRecord { uint32_t magic; uint8_t digest[32]; Card card; };
struct LinesRecord { uint32_t magic, sequence, crc, headerCrc; Outgoing message; };

const esp_partition_t* area = nullptr;
bool roomForMessages = false;
int photoSlot = -1, draftSlot = -1;
uint32_t photoSequence = 0, draftSequence = 0, lastPhoto = 0;
String photoId;
uint32_t card = 0;
size_t draftLength = 0;

template <class T> bool readRecord(size_t at, T& record) {
  return area && esp_partition_read(area, at, &record, sizeof(record)) == ESP_OK;
}
// Erases a sector at a time, because the whole TV stops during each one.
bool erase(size_t at, size_t size) {
  for (size_t done = 0; done < size; done += kSector) {
    if (esp_partition_erase_range(area, at + done, kSector) != ESP_OK) return false;
    vTaskDelay(1);
  }
  return true;
}
// The first sector of an area holds its record. The data starts in the second.
bool writeData(size_t at, size_t length) {
  uint8_t scratch[1024];
  for (size_t offset = 0; offset < length; offset += sizeof(scratch)) {
    const size_t amount = min(sizeof(scratch), length - offset);
    frame::load(offset, scratch, amount);
    if (esp_partition_write(area, at + kSector + offset, scratch, amount) != ESP_OK) return false;
  }
  return true;
}
bool readData(size_t at, size_t length) {
  uint8_t scratch[1024];
  for (size_t offset = 0; offset < length; offset += sizeof(scratch)) {
    const size_t amount = min(sizeof(scratch), length - offset);
    if (esp_partition_read(area, at + kSector + offset, scratch, amount) != ESP_OK) return false;
    frame::store(offset, scratch, amount);
  }
  return true;
}
bool frameMatches(const uint8_t* expected) {
  uint8_t digest[32];
  frame::hash(digest);
  return memcmp(digest, expected, 32) == 0;
}

bool readPhoto(int slot, PhotoRecord& record) {
  if (!readRecord(slot * kSlot, record) || record.magic != kPhotoMagic || record.id[32] != '\0') return false;
  for (int i = 0; i < 32; ++i) if (!isxdigit(record.id[i])) return false;
  return readData(slot * kSlot, frame::kBytes) && frameMatches(record.digest);
}

uint32_t headerCrc(const LinesRecord& record) {
  LinesRecord copy;
  memcpy(&copy, &record, sizeof(copy));  // Keeps the padding bytes too.
  copy.headerCrc = 0;
  return esp_rom_crc32_le(0, reinterpret_cast<const uint8_t*>(&copy), sizeof(copy));
}
uint32_t linesCrc(size_t at, size_t length) {
  uint8_t scratch[256];
  uint32_t crc = 0;
  for (size_t offset = 0; offset < length; offset += sizeof(scratch)) {
    const size_t amount = min(sizeof(scratch), length - offset);
    if (esp_partition_read(area, at + kSector + offset, scratch, amount) != ESP_OK) return ~crc;
    crc = esp_rom_crc32_le(crc, scratch, amount);
  }
  return crc;
}
bool readLines(size_t at, uint32_t magic, LinesRecord& record) {
  return roomForMessages && readRecord(at, record) && record.magic == magic &&
         record.headerCrc == headerCrc(record) && record.message.length <= ui_logic::kMaxDrawing &&
         record.crc == linesCrc(at, record.message.length);
}
bool writeLines(size_t at, uint32_t magic, uint32_t sequence, const Outgoing& message) {
  LinesRecord record;
  memset(&record, 0, sizeof(record));
  record.magic = magic;
  record.sequence = sequence;
  record.message = message;
  if (!roomForMessages || !erase(at, kSmall) || !writeData(at, message.length)) return false;
  record.crc = linesCrc(at, message.length);
  record.headerCrc = headerCrc(record);
  // The record goes last, so a power cut leaves an empty area instead of a broken one.
  LinesRecord check;
  return esp_partition_write(area, at, &record, sizeof(record)) == ESP_OK && readLines(at, magic, check);
}
}  // namespace

void begin() {
  area = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "tvcache");
  if (area && area->size < kSlot * 2) area = nullptr;
  roomForMessages = area && area->size >= kNeeded;
  if (!roomForMessages) return;
  CardRecord record;
  if (readRecord(kCardAt, record) && record.magic == kCardMagic) card = record.card.id;
  for (int slot = 0; slot < 2; ++slot) {
    LinesRecord lines;
    if (!readLines(kDraftAt + slot * kSmall, kDraftMagic, lines)) continue;
    if (draftSlot >= 0 && lines.sequence <= draftSequence) continue;
    draftSlot = slot;
    draftSequence = lines.sequence;
    draftLength = lines.message.length;
  }
}

bool loadPhoto(String& id) {
  if (!area) return false;
  PhotoRecord a{}, b{};
  const bool validA = readPhoto(0, a), validB = readPhoto(1, b);
  if (!validA && !validB) return false;
  photoSlot = validB && (!validA || b.sequence > a.sequence) ? 1 : 0;
  PhotoRecord chosen{};
  if (!readPhoto(photoSlot, chosen)) return false;
  photoSequence = chosen.sequence;
  photoId = id = chosen.id;
  Serial.println("[Cache] Verified offline snapshot loaded.");
  return true;
}

void savePhoto(const String& id) {
  if (!area || photoId == id || (photoSlot >= 0 && millis() - lastPhoto < 6UL * 60 * 60 * 1000)) return;
  const int target = photoSlot == 0 ? 1 : 0;
  PhotoRecord record{};
  record.magic = kPhotoMagic;
  record.sequence = photoSequence + 1;
  frame::hash(record.digest);
  id.toCharArray(record.id, sizeof(record.id));
  if (!erase(target * kSlot, kSlot) || !writeData(target * kSlot, frame::kBytes)) return;
  // Commit metadata last. An interrupted write leaves the other slot intact.
  if (esp_partition_write(area, target * kSlot, &record, sizeof(record)) != ESP_OK) return;
  photoSlot = target;
  photoSequence = record.sequence;
  photoId = id;
  lastPhoto = millis();
  Serial.println("[Cache] Offline snapshot saved.");
}

uint32_t cardId() { return card; }
bool loadCard(Card& out) {
  CardRecord record;
  if (!card || !readRecord(kCardAt, record) || record.magic != kCardMagic || record.card.id != card ||
      !readData(kCardAt, frame::kBytes) || !frameMatches(record.digest)) {
    card = 0;
    return false;
  }
  out = record.card;
  out.from[sizeof(out.from) - 1] = 0;
  return true;
}
void saveCard(const Card& wanted) {
  if (!roomForMessages || wanted.id == card) return;
  card = 0;
  CardRecord record;
  memset(&record, 0, sizeof(record));
  record.magic = kCardMagic;
  record.card = wanted;
  frame::hash(record.digest);
  if (!erase(kCardAt, kSlot) || !writeData(kCardAt, frame::kBytes) ||
      esp_partition_write(area, kCardAt, &record, sizeof(record)) != ESP_OK) return;
  card = wanted.id;
}
void forgetCard() {
  if (card && roomForMessages) erase(kCardAt, kSector);
  card = 0;
}

size_t loadDraft() {
  if (draftSlot < 0 || !draftLength || !readData(kDraftAt + draftSlot * kSmall, draftLength)) return 0;
  return draftLength;
}
bool saveDraft(size_t length) {
  if (!length && !draftLength) return true;
  const int target = draftSlot == 0 ? 1 : 0;
  Outgoing message{};
  message.length = length;
  if (!writeLines(kDraftAt + target * kSmall, kDraftMagic, draftSequence + 1, message)) return false;
  draftSlot = target;
  ++draftSequence;
  draftLength = length;
  return true;
}

bool waiting(Outgoing& message) {
  LinesRecord record;
  if (!readLines(kOutgoingAt, kOutgoingMagic, record)) return false;
  message = record.message;
  message.sendId[32] = 0;
  return true;
}
bool saveOutgoing(uint8_t to, uint32_t reply, size_t length) {
  Outgoing message{};
  uint8_t random[16];
  esp_fill_random(random, sizeof(random));
  for (int i = 0; i < 16; ++i) snprintf(message.sendId + i * 2, 3, "%02x", random[i]);
  message.to = to;
  message.reply = reply;
  message.length = length;
  return writeLines(kOutgoingAt, kOutgoingMagic, 1, message);
}
void clearOutgoing() { if (roomForMessages) erase(kOutgoingAt, kSector); }

int OutgoingBody::read() {
  char value;
  return readBytes(&value, 1) == 1 ? uint8_t(value) : -1;
}
size_t OutgoingBody::readBytes(char* buffer, size_t length) {
  const size_t amount = min(length, length_ - at_);
  if (!amount || esp_partition_read(area, kOutgoingAt + kSector + at_, buffer, amount) != ESP_OK) return 0;
  at_ += amount;
  return amount;
}
}  // namespace saved
