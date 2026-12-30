#pragma once
#include <TFT_eSPI.h>
#include "ui_logic.h"
// Shapes and text styles shared by the screens. Colors and shapes follow
// docs/messaging/mockups/tv.html and homelab/portal/cards.py.
namespace art {
constexpr uint16_t rgb(uint32_t c) { return (c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x001F); }
constexpr uint16_t kNight = rgb(0x171e19), kCream = rgb(0xf1e6c3), kTan = rgb(0xd8c48c), kInk = rgb(0x382c21),
                   kRust = rgb(0xac451c), kPale = rgb(0xfff5da), kPaper = rgb(0xfff7df), kRule = rgb(0xcfbf98),
                   kMuted = rgb(0x66583c), kGreen = rgb(0xa6f08d), kGold = rgb(0xd49a2a), kStar = rgb(0xd2bc79);
extern const uint16_t inks[ui_logic::kColors];  // Pen colors. The eraser is the paper color.
enum class Face : uint8_t { Small, Text, Bold, Title, Huge };
void text(TFT_eSPI& d, const char* words, int x, int y, Face face, uint16_t color, uint8_t datum = MC_DATUM);
// Shortens the words with dots until they fit.
void fitted(TFT_eSPI& d, const char* words, int x, int y, int width, Face face, uint16_t color, uint8_t datum);
void button(TFT_eSPI& d, const ui_logic::Box& box, const char* label, bool strong = false, bool dark = false);
void line(TFT_eSPI& d, ui_logic::Point a, ui_logic::Point b, int width, uint16_t color);
void stamp(TFT_eSPI& d, int number, int x, int y, int size);
enum class Icon : uint8_t { Pictures, Messages, Draw, Clock };
void icon(TFT_eSPI& d, Icon which, int x, int y);
void badge(TFT_eSPI& d, int x, int y, int count);
void envelope(TFT_eSPI& d, int count);
void snow(TFT_eSPI& d, const char* channel);
}
