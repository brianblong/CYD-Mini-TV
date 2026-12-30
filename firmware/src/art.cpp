#include <Arduino.h>
#include "art.h"

namespace art {
using ui_logic::Box;
using ui_logic::Point;
const uint16_t inks[ui_logic::kColors] = {kInk, kRust, kGold, rgb(0x61613a), rgb(0x2f6f8f), rgb(0xc9607c), rgb(0xffffff), kPaper};

namespace {
void use(TFT_eSPI& d, Face face) {
  d.setTextSize(face == Face::Huge ? 2 : 1);
  switch (face) {
    case Face::Small: d.setTextFont(2); break;
    case Face::Text: d.setFreeFont(&FreeSerif9pt7b); break;
    case Face::Bold: d.setFreeFont(&FreeSerifBold9pt7b); break;
    case Face::Title: d.setFreeFont(&FreeSerifBold12pt7b); break;
    case Face::Huge: d.setFreeFont(&FreeSerif24pt7b); break;
  }
}
}  // namespace

void text(TFT_eSPI& d, const char* words, int x, int y, Face face, uint16_t color, uint8_t datum) {
  use(d, face);
  d.setTextDatum(datum);
  d.setTextColor(color);
  d.drawString(words, x, y);
  d.setTextSize(1);
}
void fitted(TFT_eSPI& d, const char* words, int x, int y, int width, Face face, uint16_t color, uint8_t datum) {
  char line[48];
  strlcpy(line, words, sizeof(line));
  use(d, face);
  for (size_t length = strlen(line); length > 3 && d.textWidth(line) > width; --length) strcpy(line + length - 3, "..");
  text(d, line, x, y, face, color, datum);
}
void button(TFT_eSPI& d, const Box& box, const char* label, bool strong, bool dark) {
  d.fillRect(box.x, box.y, box.w, box.h, strong ? kRust : dark ? kInk : kTan);
  if (box.x) d.drawFastVLine(box.x, box.y, box.h, kRule);
  text(d, label, box.x + box.w / 2, box.y + box.h / 2 - 1, Face::Text, strong ? kPale : dark ? kCream : kInk);
}
void line(TFT_eSPI& d, Point a, Point b, int width, uint16_t color) {
  const int dx = b.x - a.x, dy = b.y - a.y, radius = width / 2;
  if (width <= 1) { d.drawLine(a.x, a.y, b.x, b.y, color); return; }
  if (width <= 3) {
    const int steps = max(1, max(abs(dx), abs(dy)));
    for (int i = 0; i <= steps; ++i) d.fillRect(a.x + dx * i / steps - radius, a.y + dy * i / steps - radius, width, width, color);
    return;
  }
  // Round ends joined by a band. Much faster than a row of circles.
  d.fillCircle(a.x, a.y, radius, color);
  if (!dx && !dy) return;
  d.fillCircle(b.x, b.y, radius, color);
  const float length = sqrtf(dx * dx + dy * dy), sideX = -dy * radius / length, sideY = dx * radius / length;
  const int ax1 = lroundf(a.x + sideX), ay1 = lroundf(a.y + sideY), ax2 = lroundf(a.x - sideX), ay2 = lroundf(a.y - sideY);
  const int bx1 = lroundf(b.x + sideX), by1 = lroundf(b.y + sideY), bx2 = lroundf(b.x - sideX), by2 = lroundf(b.y - sideY);
  d.fillTriangle(ax1, ay1, ax2, ay2, bx1, by1, color);
  d.fillTriangle(ax2, ay2, bx1, by1, bx2, by2, color);
}

// Stamps use a 34-unit grid, drawn size pixels wide around x, y.
void stamp(TFT_eSPI& d, int number, int x, int y, int size) {
  auto px = [&](float u) { return int(x + (u - 17) * size / 34 + 0.5f); };
  auto py = [&](float u) { return int(y + (u - 17) * size / 34 + 0.5f); };
  auto dot = [&](float cx, float cy, float r, uint16_t color) { d.fillCircle(px(cx), py(cy), max(1, int(r * size / 34 + 0.5f)), color); };
  auto stroke = [&](float ax, float ay, float bx, float by, int width, uint16_t color) {
    line(d, {int16_t(px(ax)), int16_t(py(ay))}, {int16_t(px(bx)), int16_t(py(by))}, width, color);
  };
  switch (number) {
    case 0:  // Heart
      dot(11, 13, 7, kRust);
      dot(23, 13, 7, kRust);
      d.fillTriangle(px(5), py(17), px(29), py(17), px(17), py(30), kRust);
      d.fillRect(px(11), py(12), px(23) - px(11), py(18) - py(12), kRust);
      break;
    case 1: {  // Star
      static const int8_t at[][2] = {{17, 3}, {21, 13}, {32, 14}, {24, 21}, {26, 32}, {17, 26}, {8, 32}, {10, 21}, {2, 14}, {13, 13}};
      for (int i = 0; i < 10; ++i) {
        const auto& a = at[i];
        const auto& b = at[(i + 1) % 10];
        d.fillTriangle(px(17), py(18), px(a[0]), py(a[1]), px(b[0]), py(b[1]), kGold);
      }
      for (int i = 0; i < 10; ++i) stroke(at[i][0], at[i][1], at[(i + 1) % 10][0], at[(i + 1) % 10][1], 1, kInk);
      break;
    }
    case 2:  // Flower
      dot(17, 8, 6, inks[5]);
      dot(26, 15, 6, inks[5]);
      dot(22, 25, 6, inks[5]);
      dot(12, 25, 6, inks[5]);
      dot(8, 15, 6, inks[5]);
      dot(17, 17, 5, kGold);
      break;
    case 3:  // Smile
      dot(17, 17, 15, kInk);
      dot(17, 17, 13, kGold);
      stroke(12, 12, 12, 15, 2, kInk);
      stroke(22, 12, 22, 15, 2, kInk);
      stroke(10, 20, 13.5f, 23, 2, kInk);
      stroke(13.5f, 23, 20.5f, 23, 2, kInk);
      stroke(20.5f, 23, 24, 20, 2, kInk);
      break;
    case 4:  // Sun
      dot(17, 17, 8.5f, kGold);
      stroke(17, 2, 17, 5, 3, kGold);
      stroke(17, 29, 17, 32, 3, kGold);
      stroke(2, 17, 5, 17, 3, kGold);
      stroke(29, 17, 32, 17, 3, kGold);
      stroke(6, 6, 8, 8, 3, kGold);
      stroke(26, 26, 28, 28, 3, kGold);
      stroke(28, 6, 26, 8, 3, kGold);
      stroke(8, 26, 6, 28, 3, kGold);
      break;
    case 5:  // Note
      stroke(12, 26, 12, 7, 3, inks[4]);
      stroke(12, 7, 27, 4, 3, inks[4]);
      stroke(27, 4, 27, 23, 3, inks[4]);
      dot(9, 26, 5, inks[4]);
      dot(24, 23, 5, inks[4]);
      break;
  }
}

// Each icon is about 36 by 32 pixels, from its top left corner.
void icon(TFT_eSPI& d, Icon which, int x, int y) {
  auto stroke = [&](int ax, int ay, int bx, int by) {
    line(d, {int16_t(x + ax), int16_t(y + ay)}, {int16_t(x + bx), int16_t(y + by)}, 2, kInk);
  };
  switch (which) {
    case Icon::Pictures:
      d.drawRoundRect(x + 1, y + 3, 34, 26, 3, kInk);
      d.drawRoundRect(x + 2, y + 4, 32, 24, 3, kInk);
      stroke(4, 25, 13, 14);
      stroke(13, 14, 20, 21);
      stroke(20, 21, 25, 16);
      stroke(25, 16, 32, 24);
      d.fillCircle(x + 26, y + 10, 2, kInk);
      break;
    case Icon::Messages:
      d.drawRoundRect(x + 1, y + 4, 34, 24, 2, kInk);
      d.drawRoundRect(x + 2, y + 5, 32, 22, 2, kInk);
      stroke(3, 6, 18, 18);
      stroke(18, 18, 33, 6);
      break;
    case Icon::Draw:
      stroke(5, 27, 8, 18);
      stroke(8, 18, 24, 2);
      stroke(24, 2, 31, 9);
      stroke(31, 9, 15, 25);
      stroke(15, 25, 5, 27);
      stroke(21, 6, 27, 12);
      break;
    case Icon::Clock:
      d.drawCircle(x + 14, y + 14, 12, kInk);
      d.drawCircle(x + 14, y + 14, 11, kInk);
      stroke(14, 7, 14, 14);
      stroke(14, 14, 19, 18);
      d.fillCircle(x + 24, y + 25, 5, kInk);
      d.fillCircle(x + 30, y + 26, 4, kInk);
      d.fillRect(x + 20, y + 26, 13, 5, kInk);
      break;
  }
}
void badge(TFT_eSPI& d, int x, int y, int count) {
  char label[4];
  snprintf(label, sizeof(label), count > 9 ? "9+" : "%d", count);
  d.fillCircle(x, y, 11, kRust);
  text(d, label, x, y, Face::Small, kPale);
}
void envelope(TFT_eSPI& d, int count) {
  d.fillRoundRect(250, 10, 60, 42, 4, kInk);
  d.fillRoundRect(252, 12, 56, 38, 3, kPaper);
  line(d, {254, 14}, {280, 34}, 2, kInk);
  line(d, {280, 34}, {305, 14}, 2, kInk);
  badge(d, 306, 13, count);
}
// One flash of static between channels.
void snow(TFT_eSPI& d, const char* channel) {
  uint16_t row[160];
  for (int y = 0; y < 240; y += 2) {
    for (auto& pixel : row) {
      const uint32_t grey = 30 + esp_random() % 140;
      pixel = __builtin_bswap16(rgb(grey << 16 | grey << 8 | grey));
    }
    for (int copy = 0; copy < 4; ++copy) d.pushImage(copy % 2 * 160, y + copy / 2, 160, 1, row);
  }
  d.fillRect(236, 6, 78, 26, TFT_BLACK);
  text(d, channel, 275, 18, Face::Title, kGreen);
}
}  // namespace art
