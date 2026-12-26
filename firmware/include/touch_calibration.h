#pragma once
#include <math.h>
#include <stddef.h>

// Turns raw touch readings into screen pixels. No Arduino code, so it can be tested
// on a computer. The fit handles axes that are swapped, reversed or slightly tilted.
struct TouchPair { float x; float y; };

struct TouchCalibration2D {
  float ax, bx, cx;  // screen x = ax * raw x + bx * raw y + cx
  float ay, by, cy;  // screen y = ay * raw x + by * raw y + cy

  TouchPair toScreen(TouchPair raw) const {
    return {ax * raw.x + bx * raw.y + cx, ay * raw.x + by * raw.y + cy};
  }
};

inline float touchDistance(TouchPair a, TouchPair b) {
  return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
}

// Least-squares fit through the corner presses. Returns false if the readings barely
// changed between corners. worst is the largest leftover error in pixels: one careless
// press spreads over all four corners, so a 20 pixel slip shows as about 5.
inline bool fitTouch(const TouchPair* raw, const TouchPair* screen, size_t count,
                     TouchCalibration2D& out, float& worst) {
  TouchPair r{0, 0}, s{0, 0};
  for (size_t i = 0; i < count; ++i) {
    r.x += raw[i].x / count; r.y += raw[i].y / count;
    s.x += screen[i].x / count; s.y += screen[i].y / count;
  }
  float xx = 0, xy = 0, yy = 0, xsx = 0, ysx = 0, xsy = 0, ysy = 0;
  for (size_t i = 0; i < count; ++i) {
    const float dx = raw[i].x - r.x, dy = raw[i].y - r.y;
    const float ex = screen[i].x - s.x, ey = screen[i].y - s.y;
    xx += dx * dx; xy += dx * dy; yy += dy * dy;
    xsx += dx * ex; ysx += dy * ex; xsy += dx * ey; ysy += dy * ey;
  }
  const float det = xx * yy - xy * xy;
  const float leastSpread = 400.0f * 400.0f * count;  // Raw values run from 0 to 4095.
  if (xx < leastSpread || yy < leastSpread || det < 0.5f * xx * yy) return false;
  out.ax = (xsx * yy - ysx * xy) / det;
  out.bx = (ysx * xx - xsx * xy) / det;
  out.ay = (xsy * yy - ysy * xy) / det;
  out.by = (ysy * xx - xsy * xy) / det;
  out.cx = s.x - out.ax * r.x - out.bx * r.y;
  out.cy = s.y - out.ay * r.x - out.by * r.y;
  worst = 0;
  for (size_t i = 0; i < count; ++i)
    worst = fmaxf(worst, touchDistance(out.toScreen(raw[i]), screen[i]));
  return true;
}
