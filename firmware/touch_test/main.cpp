// Stand-alone touch, brightness and beep test. No Wi-Fi, no settings, and nothing is
// saved: the calibration is forgotten when the power goes off. See README.md.
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <driver/dac.h>
#include "touch_calibration.h"
#include "touch_input.h"

using touch_input::Reading;
using touch_input::State;

namespace {
TFT_eSPI tft;
constexpr int kWidth = 320, kHeight = 240;
constexpr int kBarHeight = 36, kFooterTop = 222;
constexpr uint8_t kBootButton = 0;
constexpr float kPassPixels = 10;

// --- Brightness ---
constexpr uint8_t kBacklightChannel = 0;
constexpr uint8_t kLevels[] = {30, 65, 110, 170, 255};  // The lowest is a guess to check.
constexpr int kLevelCount = sizeof(kLevels);
int level = kLevelCount - 1;

void setLevel(int wanted) {
  level = constrain(wanted, 0, kLevelCount - 1);
  ledcWrite(kBacklightChannel, kLevels[level]);
  Serial.printf("[Light] Step %d of %d (%u/255)\n", level + 1, kLevelCount, kLevels[level]);
}

// --- Beep ---
// The ESP32's own tone generator on GPIO26 alone. The usual stereo sound setup would
// also take GPIO25, which is the touch clock.
void beep() {
  dac_cw_config_t tone = {};
  tone.en_ch = DAC_CHANNEL_2;  // GPIO26
  tone.scale = DAC_CW_SCALE_8;  // Quietest setting.
  tone.phase = DAC_CW_PHASE_0;
  tone.freq = 1000;
  tone.offset = 0;
  dac_cw_generator_config(&tone);
  dac_output_enable(DAC_CHANNEL_2);
  dac_cw_generator_enable();
  delay(150);
  dac_cw_generator_disable();
  dac_output_disable(DAC_CHANNEL_2);
  Serial.println("[Beep] Played on GPIO26. Silence is normal without a speaker.");
}

// --- Touch ---
TouchCalibration2D calibration{};

void report(const Reading& now) {
  static uint32_t last = 0;
  static State lastState = State::Idle;
  const uint32_t wait = now.state == State::Pressed ? 200 : 1000;
  if (now.state == lastState && millis() - last < wait) return;
  last = millis();
  lastState = now.state;
  char line[64];
  snprintf(line, sizeof(line), "raw x %4u  y %4u  pressure %4u  %s", now.x, now.y, now.z,
           touch_input::name(now.state));
  Serial.printf("[Touch] %s\n", line);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextPadding(kWidth - 40);
  tft.drawString(line, 4, kFooterTop + 2, 2);
  tft.setTextPadding(0);
  char step[8];
  snprintf(step, sizeof(step), "%d/%d", level + 1, kLevelCount);
  tft.drawString(step, kWidth - 30, kFooterTop + 2, 2);
}

// The BOOT button on the back works even if touch doesn't: next brightness, plus a beep.
void checkBootButton() {
  static bool wasDown = false;
  const bool down = digitalRead(kBootButton) == LOW;
  if (down && !wasDown) {
    setLevel((level + 1) % kLevelCount);
    beep();
  }
  wasDown = down;
}

Reading poll(bool showValues) {
  delay(10);
  checkBootButton();
  const Reading now = touch_input::read();
  if (showValues) report(now);
  return now;
}

void waitForRelease() {
  for (int quiet = 0; quiet < 5;) quiet = poll(false).state == State::Pressed ? 0 : quiet + 1;
}

float middle(uint16_t* values, int count) {
  for (int i = 1; i < count; ++i)
    for (int j = i; j > 0 && values[j] < values[j - 1]; --j) std::swap(values[j], values[j - 1]);
  return values[count / 2];
}

// Waits for a steady press of about a quarter second. The first readings are skipped
// because they wander while the pressure builds up.
TouchPair readPress(bool showValues) {
  constexpr int kSkip = 5, kKeep = 15;
  uint16_t x[kKeep], y[kKeep];
  waitForRelease();
  for (int count = 0; count < kSkip + kKeep;) {
    const Reading now = poll(showValues);
    if (now.state != State::Pressed) { count = 0; continue; }
    if (count >= kSkip) { x[count - kSkip] = now.x; y[count - kSkip] = now.y; }
    ++count;
  }
  return {middle(x, kKeep), middle(y, kKeep)};
}

void centered(const char* text, int y, int font = 2, uint16_t color = TFT_WHITE) {
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(color, TFT_BLACK);
  tft.drawString(text, kWidth / 2, y, font);
}

void target(TouchPair at, uint16_t color) {
  tft.drawFastHLine(at.x - 9, at.y, 19, color);
  tft.drawFastVLine(at.x, at.y - 9, 19, color);
  tft.drawCircle(at.x, at.y, 5, color);
}

// --- Screens ---
// Stays here while the chip doesn't answer, showing live values.
void checkChip() {
  tft.fillScreen(TFT_BLACK);
  centered("TOUCH TEST", 40, 4);
  centered("Don't touch the screen yet...", 90);
  for (;;) {
    int idle = 0, pressed = 0, stuck = 0;
    for (int i = 0; i < 100; ++i) {
      const State state = poll(true).state;
      ++(state == State::Idle ? idle : state == State::Pressed ? pressed : stuck);
    }
    Serial.printf("[Touch] Chip check: idle=%d pressed=%d no answer=%d\n", idle, pressed, stuck);
    if (idle >= 95) return;
    tft.fillRect(0, 70, kWidth, 130, TFT_BLACK);
    if (stuck > 50) centered("TOUCH CHIP NOT ANSWERING", 90, 2, TFT_RED);
    else centered("READS AS PRESSED WITH NOTHING ON IT", 90, 2, TFT_RED);
    centered("Take a photo of this screen.", 120);
    centered("BOOT button on the back: brightness + beep", 150);
  }
}

void calibrate() {
  constexpr int kInset = 30;
  const TouchPair corners[] = {{kInset, kInset}, {kWidth - kInset, kInset},
                               {kWidth - kInset, kHeight - kInset}, {kInset, kHeight - kInset}};
  const char* note = "Hold a pen cap or stylus on each cross";
  for (;;) {
    TouchPair raw[4];
    for (int i = 0; i < 4; ++i) {
      tft.fillScreen(TFT_BLACK);
      centered("CALIBRATE", 90, 4);
      centered(note, 125);
      centered("until the next one appears", 145);
      target(corners[i], TFT_YELLOW);
      raw[i] = readPress(false);
      Serial.printf("[Calibrate] Corner %d: raw %.0f, %.0f\n", i + 1, raw[i].x, raw[i].y);
    }
    float worst = 0;
    if (!fitTouch(raw, corners, 4, calibration, worst)) {
      note = "Values barely changed. Try again.";
      Serial.println("[Calibrate] Rejected: readings barely changed between corners.");
    } else if (worst > 5) {
      note = "One press was off. Try again.";
      Serial.printf("[Calibrate] Rejected: corners disagree by %.1f px.\n", worst);
    } else {
      Serial.printf("[Calibrate] OK, corners agree within %.1f px. x = %.5f %.5f %.2f, y = %.5f %.5f %.2f\n",
                    worst, calibration.ax, calibration.bx, calibration.cx,
                    calibration.ay, calibration.by, calibration.cy);
      return;
    }
  }
}

// Fresh presses, closer to the edges than the calibration crosses.
void checkAccuracy() {
  constexpr int kInset = 15;
  const TouchPair spots[] = {{kInset, kInset}, {kWidth - kInset, kInset},
                             {kWidth - kInset, kHeight - kInset}, {kInset, kHeight - kInset},
                             {kWidth / 2, kHeight / 2}};
  const char* names[] = {"Top left", "Top right", "Bottom right", "Bottom left", "Center"};
  float errors[5];
  bool pass = true;
  for (int i = 0; i < 5; ++i) {
    tft.fillScreen(TFT_BLACK);
    centered("ACCURACY CHECK", 60, 4);
    centered("Hold on each cross again", 85);
    target(spots[i], TFT_CYAN);
    const TouchPair hit = calibration.toScreen(readPress(false));
    errors[i] = touchDistance(hit, spots[i]);
    pass = pass && errors[i] <= kPassPixels;
    Serial.printf("[Accuracy] %s: landed at %.1f, %.1f, off by %.1f px\n", names[i], hit.x, hit.y,
                  errors[i]);
  }
  Serial.printf("[Accuracy] %s (limit %.0f px)\n", pass ? "PASS" : "FAIL", kPassPixels);
  tft.fillScreen(TFT_BLACK);
  centered(pass ? "PASS" : "FAIL", 25, 4, pass ? TFT_GREEN : TFT_RED);
  for (int i = 0; i < 5; ++i) {
    char line[48];
    snprintf(line, sizeof(line), "%s: off by %.1f pixels", names[i], errors[i]);
    centered(line, 62 + i * 24, 2, errors[i] <= kPassPixels ? TFT_WHITE : TFT_RED);
  }
  centered("Take a photo, then press to go on", 205);
  readPress(true);
}

const char* const kButtons[] = {"Dimmer", "Brighter", "Beep", "Clear", "Redo"};
constexpr int kButtonCount = 5, kButtonWidth = kWidth / kButtonCount;

void clearPad() {
  tft.fillRect(0, kBarHeight, kWidth, kFooterTop - kBarHeight, TFT_BLACK);
}

void drawPad() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_NAVY);
  for (int i = 0; i < kButtonCount; ++i) {
    tft.fillRoundRect(i * kButtonWidth + 1, 1, kButtonWidth - 2, kBarHeight - 3, 5, TFT_NAVY);
    tft.drawString(kButtons[i], i * kButtonWidth + kButtonWidth / 2, kBarHeight / 2, 2);
  }
  waitForRelease();
}

