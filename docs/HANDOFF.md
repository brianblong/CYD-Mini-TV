# Mini TV handoff

This document is for moving development to another computer without mixing the
public template with the private installation. It contains no secret values,
personal photographs, private network addresses, or tokens.

## Repository roles

### Public repository: `mini-tv`

The Git repository contains reusable source code, example configuration,
documentation, tests, printable models, and non-personal renders. Its remote is
the public CYD Mini TV project. Real Wi-Fi settings, device passwords, photos,
OTA private keys, release binaries, and deployed server state do not belong here.

### Private working copy: `mini-tv-private`

The adjacent `mini-tv-private` directory is not a Git repository. It is a local
installation/backup tree derived from the project and contains the material
needed to reproduce the actual personal installation. At handoff time it contains:

- `firmware/`, including ignored local settings, an installation-specific OTA
  public-key header, generated display data, build output, and private-target
  firmware variants;
- `homelab/`, including deployment-specific/generated server material;
- `MiniTV Photos/`, containing the personal photo collection;
- `enclosure/`, preserving the enclosure work used for the physical build;
- local result/metadata files used during the original work.

It is separate so the public repository can be cloned, reviewed, and published
without exposing personal data or credentials. Move it only through trusted,
preferably encrypted storage. Do not add a Git remote or copy its contents over
the public checkout wholesale.

## Exact hardware target

The project targets an **ESP32-2432S028** Cheap Yellow Display with both USB-C
and Micro-USB connectors. Repository evidence and the successful profile point
to the **ESP32-2432S028Rv3-style ST7789 revision**, with a 4 MB ESP32 target and
320 x 240 landscape output. PlatformIO intentionally uses the generic
`esp32dev` board definition.

Important qualification: the family name and connector layout do not uniquely
identify the LCD controller. The repository also carries an ILI9341 profile.
On the new setup, read the board silkscreen and run the visual test; treat the
ST7789 identity as the working, previously successful configuration rather than
assuming every ESP32-2432S028 is identical.

The project-local ST7789 display configuration is:

| Signal | GPIO/value |
| --- | --- |
| MOSI | 13 |
| SCLK | 14 |
| CS | 15 |
| DC | 2 |
| Reset | not separately controlled (`-1`) |
| Backlight | 21, active high |
| SPI host/mode | HSPI, mode 3 |
| SPI write frequency | 20 MHz |
| Color order | BGR |

## Toolchain and pinned versions

Versions verified from `firmware/platformio.ini` and the installed PlatformIO
packages on the old setup:

| Component | Version/setting | Notes |
| --- | --- | --- |
| PlatformIO Core | 6.2.0 | Old workstation installation |
| PlatformIO Espressif 32 platform | 6.10.0 | Pinned as `espressif32@6.10.0` |
| Arduino-ESP32 framework | 2.0.17 | Package reports `3.20017.241212+sha.dcc1105b`; this is PlatformIO's package form for Arduino-ESP32 2.0.17 |
| esptool | 4.5.1 | PlatformIO package reports `tool-esptoolpy 1.40501.0` |
| TFT_eSPI | 2.5.43 | Pinned library dependency |
| Board definition | `esp32dev` | Generic 4 MB ESP32 target |
| Flash mode | DIO | Set in `platformio.ini` |
| Partition table | `partitions.csv` | Project-owned OTA-capable layout |
| Upload speed | 115200 baud | Conservative/reliable setting |
| Serial monitor | 115200 baud | Firmware log speed |
| Portal runtime | Python 3.13 container | `python:3.13-slim` in Dockerfile |
| Flask / Gunicorn / Pillow | 3.1.2 / 23.0.0 / 11.3.0 | Pinned in `requirements.txt` |

The firmware uses the Arduino framework through PlatformIO; the Arduino IDE is
not required. PlatformIO invokes esptool automatically during upload.

The OTA release/test utility also imports Python's `cryptography` package, but
that dependency is not currently pinned in a requirements file. Install and pin
it as a follow-up before relying on a clean-machine release-tool test.

