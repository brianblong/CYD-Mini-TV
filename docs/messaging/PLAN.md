# Messages and drawings: the plan

Status: proposed 2026-12-26. Nothing here is built yet.
Mockups: [website](mockups/website.html) and [TV screens](mockups/tv.html).

## What it does

- A new **Messages** page on the website sends words, a drawing, a picture, or all
  three on one card, to one TV or both.
- A TV showing pictures gets an envelope in the corner when it has an unread message.
- Tapping the TV opens a menu: Pictures, Messages, Draw.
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

A TV can only open messages sent to it. The server takes the sender from the TV's own
login, never from the message. Website sends keep the existing CSRF check.

### Firmware changes

- `touch.cpp`: reads presses, and a four-corner calibration saved on the TV.
- `ui.cpp`: menu, inbox, message, reply and drawing screens. It runs in the main loop,
  so touch still responds while the network is busy.
- `messages.cpp`: message requests, run by the existing network worker.
- The menu keeps one connection open, so the next page doesn't need a new handshake.
- The storage area has room for a third saved picture (0x27000 bytes) and leaves
  0xB000 bytes for an unsent drawing. The partition map stays the same, which matters
  because a wireless update can't change it.

## Build order

Each step is its own branch and is useful alone.

| Step | Work | Done when |
| --- | --- | --- |
| 1. Touch test | A test screen on the Home TV: calibrate, then draw dots under your finger | A press lands within 10 pixels in all four corners and the center, and photos still load for an hour |
| 2. Messages page | Storage, page, drawing pad, sending, history, sign-in guess limit | Portal tests pass and it works on a phone and a computer in preview |
| 3. Reading on the TV | Envelope, menu, inbox, message screen, read receipts | A website message arrives, opens and shows as read; memory stays steady overnight |
| 4. Sending from the TV | Drawing, quick replies, retry after an outage | A drawing arrives once, including after Wi-Fi is cut during sending |
| 5. Away TV | Prove wireless update and rollback on the Home TV, then update the Away TV | The Home TV survives a good update and a deliberately bad one |

Steps 1 and 2 don't depend on each other. If the touch test fails, step 2 and the
envelope part of 3 still work; messages would then show themselves on the TV.

Steps 1, 3, 4 and 5 need the computer with PlatformIO, the private settings and a USB
cable to the Home TV. Going live needs a server backup first and approval each time.

## Things the request didn't mention

Build with the first version:

- Choose one TV or both, and see waiting, delivered and opened for each.
- Quick replies, edited on the website.
- Undo, and keeping an unfinished drawing if the menu times out.
- A name on website messages. It is picked once per browser and is not proof of who
  sent it, because everyone shares one password.
- Delete, with a warning that it removes the message from both TVs.
- An **Add to pictures** button that puts a good drawing in the slideshow.
- Brightness buttons. A night schedule can follow.
- Message backups, included with the photo backup.

Good later additions:

- Schedule a message, such as for a birthday morning.
- Replay a drawing line by line, as if it were being drawn. Saved pen lines allow it.
- A phone alert when a TV sends something.
- Hearts or other one-tap reactions.
- Separate logins, if knowing exactly who sent something matters.

Left out: live two-way drawing. The connection is too slow for it to feel good.

## Choices for Brian

1. **Page design.** Recommended: A, Draw on the television.
2. **Notice.** Recommended: the envelope.
3. **Touch library.** Recommended: add `XPT2046_Touchscreen`, pinned to one version.
   The display library can't read this touch chip, because it's on separate wires.

## Not checked

- Touch on the real TVs, and that both have the same touch chip.
- Speed of opening messages, memory use with the new screens, and finger drawing feel.
- The live server. The figures above come from this repo's notes.
