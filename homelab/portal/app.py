import base64
import hmac
import hashlib
from array import array
import sys
import io
import json
import os
import re
import secrets
import sqlite3
import tempfile
import threading
import time
import warnings
from contextlib import contextmanager
from datetime import datetime, timezone
from pathlib import Path

from flask import Flask, abort, flash, jsonify, redirect, render_template, request, send_file, session, url_for
from PIL import Image, ImageChops, ImageOps, UnidentifiedImageError
from werkzeug.security import check_password_hash

import cards
import store
import weather

DATA_DIR = Path(os.environ.get("DATA_DIR", "/data"))
SITE_TITLE = os.environ.get("SITE_TITLE", "Mini TV")
SITE_TAGLINE = os.environ.get("SITE_TAGLINE", "Your photos. Your picture show.")
MAX_UPLOAD_BYTES = 20 * 1024 * 1024
LACE_BACKGROUND = Path(__file__).resolve().parent / "static" / "chantilly-black.png"
# Kept only so restyle-portraits can recognize portraits saved with the old lace.
OLD_LACE_BACKGROUND = LACE_BACKGROUND.with_name("chantilly-scrolls.png")
DEVICE_NAMES = {
    "tv-local": os.environ.get("LOCAL_DEVICE_NAME", "Display 1"),
    "tv-remote": os.environ.get("REMOTE_DEVICE_NAME", "Display 2"),
}
ONLINE_SECONDS = 90
WEBSITE = store.WEBSITE
MAX_WRONG_GUESSES = 10
GUESS_WINDOW_SECONDS = 15 * 60
# The TV holds a whole drawing in memory before sending. It reads replays as a stream.
MAX_DEVICE_SEND_BYTES = 8 * 1024
MAX_WEBSITE_STROKE_BYTES = 32 * 1024
MAX_REPLIES = 4
MAX_REPLY_LENGTH = 18
MESSAGE_ID = "<int(max=9007199254740991):message_id>"
SEND_ID = re.compile("[0-9a-f]{32}")
Image.MAX_IMAGE_PIXELS = 24_000_000
app = Flask(__name__, static_url_path="/admin/static")
app.config.update(MAX_CONTENT_LENGTH=MAX_UPLOAD_BYTES,
                  SECRET_KEY=os.environ["PORTAL_SECRET_KEY"],
                  SESSION_COOKIE_HTTPONLY=True, SESSION_COOKIE_SAMESITE="Strict",
                  SESSION_COOKIE_SECURE=True)
_lock = threading.Lock()


@contextmanager
def catalogue_lock():
    """Serialize all catalogue changes across Gunicorn workers and threads."""
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    with _lock, (DATA_DIR / ".catalogue.lock").open("a+b") as lock:
        if os.name == "nt":
            import msvcrt
            lock.seek(0)
            if not lock.read(1):
                lock.write(b"0")
                lock.flush()
            lock.seek(0)
            msvcrt.locking(lock.fileno(), msvcrt.LK_LOCK, 1)
        else:
            import fcntl
            fcntl.flock(lock, fcntl.LOCK_EX)
        try:
            yield
        finally:
            if os.name == "nt":
                lock.seek(0)
                msvcrt.locking(lock.fileno(), msvcrt.LK_UNLCK, 1)
            else:
                fcntl.flock(lock, fcntl.LOCK_UN)


def atomic_write(path, data):
    with tempfile.NamedTemporaryFile(dir=DATA_DIR, prefix=".pending-", delete=False) as tmp:
        temporary = Path(tmp.name)
        try:
            tmp.write(data)
            tmp.flush()
            os.fsync(tmp.fileno())
        except BaseException:
            temporary.unlink(missing_ok=True)
            raise
    try:
        os.chmod(temporary, 0o644)
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def save_catalogue(catalogue):
    catalogue["revision"] = secrets.token_hex(12)
    atomic_write(DATA_DIR / "playlist.json", json.dumps(catalogue).encode())
    # Retain the original image URL for existing clients during the firmware upgrade.
    if catalogue["photos"]:
        first = catalogue["photos"][0]["id"]
        atomic_write(DATA_DIR / "current.png", (DATA_DIR / f"{first}.png").read_bytes())
    else:
        (DATA_DIR / "current.png").unlink(missing_ok=True)


