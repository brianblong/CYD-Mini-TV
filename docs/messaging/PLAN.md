# The touch update: the plan

Status: scope chosen by Brian on 2026-12-26. Steps 1 to 5 are built, and step 6
(going live) hasn't started. The exact
device routes are in [the device protocol](../../homelab/portal/DEVICE_PROTOCOL.md).
Mockups: [website](mockups/website.html) and [TV screens](mockups/tv.html).

## What it does

- A new **Messages** page on the website sends words, a drawing, a picture, or all
  three on one card, to one TV or both.
- A TV showing pictures gets an envelope in the corner when it has an unread message.
- Tapping the TV opens a home screen with four cards: Pictures, Messages, Draw, Clock.
- Clock shows the time, and the weather at both homes.
- Swiping left or right changes the photo. Swiping up or down changes channel.
- Dimmer and Brighter buttons change the screen by hand. Nothing dims by itself.
- A chime plays for a new message, with an on/off button. It needs a small speaker;
  without one the TV is just silent.
- Drawings can be replayed line by line, and the TV has stamps.
- A TV can send a drawing or a one-tap quick reply to the website or the other TV.

## What exists today

| Fact | Effect on the plan |
| --- | --- |
| No touch code exists. The board profile we use lists an XPT2046 pressure touch chip on its own wires. | Test touch first. It feels a press, not a light tap, and one finger at a time. |
| The picture in memory takes 153,600 bytes. About 23-26 KB was free during a secure connection. | The TV can't hold a second picture. Drawings are kept as pen lines. |
| The TV asks for a picture every 5 seconds, but changes were observed 10-23 seconds apart. | The envelope appears within roughly that time. |
| NGINX allows only GET under `/device/`, apart from the check-in. | Sending from a TV needs a small NGINX change as well as portal code. |
| The website has one shared password and no limit on wrong guesses. | It can't prove who sent something. Add a guess limit before messages go live. |
| Wireless updates are coded but have never been proven on a real TV. | Prove one on the Home TV before the Away TV gets any of this. |

## How it works

### Website to TV

1. The browser sends the card. The portal checks it and makes a 320 x 240 PNG, as it
   does for photos.
2. The TV's normal picture request comes back with two extra headers: the unread
   count and the newest unread message's ID. No extra connections. Firmware 1.0.2
   ignores headers it doesn't ask for, so the portal can go live first.
3. The TV draws the envelope over each photo until the message is read.
4. The TV downloads the newest unread message into spare flash, so it opens at once.
5. Opening it tells the portal, and the website shows "Opened on Display 1".

The portal draws the words into the picture, so emoji, accents and long lines don't
depend on the TV's fonts. This needs a font with emoji in the portal image. If the
text can't fit at a readable size, the website says so before sending.

### TV to website

1. The TV saves each pen line as color, width and points, and draws it as you go.
   Undo removes the last line.
2. Send posts those lines (8 KB at most). The portal draws a smooth PNG from them.
3. While drawing, the lines borrow the memory that normally holds the next photo.
   The slideshow is paused then, so this costs no extra memory.
4. If Wi-Fi is down, one unsent drawing is kept in flash and retried. Each send has an
   ID, so a retry can't create a duplicate.

No typing on the TV: keys on a 2.8 inch screen would be tiny. Quick replies and
drawing cover it, and the website is there for typing.

### Clock, weather, sound and brightness

- The TV already sets its clock from the internet for secure connections. The portal
  sends each TV its local time offset, so daylight saving changes take care of themselves.
- The portal fetches weather for both homes every 30 minutes from Open-Meteo, which is
  free for non-commercial use, needs no key and requires a credit line. The TV gets a few
  words of text and draws the screen itself, so the clock keeps ticking offline.
- Locations are rounded, sit only in the private settings, and are sent to Open-Meteo.
- If the last weather is over three hours old, the TV hides it instead of showing it.
- Brightness has five steps and is saved on the TV. The lowest step stays readable.
- The chime is stored in the firmware and plays at low volume through GPIO26 only. It
  waits until no secure connection is open. Details are in [the research](IDEAS.md).

### Portal changes

Messages go in SQLite, which comes with Python. It suits per-TV read state better than
the JSON catalogue. Photos stay as they are.

- `messages`: id, sender, kind, text, image name, created time.
- `deliveries`: message id, recipient, delivered time, read time.
- Everything goes in `/data/.messages/`. The existing NGINX rule refuses any path
  starting with a dot, so private messages can't leak through `/images/`.

