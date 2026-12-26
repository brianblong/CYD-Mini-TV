# Device protocol v1

HTTPS only through NGINX Basic Auth. The portal's TCP port must stay private.
NGINX replaces `X-Mini-TV-User` with the authenticated account, clears upstream
Authorization, and the app accepts only `tv-local` or `tv-remote` with
`DEVICE_HEARTBEATS_ENABLED=true`.

- `POST /device/heartbeat`: updates server-side last-seen time; intended every 30 s.
- `GET /device/next?after=<32 lowercase hex id>`: returns the next catalogue picture,
  wrapping to the first. Unknown/deleted/absent cursor starts at the first picture.
  HTTP 204 means empty catalogue or the cursor already names the sole picture.
  HTTP 200 is exactly 153600 bytes of row-major, big-endian RGB565, 320 by 240.
  `X-Photo-ID` supplies the cursor, `X-Frame-SHA256` supplies the lowercase SHA-256
  digest. Clients validate the complete buffer before displaying it. The response
  is generated from stored PNGs, so no public-storage migration is needed.
- `GET /device/firmware/manifest.txt`: reads only the authenticated device's folder
  below FIRMWARE_DIR (default `/firmware`). Missing release returns 404 normally.
- `GET /device/firmware/<64 lowercase hex SHA256>.bin`: same per-device restriction.
  This mount belongs outside the NGINX public directory; binaries contain credentials.

Signed manifest is ASCII with LF line endings, including a final LF:

```text
MINITV1
tv-remote
cyd-st7789-4m-v1
10001
<decimal image length>
<lowercase SHA256 hex>
<DER ECDSA signature as lowercase hex>
```

The signature uses P-256 / SHA-256 over the first six lines, including their LFs.
The seventh line is excluded. The authenticated device, hardware/layout identifier,
increasing release number, size and digest are therefore bound by the signature.
The image itself is verified against that digest before activating its OTA slot.
HTTP redirects are disabled. Digest-named images are immutable; publish manifest
last via atomic rename. Signing keys never belong on the server.

## Messages, clock and weather

These are additions to v1. Firmware 1.0.2 ignores them and keeps working unchanged.

`GET /device/next` adds two headers, on both 200 and 204:

- `X-Unread-Count`: unread messages for this TV.
- `X-Unread-ID`: the newest unread message's ID, or `0` when there are none.

Message IDs are increasing decimal numbers and are never reused, so a TV can keep a
downloaded card by ID. If a message is deleted, its routes return 404; drop the saved copy.
A TV can only open messages sent to it. Anything else is also 404.

Text answers are ASCII lines ending in LF, with tab-separated fields and no tabs inside a
field. Accents are simplified and emoji dropped, because the TV's own font draws them. The
card itself has the full text. Read fields by position and ignore extra ones.

| Route | Answer |
| --- | --- |
| `GET /device/messages?before=<id>` | First line: `total`, `unread`. Then up to three rows, newest first: `id`, `unread` (1/0), `replay` (1/0), `kind` (`words`, `drawing`, `picture`, `reply`), `time`, `from` (14 characters at most), `summary` (40 at most). For the next page, send the last ID as `before`. |
| `GET /device/messages/<id>/frame` | The card, in the same 153,600 byte format as a photo, with `X-Frame-SHA256`. Also `X-Message-ID`, `X-Message-Sender` (`website`, `tv-local` or `tv-remote`, for replies), `X-Message-From` (the name to show) and `X-Message-Replay` (1/0). The website shows "Delivered" after this. |
| `POST /device/messages/<id>/read` | 204, also when repeated. The website shows "Opened". |
| `GET /device/messages/<id>/strokes` | Pen lines for replay, or 404 when there are none. |
| `POST /device/messages?to=<who>&send_id=<32 lowercase hex>` | Send a drawing. The body is pen lines, 8,192 bytes at most. |
| `POST /device/messages?to=<who>&send_id=<hex>&reply=<reply id>` | Send a quick reply. The body is empty. |
| `GET /device/replies` | One to four rows: `reply id`, `phrase` (18 characters at most). |
| `GET /device/clock` | See below. |

### Sending

- `to` is `website`, the other TV's ID, or both joined by a comma.
- Make a new random `send_id` for each message and keep it for every retry. The answer is
  the message ID: 201 the first time, 200 for a repeat. Even a deleted message isn't recreated.
- Keep and retry an unsent message after a network error, 408, 429 or 5xx. Other 4xx answers
  mean it will never be accepted.
- Set `Content-Length`. NGINX and the portal both refuse more than 8,192 bytes with 413.

### Quick replies

Fetch `/device/replies` when the person opens Messages, over the connection already open, and
save the last list for use offline. Editing a phrase on the website gives it a new ID. Old IDs
keep their old words, so a TV with an old list always sends the words it showed.

### Pen lines

Records follow each other with no header. Numbers are big-endian. A drawing from the website
can be up to 32 KB, so read a replay as a stream and draw each record as it arrives.

| Bytes | Line | Stamp |
| --- | --- | --- |
| 1 | Color number, 0-7 | `0x80` |
| 1 | Width in pixels, 1-24, with round ends | Stamp number, 0-5 |
| 2 | Number of points, at least 1 | Always 1 |
| 3 per point | x (2 bytes, 0-319), then y (1 byte, 0-239) | Center |

- Colors: 0 black `#382c21`, 1 rust `#ac451c`, 2 gold `#d49a2a`, 3 olive `#61613a`,
  4 blue `#2f6f8f`, 5 pink `#c9607c`, 6 white `#ffffff`, 7 eraser. The paper is `#fff7df`.
- The eraser removes earlier lines. On a plain card, draw it in the paper color.
- Stamps: 0 heart, 1 star, 2 flower, 3 smile, 4 sun, 5 note. Each is 40 pixels square in its
  own colors, drawn from the shapes in `docs/messaging/mockups/tv.html`.
- The portal rounds gentle bends when it draws the card. The TV can join points with straight
  lines. Send points a few pixels apart to save space.
- Lines don't include the card's words or picture. After a replay, show the frame again.

### Clock and weather

```text
offset	-18000
weather	Display 1	41	rain	1893456000
weather	Display 2	58	clear	1893456000
credit	Weather data by Open-Meteo.com
```

- `offset`: seconds to add to UTC for this TV. Fetch again at least hourly, so daylight saving
  changes arrive. The line is missing when no time zone is set.
- `weather`: name, whole degrees, words (may be empty) and when it was fetched, in UTC seconds.
  Hide it three hours after that time. The portal leaves out old readings too.
- `credit`: show this wherever the weather is shown. Open-Meteo's license requires it.