def read_catalogue():
    """Call with catalogue_lock held. Import the old single image exactly once."""
    path = DATA_DIR / "playlist.json"
    if path.exists():
        return json.loads(path.read_text())
    catalogue = {"version": 1, "interval_ms": 5000, "photos": []}
    old = DATA_DIR / "current.png"
    if old.exists():
        photo_id = secrets.token_hex(16)
        atomic_write(DATA_DIR / f"{photo_id}.png", old.read_bytes())
        catalogue["photos"].append({"id": photo_id, "name": "Our first picture",
                                     "url": f"/images/{photo_id}.png"})
    save_catalogue(catalogue)
    return catalogue


def csrf_token():
    if "csrf" not in session:
        session["csrf"] = secrets.token_urlsafe(32)
    return session["csrf"]


def authenticated():
    return session.get("authenticated") is True


@app.before_request
def protect_admin():
    if request.path.startswith("/admin/") and request.endpoint != "static":
        if request.endpoint not in {"index", "login"} and not authenticated():
            return redirect(url_for("index"))
        if request.method == "POST":
            supplied = request.form.get("csrf", "")
            expected = session.get("csrf", "")
            if not (supplied and expected and hmac.compare_digest(supplied, expected)):
                abort(400, "Your session changed. Reload the page and try again.")


@app.before_request
def start_weather():
    if not app.config["TESTING"] and not app.config.get("PREVIEW_MODE"):
        weather.start(DATA_DIR)


@app.after_request
def private_responses(response):
    if request.path.startswith("/admin/") and request.endpoint != "static":
        response.headers["Cache-Control"] = "no-store"
    response.headers["X-Content-Type-Options"] = "nosniff"
    response.headers["X-Frame-Options"] = "DENY"
    return response


def unread_for(recipient):
    """A message fault must never stop the slideshow, so report nothing unread instead."""
    try:
        return store.unread(DATA_DIR, recipient)
    except (sqlite3.Error, OSError):
        app.logger.exception("Could not read messages")
        return 0, 0


def page(view="home", **details):
    catalogue = {"photos": [], "revision": "", "interval_ms": 5000}
    if authenticated():
        with catalogue_lock():
            catalogue = read_catalogue()
    return render_template("portal.html", logged_in=authenticated(), view=view,
                           site_title=SITE_TITLE, site_tagline=SITE_TAGLINE,
                           catalogue=catalogue, csrf=csrf_token(), devices=device_status() if authenticated() else [],
                           preview_mode=app.config.get("PREVIEW_MODE", False),
                           new_messages=unread_for(WEBSITE)[0] if authenticated() else 0, **details)


@app.get("/admin/")
def index():
    return page()


@app.get("/admin/catalogue")
def catalogue_page():
    return page("catalogue")