void runPad() {
  static int held = 0, quiet = 0;
  static bool drawing = false;
  const Reading now = poll(true);
  if (now.state != State::Pressed) {
    if (++quiet >= 3) held = 0;
    return;
  }
  quiet = 0;
  if (++held < 3) return;  // The first readings of a press wander.
  const TouchPair at = calibration.toScreen({float(now.x), float(now.y)});
  if (held == 3) {
    drawing = at.y >= kBarHeight;
    if (!drawing) {
      switch (constrain(int(at.x) / kButtonWidth, 0, kButtonCount - 1)) {
        case 0: setLevel(level - 1); break;
        case 1: setLevel(level + 1); break;
        case 2: beep(); break;
        case 3: clearPad(); break;
        case 4: calibrate(); checkAccuracy(); drawPad(); held = 0; break;
      }
      return;
    }
  }
  if (drawing && at.y >= kBarHeight + 3 && at.y < kFooterTop - 3)
    tft.fillCircle(at.x, at.y, 2, TFT_YELLOW);
}
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(600);
  Serial.println("\n=== Mini TV touch test (no Wi-Fi, saves nothing) ===");
  Serial.printf("Panel profile: %s\n", MINI_TV_PANEL_NAME);
  Serial.printf("Touch pins: clock=%u mosi=%u cs=%u miso=%u\n", touch_input::kClock,
                touch_input::kMosi, touch_input::kCs, touch_input::kMiso);
  pinMode(kBootButton, INPUT_PULLUP);
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  ledcSetup(kBacklightChannel, 5000, 8);
  ledcAttachPin(TFT_BL, kBacklightChannel);  // After init(), which sets the pin itself.
  setLevel(level);
  touch_input::begin();
  checkChip();
  calibrate();
  checkAccuracy();
  drawPad();
}

void loop() { runPad(); }
