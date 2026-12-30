# Mini TV firmware

This PlatformIO project targets ESP32-2432S028 displays. It connects to a private
photo portal, downloads display-ready frames, keeps an offline snapshot, reports
device status, and supports application-level signed OTA updates.

The repository contains blank example settings only. A fresh build starts with a
neutral color test until a server frame is available.

## Requirements

- VS Code with the PlatformIO IDE extension
- an ESP32-2432S028-compatible display
- a data-capable USB cable
- access to a configured Mini TV photo portal

## Private configuration

Copy `include/secrets.example.h` to `include/secrets.h` and enter your own values.
The completed file is ignored by Git.

```cpp
constexpr char WIFI_SSID[] = "";
constexpr char WIFI_PASSWORD[] = "";
constexpr char REMOTE_WIFI_SSID[] = "";
constexpr char REMOTE_WIFI_PASSWORD[] = "";
constexpr char TV_SERVER_HOST[] = "photos.example.com";
constexpr char TV_SERVER_USER[] = "tv-remote";
constexpr char TV_SERVER_PASSWORD[] = "";
```

The optional second Wi-Fi network is tried first and the primary network is used
as a fallback. Leave the second network blank if it is unnecessary.

Never commit `secrets.h`. Credentials are compiled into normal firmware binaries,
so do not publish or share release binaries built with real settings.

## Build and upload

Open the `firmware` directory as the VS Code folder. In PlatformIO, use:

1. **Project Tasks → cyd_st7789 → General → Build**
2. **Project Tasks → cyd_st7789 → General → Upload**
3. **Project Tasks → cyd_st7789 → General → Monitor**

The default monitor speed is 115200 baud. If automatic serial-port detection is
ambiguous, set `upload_port` and `monitor_port` in `platformio.ini` to the port
shown by your operating system.

`cyd_st7789` uses `TV_SERVER_USER` and both Wi-Fi networks. `cyd_st7789_home` is the Home TV:
always `tv-local` with `TV_LOCAL_SERVER_PASSWORD`, on the primary network only.

The `cyd_st7789_check` environment compiles with blank example settings for safe
validation. Do not flash that environment to a device you expect to connect.

## Touch screens

Tap a photo for the home screen, swipe left or right for another photo, and swipe up or down for
the clock. The first press on a new TV sets up touch with four crosses. To set it up again, hold a
finger still on a photo for five seconds.

- `ui.cpp` draws everything and runs in the main loop. `player.cpp` is the network worker. It lends
  the one picture-sized memory to the screen, which always gives it back.
- `saved.cpp` keeps photos, one message, one unsent message and the unfinished drawing in the
  existing `tvcache` area. The partition map hasn't changed. `settings.cpp` keeps the small settings.
- `ui_logic.h` has the parts a computer can test: gestures, pen lines, the portal's text and clock.
- A website without the message pages answers 404 or 403. The TV then shows photos as before, and
  keeps anything drawn until it can be sent.

`cyd_st7789_ui_test` tests the screens with nobody at the TV: `tools/ui_portal.py` runs the real
portal code with made-up content, and `tools/ui_driver.py` presses the screen and takes screenshots
over USB. Presses and screenshots are simulated, so real touch, colors and sound need a person.

## Shared Wi-Fi messages

Devices on a network often send messages to every other device. The Wi-Fi driver holds a 2.3 KB
buffer for each, so a burst could use all of the TV's memory. `wifi_filter.cpp` drops the ones the
TV doesn't use as they arrive. [The measurements](touch_test/README.md#results) are with the touch test.

## Memory report

Every minute the serial monitor shows four `[Memory]` lines. The first three say when it
happened and what the network worker was doing:

- **Lowest this minute** and **Lowest since start** are real totals, sampled every
  millisecond. A shorter dip can be missed, so the true low may be slightly lower.
- **Sum of area lows** adds each memory area's own lowest point, which may not have
  happened together. The true low is never below it. It also shows when it last fell, so
  it catches the timing of dips too short to sample.
- **Least unused stack** is the smallest spare working space each task has had.

`photo connect` and `check-in` cover finding the server, the secure handshake and the reply.
Drawing and Wi-Fi run separately, so a dip during `idle` points to them.

## Display profiles

The default profile is the ST7789 revision. An alternate `cyd_ili9341` environment
is included because ESP32-2432S028 boards exist with different display controllers.
Board labels alone may not identify the panel revision; validate colors, rotation,
and pin behavior on your hardware.

## OTA signing

Run `python tools/release.py init` once to create `keys/ota-private.pem` and
`include/ota_public_key.h`. Both installation-specific files are ignored by Git;
the repository ships a compile-only placeholder instead. Keep the private key out
of Git and back it up in encrypted storage. Losing it requires a USB installation
of firmware containing a new signing identity.

See [DEPLOYMENT.md](DEPLOYMENT.md) for the generic server and device workflow.