@app.post("/admin/login")
def login():
    guess, wait = store.start_guess(DATA_DIR, MAX_WRONG_GUESSES, GUESS_WINDOW_SECONDS)
    if guess is None:
        minutes = int(wait // 60) + 1
        flash(f"Too many wrong passwords. Try again in {minutes} minute{'s' if minutes > 1 else ''}.")
        return redirect(url_for("index"))
    try:
        valid = check_password_hash(os.environ["ADMIN_PASSWORD_HASH"], request.form.get("password", ""))
    except (ValueError, KeyError):
        store.forgive_guess(DATA_DIR, guess)
        app.logger.error("Portal password hash is missing or malformed")
        flash("Sign-in needs a server configuration fix. Please contact the administrator.")
        return redirect(url_for("index"))
    if valid:
        store.forgive_guess(DATA_DIR, guess)
        session.clear()
        session["authenticated"] = True
        csrf_token()
    else:
        flash("That password did not work. Try again.")
    return redirect(url_for("index"))


@app.post("/admin/logout")
def logout():
    session.clear()
    return redirect(url_for("index"))


@app.get("/admin/playlist")
def playlist():
    with catalogue_lock():
        return jsonify(read_catalogue())


def device_status():
    with catalogue_lock():
        path = DATA_DIR / ".devices.json"
        seen = json.loads(path.read_text()) if path.exists() else {}
    now = time.time()
    return [{"id": device_id, "name": name, "last_seen": seen.get(device_id),
             "online": device_id in seen and 0 <= now - seen[device_id] < ONLINE_SECONDS}
            for device_id, name in DEVICE_NAMES.items()]


@app.get("/admin/devices")
def devices():
    return jsonify(devices=device_status())


@app.post("/device/heartbeat")
def heartbeat():
    # Only enable after NGINX Basic Auth and the overriding identity header are configured.
    # The portal port must stay private to the Compose network (no host port mapping).
    if os.environ.get("DEVICE_HEARTBEATS_ENABLED") != "true":
        abort(503)
    device_id = request.headers.get("X-Mini-TV-User", "")
    if device_id not in DEVICE_NAMES:
        abort(403)
    with catalogue_lock():
        path = DATA_DIR / ".devices.json"
        seen = json.loads(path.read_text()) if path.exists() else {}
        seen[device_id] = time.time()
        atomic_write(path, json.dumps(seen).encode())
    return jsonify(status="ok", heartbeat_interval_seconds=30)


@app.get("/admin/photos/<photo_id>.png")
def photo(photo_id):
    if not re.fullmatch(r"[0-9a-f]{32}", photo_id):
        abort(404)
    try:
        return send_file(DATA_DIR / f"{photo_id}.png", mimetype="image/png")
    except FileNotFoundError:
        abort(404)


@app.get("/admin/current.png")
def current_image():
    if not (DATA_DIR / "current.png").exists():
        abort(404)
    return send_file(DATA_DIR / "current.png", mimetype="image/png")


def process_image(uploaded):
    raw = uploaded.read(MAX_UPLOAD_BYTES + 1)
    if len(raw) > MAX_UPLOAD_BYTES:
        raise ValueError("Choose a picture smaller than 20 MB.")
    with warnings.catch_warnings():
        warnings.simplefilter("error", Image.DecompressionBombWarning)
        with Image.open(io.BytesIO(raw)) as source:
            # Phones may store a primary JPEG with extra depth/HDR frames. Pillow
            # identifies that JPEG-family container as MPO.
            if source.format not in {"JPEG", "MPO", "PNG", "WEBP"}:
                detected = source.format or "unknown"
                raise ValueError(f"This file is internally {detected}, not JPG, PNG, or WebP.")
            source.verify()
    with Image.open(io.BytesIO(raw)) as source:
        oriented = ImageOps.exif_transpose(source)
        fitted = ImageOps.contain(oriented.convert("RGBA"), (320, 240), Image.Resampling.LANCZOS)
        canvas = Image.new("RGB", (320, 240), "black")
        left = (320 - fitted.width) // 2
        if oriented.height > oriented.width and fitted.height == 240:
            add_lace_sides(canvas, left, left + fitted.width)
        canvas.paste(fitted, (left, (240 - fitted.height) // 2), fitted)
        buffer = io.BytesIO()
        canvas.save(buffer, "PNG", optimize=True)
        return buffer.getvalue()


def add_lace_sides(canvas, left, right):
    """Fill the space outside a portrait's edges, leaving its pixels alone."""
    with Image.open(LACE_BACKGROUND) as lace:
        for box in ((0, 0, left, 240), (right, 0, 320, 240)):
            if box[0] < box[2]:
                canvas.paste(lace.crop(box), box[:2])


def old_portrait_sides(image, old_lace):
    """Return a stored portrait's left and right edges if it has an old border."""
    if image.size != (320, 240):
        return None
    # A 240-wide black-bordered picture may be a square photo, which gets no lace.
    for background, widest in ((Image.new("RGB", (320, 240)), 239), (old_lace, 240)):
        bounds = ImageChops.difference(image, background).getbbox()
        if bounds is None:
            continue
        left, top, right, bottom = bounds
        width = right - left
        if top == 0 and bottom == 240 and width <= widest and left == (320 - width) // 2:
            return left, right
    return None


@app.cli.command("restyle-portraits")
def restyle_portraits():
    """Give portraits with black bars or the old brown lace the current lace."""
    updated = 0
    with Image.open(OLD_LACE_BACKGROUND) as stored:
        old_lace = stored.convert("RGB")
    with catalogue_lock():
        catalogue = read_catalogue()
        for entry in catalogue["photos"]:
            path = DATA_DIR / f"{entry['id']}.png"
            with Image.open(path) as stored:
                image = stored.convert("RGB")
            sides = old_portrait_sides(image, old_lace)
            if sides is None:
                continue
            add_lace_sides(image, *sides)
            output = io.BytesIO()
            image.save(output, "PNG", optimize=True)
            atomic_write(path, output.getvalue())
            updated += 1
        if updated:
            save_catalogue(catalogue)
        elif catalogue["photos"]:
            first = catalogue["photos"][0]["id"]
            atomic_write(DATA_DIR / "current.png", (DATA_DIR / f"{first}.png").read_bytes())
    print(f"Updated {updated} stored portrait(s).")


@app.post("/admin/upload")
def upload():
    wants_json = request.accept_mimetypes.best == "application/json"
    def failure(message, status=400):
        if wants_json:
            return jsonify(error=message), status
        flash(message)
        return redirect(url_for("catalogue_page"))
    if len(request.files.getlist("photo")) > 1:
        return failure("Enable JavaScript to upload multiple pictures, or choose one picture at a time.")
    uploaded = request.files.get("photo")
    if not uploaded or not uploaded.filename:
        return failure("Choose a picture first.")
    upload_id = request.form.get("upload_id", "")
    if upload_id and not re.fullmatch(r"[0-9a-f]{32}", upload_id):
        return failure("Invalid upload identifier. Choose the picture again.")
    try:
        data = process_image(uploaded)
    except (UnidentifiedImageError, OSError, ValueError, Image.DecompressionBombError, Image.DecompressionBombWarning):
        return failure("Use a JPG, PNG, or WebP under 20 MB and 24 megapixels.")
    with catalogue_lock():
        catalogue = read_catalogue()
        photo_id = upload_id or secrets.token_hex(16)
        # Retrying a request after a lost response must not add a duplicate picture.
        if upload_id and any(p["id"] == upload_id for p in catalogue["photos"]):
            return jsonify(status="ok", id=upload_id, duplicate=True)
        atomic_write(DATA_DIR / f"{photo_id}.png", data)
        name = uploaded.filename.replace("\\", "/").split("/")[-1][:160]
        catalogue["photos"].append({"id": photo_id, "name": name, "url": f"/images/{photo_id}.png"})
        save_catalogue(catalogue)
    if wants_json:
        return jsonify(status="ok", id=photo_id), 201
    flash("Picture added to our show.")
    return redirect(url_for("catalogue_page"))


def check_revision(catalogue):
    if request.form.get("revision") != catalogue["revision"]:
        flash("The catalogue changed in another window. Review the refreshed order and try again.")
        return False
    return True


@app.post("/admin/reorder")
def reorder():
    with catalogue_lock():
        catalogue = read_catalogue()
        if not check_revision(catalogue):
            return redirect(url_for("catalogue_page"))
        order = request.form.getlist("order")
        photos = {p["id"]: p for p in catalogue["photos"]}
        if len(order) != len(photos) or set(order) != set(photos):
            abort(400, "Invalid photo order")
        catalogue["photos"] = [photos[photo_id] for photo_id in order]
        save_catalogue(catalogue)
    flash("Slideshow order saved.")
    return redirect(url_for("catalogue_page"))


@app.post("/admin/delete/<photo_id>")
def delete(photo_id):
    with catalogue_lock():
        catalogue = read_catalogue()
        if not check_revision(catalogue):
            return redirect(url_for("catalogue_page"))
        if photo_id not in {p["id"] for p in catalogue["photos"]}:
            abort(404)
        catalogue["photos"] = [p for p in catalogue["photos"] if p["id"] != photo_id]
        save_catalogue(catalogue)
        (DATA_DIR / f"{photo_id}.png").unlink(missing_ok=True)
    flash("Picture deleted from our show.")
    return redirect(url_for("catalogue_page"))


# Messages on the website

def sender_label(message):
    return DEVICE_NAMES.get(message["sender"]) or message["name"] or "Website"


def page_cursor():
    before = request.args.get("before", "")
    if before and not re.fullmatch(r"[0-9]{1,15}", before):
        abort(400)
    return int(before) if before else None


def messages_view(**details):
    before = page_cursor()
    messages, older = store.history(DATA_DIR, before)
    with catalogue_lock():
        saved = {photo["id"] for photo in read_catalogue()["photos"]}
    for message in messages:
        message["from"] = sender_label(message)
        message["to"] = " and ".join(DEVICE_NAMES.get(d["recipient"], "the website") for d in message["deliveries"])
        message["new"] = any(d["recipient"] == WEBSITE and not d["read"] for d in message["deliveries"])
        message["saved"] = message["image"] in saved
        message["iso"] = datetime.fromtimestamp(message["created"], timezone.utc).isoformat(timespec="seconds")
    current = store.weather(DATA_DIR, weather.MAX_AGE_SECONDS)
    return page("messages", messages=messages, older=older, before=before,
                quick_replies=[reply["text"] for reply in store.quick_replies(DATA_DIR)],
                weather=[(name, current.get(home)) for home, name in DEVICE_NAMES.items()] if current else [],
                weather_credit=weather.CREDIT, max_text=cards.MAX_TEXT, device_names=DEVICE_NAMES,
                inks=[(name, color and "#%02x%02x%02x" % color) for name, color in zip(cards.INK_NAMES, cards.INKS)],
                max_stroke_bytes=MAX_WEBSITE_STROKE_BYTES, **details)


@app.get("/admin/messages")
def messages_page():
    return messages_view()


def answer(message, status=200, **details):
    """Reply with JSON to the page's script, or with a notice to a plain form."""
    if request.accept_mimetypes.best == "application/json":
        return jsonify(**{"error" if status >= 400 else "message": message}, **details), status
    flash(message)
    return redirect(url_for("messages_page"))


@app.post("/admin/messages/words")
def preview_words():
    """Draw the words exactly as the card will show them, or say why they can't fit."""
    text = cards.clean_text(request.form.get("text", ""))
    try:
        layer = cards.words_layer(text, alone=request.form.get("alone") == "1") if text else None
    except cards.CardError as error:
        return jsonify(error=str(error)), 422
    return jsonify(image="data:image/png;base64," + base64.b64encode(cards.as_png(layer)).decode() if layer else None)


@app.post("/admin/messages")
def send_message():
    name = " ".join(cards.clean_text(request.form.get("name", "")).split())
    if not name or len(name) > 24:
        return answer("Enter your name first, up to 24 characters.", 400)
    recipients = {"both": list(DEVICE_NAMES)}.get(request.form.get("to"), [request.form.get("to")])
    if not set(recipients) <= set(DEVICE_NAMES):
        return answer("Choose which TV to send to.", 400)
    send_id = request.form.get("send_id") or secrets.token_hex(16)
    if not SEND_ID.fullmatch(send_id):
        return answer("Reload the page and try again.", 400)
    text = cards.clean_text(request.form.get("text", ""))
    drawing, uploaded = request.files.get("strokes"), request.files.get("picture")
    strokes = drawing.read(MAX_WEBSITE_STROKE_BYTES + 1) if drawing else b""
    if len(strokes) > MAX_WEBSITE_STROKE_BYTES:
        return answer("That drawing has too many lines. Undo a few and try again.", 400)
    try:
        records = cards.read_strokes(strokes)
        picture = process_image(uploaded) if uploaded and uploaded.filename else None
        if not (text or picture or any(cards.INKS[ink] for _stamp, ink, _size, _points in records)):
            return answer("Add words, a drawing or a picture first.", 400)
        png = cards.make_card(text, records, picture)
    except cards.CardError as error:
        return answer(str(error), 400)
    except (UnidentifiedImageError, OSError, ValueError, Image.DecompressionBombError, Image.DecompressionBombWarning):
        return answer("Use a JPG, PNG, or WebP under 20 MB and 24 megapixels.", 400)
    message_id, _new = store.add_message(
        DATA_DIR, sender=WEBSITE, name=name, kind="picture" if picture else "drawing" if records else "words",
        text=text, png=png, strokes=strokes, recipients=recipients, send_id=send_id)
    names = " and ".join(DEVICE_NAMES[recipient] for recipient in recipients)
    return answer(f"Sent to {names}.", id=message_id)


@app.post(f"/admin/messages/{MESSAGE_ID}/delete")
def delete_message(message_id):
    if not store.delete_message(DATA_DIR, message_id):
        return answer("That message was already deleted.")
    return answer("Message deleted from the website and both TVs.")


@app.post("/admin/messages/seen")
def messages_seen():
    newest = request.form.get("newest", "")
    if not re.fullmatch(r"[0-9]{1,15}", newest):
        abort(400)
    store.mark_website_read(DATA_DIR, int(newest))
    return "", 204


def message_image(message):
    return store.folder(DATA_DIR) / f"{message['image']}.png"


@app.get(f"/admin/messages/{MESSAGE_ID}.png")
def message_card(message_id):
    message = store.message(DATA_DIR, message_id)
    if message is None:
        abort(404)
    return send_file(message_image(message), mimetype="image/png")


@app.post(f"/admin/messages/{MESSAGE_ID}/keep")
def keep_message(message_id):
    """Copy a card into the slideshow. Deleting the message later leaves the picture."""
    message = store.message(DATA_DIR, message_id)
    if message is None:
        return answer("That message was deleted.", 404)
    data = message_image(message).read_bytes()
    with catalogue_lock():
        catalogue = read_catalogue()
        photo_id = message["image"]  # Reusing this ID makes a second press harmless.
        if any(photo["id"] == photo_id for photo in catalogue["photos"]):
            return answer("That card is already in your pictures.")
        atomic_write(DATA_DIR / f"{photo_id}.png", data)
        catalogue["photos"].append({"id": photo_id, "name": f"Message from {sender_label(message)}",
                                     "url": f"/images/{photo_id}.png"})
        save_catalogue(catalogue)
    return answer("Added to your pictures.")


@app.post("/admin/messages/replies")
def save_replies():
    replies = [" ".join(cards.clean_text(text).split()) for text in request.form.getlist("reply")]
    replies = list(dict.fromkeys(text for text in replies if text))
    if not 1 <= len(replies) <= MAX_REPLIES:
        return answer(f"Keep between 1 and {MAX_REPLIES} quick replies.", 400)
    for text in replies:
        if len(text) > MAX_REPLY_LENGTH:
            return answer(f"Keep each quick reply to {MAX_REPLY_LENGTH} characters.", 400)
        # The TV's own font draws the buttons, and it has no emoji.
        if not cards.plain_text(text, MAX_REPLY_LENGTH):
            return answer(f"“{text}” needs some plain letters, so the TV can label its button.", 400)
        try:
            cards.words_layer(text, alone=True)
        except cards.CardError as error:
            return answer(str(error), 400)
    store.save_quick_replies(DATA_DIR, replies)
    return answer("Quick replies saved.")


@app.get("/health")
def health():
    return {"status": "ok"}


def device_identity():
    # Only the private Docker network may reach this app; NGINX replaces this header.
    if os.environ.get("DEVICE_HEARTBEATS_ENABLED", "").lower() != "true":
        abort(503)
    identity = request.headers.get("X-Mini-TV-User", "")
    if identity not in DEVICE_NAMES:
        abort(403)
    return identity


def frame_response(path, headers):
    """Send a stored picture as exactly 153,600 bytes of big-endian RGB565."""
    with Image.open(path) as image:
        image = ImageOps.pad(image.convert("RGB"), (320, 240), color="black")
        pixels = array("H", (((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
                             for r, g, b in image.getdata()))
    if sys.byteorder == "little":
        pixels.byteswap()
    data = pixels.tobytes()
    return app.response_class(data, mimetype="application/octet-stream", headers={
        "Cache-Control": "no-store", "X-Frame-SHA256": hashlib.sha256(data).hexdigest(), **headers})


@app.get("/device/next")
def device_next():
    identity = device_identity()
    after = request.args.get("after", "")
    if after and not re.fullmatch(r"[0-9a-f]{32}", after):
        abort(400)
    count, newest = unread_for(identity)
    unread = {"X-Unread-Count": str(count), "X-Unread-ID": str(newest)}
    with catalogue_lock():
        catalogue = read_catalogue()
        photos = catalogue["photos"]
        if not photos:
            return "", 204, unread
        ids = [photo["id"] for photo in photos]
        index = (ids.index(after) + 1) % len(ids) if after in ids else 0
        photo_id = ids[index]
        # Avoid retransmitting the sole unchanged image on every poll.
        if len(ids) == 1 and photo_id == after:
            return "", 204, unread
        return frame_response(DATA_DIR / f"{photo_id}.png", {"X-Photo-ID": photo_id, **unread})


# Messages on the TVs. The sender and reader always come from the verified identity.

def text_response(lines, status=200):
    return app.response_class("".join(f"{line}\n" for line in lines), status, mimetype="text/plain",
                              headers={"Cache-Control": "no-store"})


def short_time(timestamp, device):
    local = weather.zone(device) or timezone.utc
    then, now = (datetime.fromtimestamp(value, local) for value in (timestamp, time.time()))
    if then.date() == now.date():
        return f"{then.hour % 12 or 12}:{then.minute:02d}"
    if (now.date() - then.date()).days < 7:
        return f"{then:%a}"
    return f"{then:%b} {then.day}"


def device_message(message_id):
    identity = device_identity()
    message = store.message(DATA_DIR, message_id, recipient=identity)
    if message is None:
        abort(404)
    return identity, message


@app.get("/device/messages")
def device_inbox():
    identity = device_identity()
    total, waiting, rows = store.inbox(DATA_DIR, identity, page_cursor())
    lines = [f"{total}\t{waiting}"]
    for row in rows:
        summary = cards.plain_text(row["text"], 40) or {"drawing": "Drawing", "picture": "Picture"}.get(row["kind"], "Message")
        lines.append("\t".join([str(row["id"]), str(row["unread"]), str(row["replay"]), row["kind"],
                                short_time(row["created"], identity),
                                cards.plain_text(sender_label(row), 14) or "Website", summary]))
    return text_response(lines)


@app.get(f"/device/messages/{MESSAGE_ID}/frame")
def device_message_frame(message_id):
    identity, message = device_message(message_id)
    try:
        response = frame_response(message_image(message), {
            "X-Message-ID": str(message_id), "X-Message-Sender": message["sender"],
            "X-Message-From": cards.plain_text(sender_label(message), 14) or "Website",
            "X-Message-Replay": "1" if message["strokes"] else "0"})
    except FileNotFoundError:  # Deleted between the lookup and the read.
        abort(404)
    store.mark_delivered(DATA_DIR, message_id, identity)
    return response


@app.get(f"/device/messages/{MESSAGE_ID}/strokes")
def device_message_strokes(message_id):
    _identity, message = device_message(message_id)
    if not message["strokes"]:
        abort(404)
    return app.response_class(message["strokes"], mimetype="application/octet-stream",
                              headers={"Cache-Control": "no-store"})


@app.post(f"/device/messages/{MESSAGE_ID}/read")
def device_message_read(message_id):
    if not store.mark_read(DATA_DIR, message_id, device_identity()):
        abort(404)
    return "", 204


@app.post("/device/messages")
def device_send():
    identity = device_identity()
    request.max_content_length = MAX_DEVICE_SEND_BYTES
    # Read before anything can treat the body as a form.
    strokes = request.get_data()
    send_id, reply_id = request.args.get("send_id", ""), request.args.get("reply", "")
    recipients = request.args.get("to", "").split(",")
    allowed = {WEBSITE, *DEVICE_NAMES} - {identity}
    if not SEND_ID.fullmatch(send_id) or not set(recipients) <= allowed or len(set(recipients)) != len(recipients):
        abort(400)
    if bool(reply_id) == bool(strokes) or (reply_id and not re.fullmatch(r"[0-9]{1,15}", reply_id)):
        abort(400)
    text = ""
    if reply_id:
        text = store.quick_reply(DATA_DIR, int(reply_id))
        if text is None:
            abort(404)
    try:
        png = cards.make_card(text, cards.read_strokes(strokes))
    except cards.CardError:
        abort(400)
    message_id, new = store.add_message(
        DATA_DIR, sender=identity, kind="reply" if reply_id else "drawing", text=text, png=png,
        strokes=strokes, recipients=recipients, send_id=send_id)
    return text_response([message_id], 201 if new else 200)


@app.get("/device/replies")
def device_replies():
    device_identity()
    return text_response(f"{reply['id']}\t{cards.plain_text(reply['text'], MAX_REPLY_LENGTH)}"
                         for reply in store.quick_replies(DATA_DIR))


@app.get("/device/clock")
def device_clock():
    identity = device_identity()
    offset = weather.offset_seconds(identity)
    lines = [] if offset is None else [f"offset\t{offset}"]
    current = store.weather(DATA_DIR, weather.MAX_AGE_SECONDS)
    for home, name in DEVICE_NAMES.items():
        if home in current:
            row = current[home]
            lines.append(f"weather\t{cards.plain_text(name, 14)}\t{row['temperature']}\t{row['words']}\t{int(row['fetched'])}")
    if current:
        lines.append(f"credit\t{weather.CREDIT}")
    return text_response(lines)


@app.get("/device/firmware/<name>")
def device_firmware(name):
    identity = device_identity()
    # Immutable, digest-named binaries prevent a publishing race with manifest reads.
    if name != "manifest.txt" and not re.fullmatch(r"[0-9a-f]{64}\.bin", name):
        abort(404)
    directory = Path(os.environ.get("FIRMWARE_DIR", "/firmware")) / identity
    path = directory / name
    if not path.is_file():
        abort(404)
    return send_file(path, mimetype="application/octet-stream", max_age=0)


@app.errorhandler(413)
def too_large(_error):
    if request.path.startswith("/device/"):
        return "Too large.\n", 413
    if request.accept_mimetypes.best == "application/json":
        return jsonify(error="Choose a picture smaller than 20 MB."), 413
    flash("Choose a picture smaller than 20 MB.")
    return redirect(url_for("index"))
