# Mini TV project status

This repository is the public, reusable version of a Wi-Fi-connected Mini TV
picture frame. It deliberately excludes personal photographs, credentials,
private signing material, deployment addresses, and machine-specific settings.

## At a glance

| Part | Purpose | Current state |
| --- | --- | --- |
| Firmware | Runs the display, joins Wi-Fi, downloads frames, retains an offline image, reports status, and supports signed OTA updates | Functional and previously validated on the ST7789 board profile. Version is `1.0.2` (`10002`). Public builds use blank example settings; real settings belong only in ignored/private files. |
| Enclosure | Printable retro-TV housing, back, knobs, antennas, fasteners, and fit tests | Prototype V3 is the current design. Its integrated threaded posts were physically tested successfully. V3 reuses the V2 exterior and back geometry. |
| Homelab | Flask photo portal, NGINX boundary, image preparation, device endpoints, status, and per-device firmware delivery | Core portal and device protocol are implemented and tested. Chantilly lace portrait borders and the legacy portrait conversion are included. See [homelab status](docs/homelab/STATUS.md). |

## Firmware state

- Target: ESP32-2432S028 family, using the ESP32 `esp32dev` PlatformIO board
  definition.
- Working/default display profile: ST7789, configured for the documented
  ESP32-2432S028Rv3-style pinout.
- Alternate profile: ILI9341, retained because visually similar CYD boards use
  different display controllers.
- Display output: 320 x 240, landscape, RGB565.
- Current firmware version: `1.0.2`; hardware release identity:
  `cyd-st7789-4m-v1`.
- Normal server traffic uses verified HTTPS on port 443 with per-device Basic
  Auth. Redirects are disabled.
- OTA packages are signed, with rollback. Both worked on the Home TV with a throwaway key and a
  test website, not yet with the real key or starting from 1.0.2.

## Enclosure state

- Prototype V3 is recommended. Four M3 x 4 mm screws hold the PCB and four M3 x 10 mm the back, in printed threads.
- The glass should sit flush. Cable opening, vents, knobs and antennas are modeled.
- A slotted printed-screw variant has a `.3mf` project. Print the fit coupon first.

## Homelab state

- Flask serves the browser portal and private device API. Tailscale Funnel terminates public HTTPS; NGINX verifies Basic Auth, overwrites
  the trusted device-identity header, and proxies to Flask.
- Uploaded images are converted to exact 320 x 240 RGB565 frames.
- Photos, status and releases are mounted from outside the source tree. Keep port 8000 private.
- Portraits get Chantilly lace on the sides, now black on charcoal. Live since
  2026-12-25 (image `mini-tv-portal:chantilly-black-1`), and approved by Brian.
- All 45 saved portraits were converted that day. The earlier copies are only on the server.

## Touch update (messages, drawing, clock and weather)

- Scope is chosen and ships as one update. See [the plan](docs/messaging/PLAN.md).
- Step 2 (website) is merged to `main` but not live. Going live needs a new image (its build
  is untested), the new NGINX file, time zones and locations in the private `portal.env`,
  and the live site's personal wording kept. The plan launches it with the TV software.
- Step 1 is merged to `main`: a stand-alone touch test and a one-hour photo check.
  Both passed on the Home TV on 2026-12-28. See [the results](firmware/touch_test/README.md).
  Drawing must join points into lines. Buy no speaker yet.
- **Memory no longer blocks step 3.** Bursts of messages meant for every device on the Wi-Fi took
  nearly all of it. The firmware now drops them on arrival, and the lowest free memory went from
  380 to 7,888 bytes in 20-minute runs ([results](firmware/touch_test/README.md#results)).
- Steps 3 to 5 (TV screens, messages and drawing) are built and tested on the Home TV with
  scripted presses and a test website ([results](firmware/touch_test/README.md#the-screens-2026-12-30)).
- Waiting for Brian: about 10 minutes of real pressing (setup crosses, feel, colors), access to the
  live server, and the update signing key. The version stays `1.0.2` until then: not a release.
- The next release must be numbered above 10004, because the Home TV has tried test update 10004.
- The Home TV is on USB at the Proxmox node, running the new firmware. Keep its
  backup for the update rehearsal, then ask before deleting the copied settings, builds and backup from both servers.
- When both TVs get the touch update, change both Wi-Fi passwords and both TV logins too.

## Next five steps for the move

See [docs/HANDOFF.md](docs/HANDOFF.md) for the source and private-data inventory.

1. **Verify the lace frames.** Check that both TVs receive them.
2. **Preserve the private installation separately.** Back up the private tree,
   production VM, photo data, and signing identity before changing machines.
3. **Prepare the new workstation.** Install Git, VS Code, PlatformIO, the correct
   USB-to-serial driver, Python, and optional enclosure tools. Clone this public
   repository and copy the private tree separately through encrypted storage.
4. **Reconnect and identify the board.** Use Device Manager/PlatformIO to record
   the new COM port and USB bridge, run the blank ST7789 compile/upload test, and
   confirm colors, rotation, serial output, and driver stability.
5. **Restore the private deployment safely.** Restore ignored device settings,
   photos, OTA keys, and server configuration from the private copy; verify Git
   ignores them; then test HTTPS frame delivery, heartbeat, offline retention,
   and OTA while USB recovery is available.