## COM port and USB driver

There is **no fixed or confirmed COM port stored in the repository**. No serial
device was connected during this handoff audit, so Windows reported no active
port. `COM3` in comments/documentation is only an example. Windows may assign a
different number on the new computer or even when using a different USB socket.

The exact USB-to-serial bridge was also not enumerable with the board
disconnected. CYD revisions commonly use either a **CH340/CH341** or **CP210x**
bridge; install only the driver that matches the hardware ID shown by Windows:

1. Connect the board with a known data-capable cable.
2. Open **Device Manager**.
3. Expand **Ports (COM & LPT)**. If it appears under **Other devices**, open its
   properties instead.
4. Open **Properties > Details > Hardware Ids**.
5. `VID_1A86` normally identifies a WCH CH340/CH341 bridge; install the current
   WCH driver. `VID_10C4` normally identifies a Silicon Labs CP210x bridge;
   install the current Silicon Labs VCP driver.
6. Disconnect and reconnect the board, then record the port shown as `COMn`.
7. In PlatformIO, use **Devices** or run `pio device list` to confirm the same
   port.

Do not guess the driver from the board's sales title. If no device appears, try a
different data cable and USB port before changing firmware.

## Set up the new development computer

1. Install Git and clone the public repository.
2. Install VS Code.
3. Install the PlatformIO IDE extension in VS Code. Allow its first-run setup to
   complete.
4. Open the `firmware` directory as the VS Code workspace.
5. Let PlatformIO resolve the pinned platform and TFT_eSPI dependency.
6. Connect the board and identify its real COM port and USB bridge as described
   above.
7. Copy `firmware/include/secrets.example.h` to
   `firmware/include/secrets.h` only when ready to restore private settings.
8. Verify that Git ignores the completed file:

   ```powershell
   git check-ignore -v firmware/include/secrets.h
   ```

9. Restore installation-specific keys/settings from `mini-tv-private` only after
   confirming their destinations remain ignored.

## Build the firmware step by step

### Safe compile first

1. In VS Code, open the PlatformIO sidebar.
2. Expand **Project Tasks > cyd_st7789_check > General**.
3. Select **Build**.
4. Confirm the build ends with `SUCCESS`.

This environment forces blank example settings and is intended for compile
validation. Do not use it as the configured production image.

Equivalent command from a terminal opened in `firmware/`:

```powershell
pio run -e cyd_st7789_check
```

If `pio` is not on `PATH`, use PlatformIO's terminal inside VS Code or invoke its
executable from the PlatformIO installation.

### Build the normal ST7789 image

1. Create/restore the ignored `include/secrets.h`.
2. Confirm that the server hostname, device identity, and credentials correspond
   to the intended private deployment without printing their values.
3. Select **Project Tasks > cyd_st7789 > General > Build**.
4. Confirm `SUCCESS`.

Equivalent CLI command:

```powershell
pio run -e cyd_st7789
```

The ILI9341 fallback is `cyd_ili9341`; use it only if the physical display test
shows the board is that revision.

## Flash the firmware step by step

1. Disconnect external loads and connect the display directly with a known-good
   data-capable USB cable.
2. Note the actual `COMn` in Device Manager or PlatformIO **Devices**.
3. In VS Code, select **Project Tasks > cyd_st7789 > General > Upload**.
4. PlatformIO normally auto-detects the port. If it chooses incorrectly, add the
   following locally under `[env]` in `platformio.ini`, replacing `COMn` with the
   observed value:

   ```ini
   upload_port = COMn
   monitor_port = COMn
   ```

5. Start the upload and wait for `SUCCESS`; do not unplug during erase/write.
6. If connection times out, hold the board's **BOOT** button as upload begins,
   release it when writing starts, and press **EN/RESET** afterward if needed.
   Button behavior varies by board revision, so try this only after verifying
   the port and cable.
7. Open **Project Tasks > cyd_st7789 > General > Monitor**.
8. Confirm logs at 115200 baud, correct screen orientation/colors, successful
   Wi-Fi association, time synchronization, verified HTTPS, and frame delivery.

