# Mini TV

ESP32 Wi-Fi photo frame: firmware, a printed retro TV case and a Flask photo portal.

## Read before working on a part
- Firmware: `firmware/README.md`, `firmware/VALIDATION.md`
- Portal: `homelab/portal/README.md`, `homelab/portal/DEVICE_PROTOCOL.md`
- Live server or releases: `docs/homelab/HANDOFF.md`, `firmware/DEPLOYMENT.md`
- Case: `docs/enclosure/STATUS.md`, `docs/enclosure/HANDOFF.md`

## Commands
Run from the repo root, in a Python virtual environment.
- Install: `python -m pip install -r homelab/portal/requirements.txt cryptography`
  (`cryptography` is only for the firmware tool tests; no requirements file lists it)
- Preview the portal: `python homelab/portal/preview.py`, then open
  http://127.0.0.1:8765/admin/
- Portal tests: `python -m unittest discover -s homelab/portal -p "test_*.py"`
- Portal script: `node --check homelab/portal/static/portal.js`
- Firmware tool tests: `python -m unittest discover -s firmware/tools -p "test_*.py"`
- Firmware compile, from `firmware/`: `pio run -e cyd_st7789_check`
  (on the Linux server, PlatformIO is `~/.venvs/platformio/bin/pio`)
- Case: `enclosure/prototype_v3/build.ps1` (needs PowerShell and OpenSCAD; not run
  on the Linux server)

## Done means
The checks for the part you changed pass. Portal: both test commands and
`node --check`. Firmware: the compile check. Case: `build.ps1`, including its mesh
and thread checks. Colors, Wi-Fi, updates and print fit need the real hardware, so
list them as not checked.

## Easy to get wrong
- Never flash `cyd_st7789_check`. It has blank settings and can't connect.
- Firmware built with real settings contains the Wi-Fi and device passwords, so
  never publish a built binary.
- Flask trusts the `X-Mini-TV-User` header that NGINX sets. Exposing port 8000
  would let anyone pose as a TV.
- A frame is exactly 153,600 bytes of big-endian RGB565. Change the portal and
  firmware together.
- Display settings go in `firmware/include/tft_setup.h`, not the installed
  TFT_eSPI library, because reinstalling the library wipes edits there.
- Edit `.scad` files, never STLs; a rebuild overwrites them. The V3 build also
  copies the back, knobs and antennas from `enclosure/prototype_v2`, and V3 screws
  import V2 threads, so don't remove V2.
- Don't mirror or scale the prints. The threads are already mirrored to suit.

## Off limits
- This repo is public. Keep out real photos, network addresses, host names, Wi-Fi
  names and the portal's web address. Those belong in the private copy.
- Don't run `firmware/tools/release.py init` for TVs already in use. They only
  accept updates signed with the existing key, so a new one means USB reflashing.
- `tools/apply-private-home-target.ps1` is kept for history. Don't run it.
