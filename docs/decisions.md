# Project decisions

This file records the important technical and project-boundary decisions so a
new maintainer can understand not only what exists, but why.

## Public template and private installation are separate

**Decision:** Keep reusable code, examples, tests, and models in the public Git
repository. Keep real photos, network credentials, device passwords, OTA keys,
release binaries, and deployed state in `mini-tv-private` or other private
storage.

**Why:** A public template is useful to other builders, while credentials and
personal content cannot be made safe merely by deleting them in a later commit.
The separation also makes privacy audits and backups easier.

## Use PlatformIO with pinned dependencies

**Decision:** Build the Arduino-based ESP32 firmware with PlatformIO, pinning
Espressif 32 platform 6.10.0 and TFT_eSPI 2.5.43.

**Why:** PlatformIO gives reproducible environments, dependency resolution,
multiple named board profiles, integrated upload/monitor tasks, and a straightforward
blank-credential compile check. Pinning reduces surprise changes during migration.

## Use a project-owned TFT_eSPI configuration

**Decision:** Force `firmware/include/tft_setup.h` into every compilation unit
instead of editing the installed TFT_eSPI library.

**Why:** Library-directory edits disappear when dependencies are reinstalled and
are hard to reproduce. Keeping pins, SPI mode, inversion, and color order in the
repository makes a clean clone build consistently.

## Default to ST7789 but retain ILI9341

**Decision:** Make `cyd_st7789` the default environment and retain
`cyd_ili9341` as an alternate.

**Why:** The successfully used USB-C/Micro-USB board matches the ST7789 Rv3-style
profile, but ESP32-2432S028 sellers reuse similar names and layouts across
different controllers. A visual hardware test is more reliable than the sales
title alone.

## Keep a blank compile-check environment

**Decision:** Provide `cyd_st7789_check` with
`MINI_TV_USE_EXAMPLE_SETTINGS=1`.

**Why:** Contributors and CI-like checks can compile public source without
possessing private credentials. It also catches dependency/configuration failures
before real settings are introduced.

## Use exact RGB565 frames from the server

**Decision:** The portal converts photos into exact 320 x 240, big-endian RGB565
frames; firmware streams them in fixed row blocks.

**Why:** Server-side conversion keeps image decoding and memory pressure off the
ESP32. Exact length and format checks make partial or malformed downloads easy to
reject while retaining the currently displayed image.

## Keep the current image through outages

**Decision:** Network, authentication, or server failures do not blank the
display; the previous/fallback frame remains.

**Why:** A picture frame should continue functioning as an object in the room
even when infrastructure is temporarily unavailable.

## Put NGINX in front of Flask

**Decision:** Expose only an HTTPS reverse proxy. NGINX performs Basic Auth,
overwrites the device-identity header, and forwards requests to a private Flask
service.

**Why:** The Flask routes trust the proxy-supplied identity. Centralizing TLS and
authentication at NGINX provides a clear security boundary and avoids exposing
Gunicorn/Flask directly.

## Use separate device identities

**Decision:** Support separate authenticated identities (for example, local and
remote displays) and isolate firmware releases by identity.

**Why:** Unique credentials limit the impact of one device being lost or
reprovisioned and prevent one display from receiving a release intended for
another.

## Require verified HTTPS and disable redirects

**Decision:** Synchronize time, validate the server certificate, connect on port
443, and reject HTTP redirects.

**Why:** Device passwords and personal frames must not be sent to an unverified
endpoint. Disabling redirects prevents credentials from being silently forwarded
to an unexpected host.

## Sign OTA releases and retain USB recovery

**Decision:** OTA manifests bind version, device, hardware identity, SHA-256
digest, and an ECDSA P-256 signature. Use rollback/self-test behavior and keep
USB flashing available.

**Why:** HTTPS protects transport, while signatures establish release
authenticity even if storage is altered. USB remains the dependable recovery
path for key loss, network errors, or a bad update.

## Keep built firmware private

**Decision:** Never publish release binaries built with real settings.

**Why:** Wi-Fi and device credentials are compiled into the normal firmware
image. Source may be public while a configured binary is sensitive.

## Use Prototype V3 integrated threads

**Decision:** Recommend the V3 enclosure with threaded PCB supports and rear
posts, while preserving V1/V2 sources and tests.

**Why:** V3 removes eight loose nuts and was physically confirmed to accept the
printed screws. Older versions remain useful for traceability, comparison, and
fallback fabrication.

## Test fit before a full enclosure print

**Decision:** Print the thread coupon and spacers before the housing.

**Why:** Small printed threads vary with printer, nozzle, layer height, material,
and calibration. A small test saves time/material and avoids risking the PCB.

## Treat slicer projects as optional source artifacts

**Decision:** STL/OpenSCAD files are primary reusable enclosure artifacts; `.3mf`
projects may be committed when they contain deliberately reusable plate/settings
and have been checked for machine or personal metadata.

**Why:** A `.3mf` can improve reproducibility but may also contain printer-specific
settings and metadata. It should be reviewed and committed separately rather than
assumed safe.

## Preserve the historical home-target migration helper

**Decision:** Retain the credential-free helper for migration history as part of
the requested move. It is a one-time transformation of a matching older private
firmware tree, not a general-purpose installer.

**Why:** The script contains no secret values, but it encodes the topology and
behavior of one private installation and mutates source files by exact text
replacement. That is brittle and conflicts with the public repository's role as
a neutral template.

## Require provenance for decorative artwork

**Decision:** The bundled `chantilly-scrolls.png` was cropped and resized from
the original AI-generated Chantilly Scrolls comparison image created for this
project. It contains generated lace artwork and no personal photo. Include it
with the portal change; preserve this provenance in the project documentation.
`chantilly-black.png` is the same artwork as much thicker, black lace on dark bone
(`#CBBB9B`). It is the border in use; the original stays so `restyle-portraits`
can recognize portraits saved with it.

**Why:** Removing personal data is not enough for a public repository; every
bundled asset also needs redistribution rights and an understandable purpose.