Equivalent upload and monitor commands:

```powershell
pio run -e cyd_st7789 -t upload --upload-port COMn
pio device monitor --port COMn --baud 115200
```

## Firmware-to-homelab protocol

1. Firmware joins one of the configured 2.4 GHz Wi-Fi networks.
2. It synchronizes system time so the TLS certificate can be validated.
3. It opens verified HTTPS to the configured hostname on port 443. Redirects are
   disabled and HTTP/1.0 is used to simplify streaming.
4. NGINX verifies per-device Basic Auth, removes any client-supplied identity
   header, inserts the authenticated username as `X-Mini-TV-User`, and proxies
   to the private Flask service.
5. `GET /device/next?after=<photo-id>` returns either HTTP 204 or exactly 153,600
   bytes: 320 x 240 pixels, row-major, big-endian RGB565.
6. The firmware streams the frame in 15-row blocks, displays it, and retains a
   local fallback/current image for outages.
7. `POST /device/heartbeat` reports presence approximately every 30 seconds.
8. The optional OTA path fetches
   `/device/firmware/manifest.txt`, then a digest-named binary from the
   authenticated device's server directory. Firmware verifies device/hardware
   identity, SHA-256, version, and ECDSA P-256 signature before activation.

Flask port 8000 must remain private. The application trusts the identity that
NGINX supplies, so bypassing NGINX would break the security boundary.

## The reported eight uncommitted items

Before these handoff documents were created, `git status --untracked-files=all`
reported **six Git-visible paths**, not eight. Two additional local/ignored items
explain the likely count seen during the move. The exact observed set and
recommendation is:

| # | Path/item | State and purpose | Commit? |
| --- | --- | --- | --- |
| 1 | `homelab/portal/app.py` | Adds portrait side artwork plus a `restyle-portraits` migration command. | **Yes.** All 17 portal tests passed. |
| 2 | `homelab/portal/templates/portal.html` | Modified: explains the portrait artwork in the upload UI. | **Yes, with item 1.** |
| 3 | `homelab/portal/test_portal.py` | Modified: tests new portrait rendering and migration. | **Yes, with item 1.** |
| 4 | `homelab/portal/static/chantilly-scrolls.png` | 320 x 240 artwork cropped from the original AI-generated comparison board for this project. No embedded metadata or personal photo. | **Yes, with item 1.** |
| 5 | `enclosure/prototype_v3/slotted_screws/back_screws_m3x10.3mf` | Slicer project/plate for the V3 slotted M3 x 10 screws. Archive integrity and extracted text passed the move audit. | **Yes, separately.** |
| 6 | `tools/apply-private-home-target.ps1` | Historical one-time helper for a matching old private firmware tree. Symbolic credential references only. | **Yes, for move history.** Back up the target and review before use; it is not a general setup command. |
| 7 | `homelab/releases/chantilly-scrolls-update.tar.gz` | Ignored generated deployment archive. | **No.** It is a deployment artifact and is correctly ignored. Rebuild it when needed. |
| 8 | `.venv/` | Ignored local Python virtual environment (a directory containing many generated files, not one source file). | **No.** Recreate it from `requirements.txt` on the new machine. |

Thus the phrase “eight uncommitted files” is not literally Git's current count:
there are six Git-visible paths, one ignored archive, and one ignored generated
environment directory. The root status and handoff documents under `docs/` are
additional source documentation.

## Migration safety checklist

- Copy `mini-tv-private` using encrypted storage and verify the copy before
  removing the old one.
- Never paste or print `secrets.h`, `.env` files, password files, private keys,
  personal photos, or release binaries into logs or public issues.
- Recreate `.venv` and `.pio`; do not migrate generated dependencies unless
  diagnosing a version-specific failure.
- Confirm all private destinations with `git check-ignore -v` before copying.
- Run `git status` and inspect `git diff --cached` before every public commit.
- Keep USB access available until normal networking and OTA have both been
  verified on the new setup.
