# Mini TV photo portal

This Flask application stores an ordered photo catalogue, prepares 320 × 240
RGB565 frames for Mini TV devices, accepts authenticated device check-ins, and
serves signed firmware releases through an NGINX reverse proxy.

Personal photos and credentials belong in deployment storage, not in this source
directory or its Git history.

## Configuration

Copy `portal.env.example` to a private deployment location named `portal.env`.
Fill in the two secret values and optionally change the branding, clock and weather fields. The
`.gitignore` rule for `*.env` prevents the resulting file from being committed.

Generate values rather than inventing short secrets:

```powershell
# Random Flask session key
python -c "import secrets; print(secrets.token_hex(32))"

# Password hash for the website login
python -c "from werkzeug.security import generate_password_hash; print(generate_password_hash(input('Password: ')))"
```

Do not paste the resulting values into source code, screenshots, issues, or
commits.

## Run locally

Create a Python virtual environment, install `requirements.txt`, set the required
environment variables from your private configuration, and run Flask or Gunicorn.
The included `preview.py` creates temporary sample images and serves a loopback-only
design preview at `http://127.0.0.1:8765/admin/`.

## Messages

The Messages page sends words, a drawing, a picture, or all three on one card. Messages,
quick replies, weather and sign-in guesses are in `/data/.messages/messages.db` (SQLite),
with one PNG per card beside it. NGINX refuses paths that start with a dot, so the photo
route can't serve them. Include this folder in the photo backup, and stop the portal while
copying it so the database and cards match.

- `cards.py` draws the cards, `store.py` holds the database, `weather.py` does the clock and
  weather. [DEVICE_PROTOCOL.md](DEVICE_PROTOCOL.md) lists the TV routes.
- The image installs Liberation Serif for letters and Noto Color Emoji. Without `libfribidi0`
  in the image, joined emoji fall back to their parts: no skin tones, and flags as letters.
- Names on messages aren't proof of who sent them, because everyone shares one password.
- Everyone who can sign in sees every message, including those between the TVs.

**Sign-in limit.** Ten wrong passwords within 15 minutes block all new sign-ins until the
oldest one is 15 minutes old. It counts everyone together, because the visitor addresses
reaching the portal can't be trusted. A stranger could therefore block new sign-ins for a
while; browsers already signed in aren't affected.

**Weather.** Set a time zone and location for each TV in the private `portal.env`. The portal
rounds the location to one decimal place (about 11 km) and asks
[Open-Meteo](https://open-meteo.com/) every 30 minutes. It is free for non-commercial use.
Leave the locations blank to send nothing.

**NGINX.** `nginx-default.conf` lets the TVs POST to `/device/messages` (8 KB) and
`/device/messages/<id>/read`. Install it with the new portal, or TVs can't send or mark read.

## Production outline

1. Build the included Dockerfile.
2. Mount persistent photo storage at `/data`.
3. Mount private firmware releases at `/firmware` as read-only.
4. Load the private environment file into the container.
5. Put the container behind the provided NGINX configuration and HTTPS.
6. Create Basic Auth users matching the configured firmware device identities.
7. Keep the Flask container private to the container network; do not publish port
   8000 directly.

The NGINX configuration overwrites `X-Mini-TV-User` with the authenticated user
before proxying a device request. Do not expose the Flask device routes directly,
because they trust that verified identity header.

## Tests

From the repository root, with the dependencies installed:

```powershell
python -m unittest discover -s homelab/portal -p "test_*.py"
node --check homelab/portal/static/portal.js
node --check homelab/portal/static/messages.js
```

Tests cover authentication, CSRF protection, uploads, catalogue persistence,
ordering, deletion, device status, frame delivery, messages, the clock and weather, the
sign-in limit, and several processes using the database at once.