| Route | Use |
| --- | --- |
| `GET /admin/messages` | The page |
| `POST /admin/messages` | Send words, a drawing or a picture |
| `POST /admin/messages/<id>/delete` | Delete everywhere |
| `GET /admin/messages/<id>.png` | Show the card on the website |
| `GET /device/messages?before=<id>` | Three inbox rows, as short text |
| `GET /device/messages/<id>/frame` | Full message in the current frame format, with its hash |
| `POST /device/messages/<id>/read` | Mark read by this TV |
| `POST /device/messages` | Send pen lines or a quick reply |
| `GET /device/messages/<id>/strokes` | Pen lines for replay, when the message has them |
| `GET /device/replies` | The quick replies, with an ID for each. The TV sends the ID back |
| `GET /device/clock` | Time offset and both homes' weather, as short text |

A TV can only open messages sent to it. The server takes the sender from the TV's own
login, never from the message. Website sends keep the existing CSRF check.

### Firmware changes

- `touch.cpp`: reads presses, and a four-corner calibration saved on the TV.
- `ui.cpp`: menu, inbox, message, reply and drawing screens. It runs in the main loop,
  so touch still responds while the network is busy.
- `sound.cpp`: the chime, and the on/off setting.
- `messages.cpp`: message requests, run by the existing network worker.
- One photo is kept ready, so the first swipe is quick. More swipes in a row wait for a
  download, with static on screen. A memory card would fix that later.
- The menu keeps one connection open, so the next page doesn't need a new handshake.
- The storage area has room for a third saved picture (0x27000 bytes) and leaves
  0xB000 bytes for an unsent drawing. The partition map stays the same, which matters
  because a wireless update can't change it.

## Build order

It ships as one update. It is still built and checked in steps, each on its own branch,
so a fault is easy to find. Nothing goes live until step 6.

| Step | Work | Done when |
| --- | --- | --- |
| 1. Touch and beep test | On the Home TV: calibrate, draw dots under your finger, change brightness, play a beep if a speaker is fitted | A press lands within 10 pixels in all four corners and the center, and photos still load for an hour |
| 2. Website | Messages page, drawing pad, history, clock and weather data, sign-in guess limit | Portal tests pass and it works on a phone and a computer in preview |
| 3. Home screen | Four cards, swiping, channels, clock and weather, brightness, sound button | Every button works and the clock is right for both homes |
| 4. Reading on the TV | Envelope, chime, inbox, message screen, replay, read receipts | A website message arrives, opens and shows as read; memory stays steady overnight |
| 5. Sending from the TV | Drawing, stamps, quick replies, retry after an outage | A drawing arrives once, including after Wi-Fi is cut during sending |
| 6. Release | Website first, then the Home TV by USB, then the Away TV by wireless update | The Home TV has survived a good and a deliberately bad wireless update before the Away TV is touched |

Steps 1 and 2 don't depend on each other. Testing steps 3 to 5 needs a private test copy
of the website, because the live one won't have the new pages yet.

The TV steps need the computer with PlatformIO, the private settings and a USB cable to
the Home TV. Going live needs a server backup first and approval each time.

## Things the request didn't mention

Build with the first version:

- Choose one TV or both, and see waiting, delivered and opened for each.
- Quick replies, edited on the website.
- Undo, and keeping an unfinished drawing if the menu times out.
- A name on website messages. It is picked once per browser and is not proof of who
  sent it, because everyone shares one password.
- Delete, with a warning that it removes the message from both TVs.
- An **Add to pictures** button that puts a good drawing in the slideshow.
- Message backups, included with the photo backup.

Good later additions:

- Schedule a message, such as for a birthday morning.
- A phone alert when a TV sends something.
- Separate logins, if knowing exactly who sent something matters.

Left out: live two-way drawing. The connection is too slow for it to feel good.

## Decided by Brian, 2026-12-26

- **Page design:** A, Draw on the television. **Notice:** the envelope.
- **One update** with everything above.
- **Clock and weather** is a fourth card on the home screen.
- **Brightness is manual only.** No schedule and no night mode.
- **Left out of this update:** hearts, countdown cards, voice notes, daily doodle.

Taken from the recommendations, with no objection raised:

- **Touch library:** `XPT2046_Bitbang_Slim`, pinned to one version.
- **Extra hardware waits:** memory card, real knob, microphone and games.

## Not checked

- Touch on the real TVs, and that both have the same touch chip.
- Speed of opening messages, memory use with the new screens, and finger drawing feel.
- The live server. The figures above come from this repo's notes.
