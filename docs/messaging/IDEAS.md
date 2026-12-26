# Extra features: research and picks

Researched 2026-12-26. Proposed, not approved or built. Goes with [the plan](PLAN.md).
Mockups: [extra screens](mockups/extras.html).

## Audio: the hard part is already on the board

The board model we use has an amplifier and a 2-pin speaker socket, driven by GPIO26
([pin list][pins], [add-ons][addons]). It has no speaker and no microphone.

| Question | Finding |
| --- | --- |
| What to buy | One small 8 ohm speaker per TV with a 1.25 mm 2-pin plug. Search listings showed 20 for $18.99 plus shipping ([eBay][ebay]) and a small multi-pack for $1.09 ([AliExpress][ali]). Prices change. |
| Sound quality | Fine for chimes and probably speech, poor for music. The sound output is 8-bit and the amplifier is set about 14.5 times too strong, which causes distortion ([measurements][hexe]). Keep the volume low in software first. A resistor swap improves it, but isn't needed to start. |
| Power | Spikes over 500 mA were measured while playing, on a board with the resistor swap ([same source][hexe]). Use a good wall adapter, not a computer port. |
| Touch conflict | The usual stereo setup also takes GPIO25, which is the touch clock. Use GPIO26 alone ([worked example][larsi]). |
| Software risk | The built-in sound output works in Arduino 2.0.17 according to one library's [maintainer][dac], but another project reports trouble from 2.0.10 on. Our pinned platform is 2.0.17. Prove a beep before building more. |
| Fit | The case is 40 mm deep and the board's rear parts end 11 mm behind the glass, leaving about 26 mm. A 28 mm wide speaker should fit behind the back vents, clear of the USB plug. It needs a small printed holder. |

**Voice notes.** Record on the website, play on the TV. The browser converts the sound,
so the server needs no audio program. A 15 second note compressed to 4 bits at 16 kHz is
120,000 bytes, which fits in the 153,600 byte photo memory while the slideshow pauses.

**Recording on the TV.** Possible later with an INMP441 microphone module. It would use
all three free pins (22, 27 and 35), so it rules out the real knob below.

**Skip music and radio.** People have built both on this board, but the quality is poor
and secure photo downloads already use most of the memory.

## What similar products get right

- [Lovebox][lovebox]: a heart spins when a note arrives, and spinning it back sends
  hearts to the sender. Reviews praise that small signal and complain about paywalls.
- [Skylight][skylight]: tapping a heart on a photo tells the person who sent it.
- [Friendship Lamps][lamp]: one touch lights the other person's lamp. A pair is listed
  at $170.

The shared lesson: a one-touch "thinking of you" matters as much as full messages.

## Picks

Cost is my estimate of work compared with the messages feature itself.

| Pick | Why | Cost |
| --- | --- | --- |
| Hold a photo to send a heart | One touch, no menu, and it works as a photo reaction too | Small |
| Swipe for the next or previous photo | The first thing anyone will try | Small, but see below |
| Channels, with a flash of static | Gives every feature a home and fits the TV theme | Medium |
| Clock and weather for both homes | Useful all day. The server draws it like a photo | Small |
| Chime and voice notes | The biggest upgrade for a few dollars | Medium |
| Daily doodle | A reason to use drawing every day | Small once drawing works |
| Countdown cards | Birthdays and visits. The server draws them | Small |
| Night mode | A bright screen and chimes at 2 AM would be awful | Small |
| Drawing replay and stamps | Replay reuses the saved pen lines | Small |

Weather can come from [Open-Meteo][weather]: free for non-commercial use, no key, credit
required. It would receive an approximate location for each home, set only in the
private settings.

## Later, with extra hardware

- **MicroSD card.** The board has a slot. Without a card, one photo can be ready ahead and
  further swipes wait on a download. A card could hold every photo, making swipes quick
  and the slideshow work offline. The photos would be readable by anyone who took the card.
- **A real knob.** Turn one of the fake knobs to change channel, using a rotary encoder on
  pins 22 and 27. It needs a changed front and a reprint.
- **Two-player games**, taking turns: tic-tac-toe first. Turns suit the slow connection.

## Ruled out

- **Automatic brightness.** The light sensor is on the front [beside the screen][ldr], where
  our case should cover it. A schedule does the job.
- **Live video, calls and live shared drawing.** The connection and memory are too small.
- **Arcade emulators and a voice assistant.** Fun, but separate projects.

## Changes to the plan

1. Use a touch library that runs on ordinary pins, `XPT2046_Bitbang_Slim`, instead of
   `XPT2046_Touchscreen`. The chip has two usable fast buses; the screen has one, and this
   keeps the other free for a memory card ([explanation][trouble]).
2. Never play sound during a secure connection until memory is measured. Only 23-26 KB was
   free then.
3. Build in this order. Each part is released and used before the next one starts.

| Release | Contents |
| --- | --- |
| 1. Touch and messages | The existing plan, plus swipe, hearts and night mode |
| 2. Sound | Beep test, chime, volume, quiet hours, voice notes, speaker holder |
| 3. Channels | Clock and weather, daily doodle, countdowns, replay and stamps |
| 4. Hardware extras | Memory card, real knob or microphone, if still wanted |

## Not checked

- That Brian's two boards have the speaker socket and memory card slot. Sellers change
  these boards, so look at the back of one before buying.
- Sound quality, volume through the case, and memory use while playing.

[pins]: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md
[addons]: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/ADDONS.md
[trouble]: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/TROUBLESHOOTING.md
[hexe]: https://github.com/hexeguitar/ESP32_TFT_PIO
[larsi]: https://larsi.org/make/cyd/
[dac]: https://github.com/schreibfaul1/ESP32-audioI2S/issues/868
[ebay]: https://www.ebay.com/shop/speaker-28mm?_nkw=speaker+28mm
[ali]: https://www.aliexpress.us/item/3256811909013904.html
[lovebox]: https://en.lovebox.love/products/lovebox-color-photo
[skylight]: https://myskylight.com/pages/support/
[lamp]: https://filimin.com
[weather]: https://open-meteo.com/en/terms
[ldr]: https://randomnerdtutorials.com/esp32-cheap-yellow-display-cyd-pinout-esp32-2432s028r/
