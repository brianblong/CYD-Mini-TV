#include <Arduino.h>
#include <driver/dac.h>
#include "sound.h"

namespace sound {
namespace {
const uint16_t notes[] = {660, 880};
constexpr uint32_t kNoteMs = 160;
int playing = -1;
uint32_t started = 0;

// The ESP32's own tone generator on GPIO26 alone. The usual stereo sound setup would also
// take GPIO25, which is the touch clock.
void note(uint16_t frequency) {
  dac_cw_config_t tone = {};
  tone.en_ch = DAC_CHANNEL_2;  // GPIO26
  tone.scale = DAC_CW_SCALE_8;  // Quietest setting.
  tone.phase = DAC_CW_PHASE_0;
  tone.freq = frequency;
  dac_cw_generator_config(&tone);
  dac_output_enable(DAC_CHANNEL_2);
  dac_cw_generator_enable();
}
}  // namespace

void chime() {
  playing = 0;
  started = millis();
  note(notes[0]);
  Serial.println("[Sound] Chime.");
}
void update() {
  if (playing < 0 || millis() - started < kNoteMs) return;
  started = millis();
  if (++playing < 2) { note(notes[playing]); return; }
  playing = -1;
  dac_cw_generator_disable();
  dac_output_disable(DAC_CHANNEL_2);
}
}  // namespace sound
