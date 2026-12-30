#include <Arduino.h>
#include <esp_heap_caps.h>
#include <mbedtls/sha256.h>
#include "frame.h"
#include "word_storage.h"
#ifdef MINI_TV_UI_TEST
#include "ui.h"
#endif

namespace frame {
namespace {
constexpr size_t kRows = 15, kBlock = 320 * kRows * 2, kBlocks = 240 / kRows;
static_assert(kBlock * kBlocks == kBytes, "The blocks must hold one picture");
uint32_t* blocks[kBlocks] = {};
// Only the display task uses this ordinary byte-accessible scanline.
alignas(4) uint16_t displayRow[320];

bool give_up(const char* message) {
  for (auto& allocation : blocks) { free(allocation); allocation = nullptr; }
  Serial.println(message);
  return false;
}
}  // namespace

bool begin() {
  // Dedicated IRAM is preferred before DRAM; preserve byte-accessible RAM for TLS.
  size_t iramBytes = 0;
  for (auto& block : blocks) {
    block = static_cast<uint32_t*>(heap_caps_malloc(kBlock, MALLOC_CAP_EXEC | MALLOC_CAP_32BIT));
    if (block) iramBytes += kBlock;
    else block = static_cast<uint32_t*>(malloc(kBlock));
    if (!block) return give_up("[Player] Insufficient RAM; startup screen remains visible.");
    // Partial network words use read/modify/write, so initialize with word stores.
    volatile uint32_t* words = block;
    for (size_t i = 0; i < kBlock / sizeof(uint32_t); ++i) words[i] = 0;
    if (!checkWordStorage(words, kBlock))
      return give_up("[Player] Frame memory self-test failed; startup screen retained.");
  }
  Serial.printf("[Player] Frame storage: %u bytes IRAM, %u bytes DRAM.\n",
                static_cast<unsigned>(iramBytes), static_cast<unsigned>(kBytes - iramBytes));
  Serial.println("[Player] Frame memory self-test passed.");
  return true;
}

void store(size_t offset, const uint8_t* input, size_t count) {
  while (count) {
    const size_t amount = min(count, kBlock - offset % kBlock);
    storeWordBytes(blocks[offset / kBlock], offset % kBlock, input, amount);
    offset += amount;
    input += amount;
    count -= amount;
  }
}

void load(size_t offset, uint8_t* output, size_t count) {
  while (count) {
    const size_t amount = min(count, kBlock - offset % kBlock);
    loadWordBytes(blocks[offset / kBlock], offset % kBlock, output, amount);
    offset += amount;
    output += amount;
    count -= amount;
  }
}

void hash(uint8_t* digest) {
  uint8_t scratch[1024];
  mbedtls_sha256_context context;
  mbedtls_sha256_init(&context);
  mbedtls_sha256_starts_ret(&context, 0);
  for (size_t offset = 0; offset < kBytes; offset += sizeof(scratch)) {
    const size_t amount = min(sizeof(scratch), kBytes - offset);
    load(offset, scratch, amount);
    mbedtls_sha256_update_ret(&context, scratch, amount);
  }
  mbedtls_sha256_finish_ret(&context, digest);
  mbedtls_sha256_free(&context);
}

void draw(TFT_eSPI& display, int top, int bottom) {
#ifdef MINI_TV_UI_TEST
  if (&display != &ui::display()) {  // A screenshot strip: pushImage() would go to the panel instead.
    for (int row = top; row < bottom; ++row) {
      load(row * sizeof(displayRow), reinterpret_cast<uint8_t*>(displayRow), sizeof(displayRow));
      for (int x = 0; x < 320; ++x) display.drawPixel(x, row, __builtin_bswap16(displayRow[x]));
    }
    return;
  }
#endif
  // Wire-format RGB565 is already big-endian; do not swap again.
  display.setSwapBytes(false);
  for (int row = top; row < bottom; ++row) {
    load(row * sizeof(displayRow), reinterpret_cast<uint8_t*>(displayRow), sizeof(displayRow));
    display.pushImage(0, row, 320, 1, displayRow);
  }
}
}  // namespace frame
