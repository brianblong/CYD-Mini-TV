#pragma once
#include <TFT_eSPI.h>
// The one full picture held in memory. Only whoever holds the loan (see player.h) may use it.
// It is mostly memory that allows 32-bit access only, so always go through these functions.
namespace frame {
constexpr size_t kBytes = 320 * 240 * 2;
bool begin();
void store(size_t offset, const uint8_t* input, size_t count);
void load(size_t offset, uint8_t* output, size_t count);
void hash(uint8_t* digest);  // SHA-256 of the whole picture.
void draw(TFT_eSPI& display, int top, int bottom);  // Rows top to bottom - 1.
struct Memory {  // For ui_logic::PenLines.
  uint8_t read(size_t offset) const { uint8_t value; load(offset, &value, 1); return value; }
  void write(size_t offset, uint8_t value) { store(offset, &value, 1); }
};
}
