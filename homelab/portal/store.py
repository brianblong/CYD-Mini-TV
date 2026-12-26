"""Messages, quick replies, sign-in guesses and weather, shared by all workers in SQLite."""
import os
import secrets
import sqlite3
import time
from contextlib import contextmanager

WEBSITE = "website"
FIRST_REPLIES = ["On my way", "Call me", "Love it!", "Good night"]
SCHEMA = """
CREATE TABLE messages (
    id INTEGER PRIMARY KEY AUTOINCREMENT, sender TEXT NOT NULL, name TEXT NOT NULL, kind TEXT NOT NULL,
    text TEXT NOT NULL, image TEXT NOT NULL, strokes BLOB, created REAL NOT NULL);
CREATE TABLE deliveries (
    message_id INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE, recipient TEXT NOT NULL,
    delivered REAL, read REAL, PRIMARY KEY (message_id, recipient));
CREATE INDEX deliveries_by_recipient ON deliveries (recipient, message_id);
CREATE TABLE sends (
    sender TEXT NOT NULL, send_id TEXT NOT NULL, message_id INTEGER NOT NULL, PRIMARY KEY (sender, send_id));
CREATE TABLE replies (id INTEGER PRIMARY KEY AUTOINCREMENT, position INTEGER, text TEXT NOT NULL);
CREATE TABLE guesses (id INTEGER PRIMARY KEY AUTOINCREMENT, at REAL NOT NULL);
CREATE TABLE weather (
    home TEXT PRIMARY KEY, temperature INTEGER, words TEXT, fetched REAL, next_try REAL NOT NULL DEFAULT 0)
"""


def folder(data_dir):
    # NGINX refuses paths that start with a dot, so /images/ can't serve this folder.
    path = data_dir / ".messages"
    path.mkdir(mode=0o700, parents=True, exist_ok=True)
    return path


@contextmanager
def database(data_dir, write=False):
    connection = sqlite3.connect(folder(data_dir) / "messages.db", timeout=10, isolation_level=None)
    connection.row_factory = sqlite3.Row
    try:
        connection.execute("PRAGMA foreign_keys = ON")
        if connection.execute("PRAGMA user_version").fetchone()[0] == 0:
            create_schema(connection)
        # IMMEDIATE takes the write lock up front, so a check and the write after it can't be split.
        connection.execute("BEGIN IMMEDIATE" if write else "BEGIN")
        try:
            yield connection
            connection.execute("COMMIT")
        except BaseException:
            connection.execute("ROLLBACK")
            raise
    finally:
        connection.close()


def create_schema(connection):
    connection.execute("BEGIN IMMEDIATE")
    try:
        # Another worker may have finished while this one waited for the lock.
        if connection.execute("PRAGMA user_version").fetchone()[0] == 0:
            for statement in SCHEMA.split(";"):
                connection.execute(statement)
            connection.executemany("INSERT INTO replies (position, text) VALUES (?, ?)", enumerate(FIRST_REPLIES))
            connection.execute("PRAGMA user_version = 1")
        connection.execute("COMMIT")
    except BaseException:
        connection.execute("ROLLBACK")
        raise


# Messages

def add_message(data_dir, *, sender, name="", kind, text="", png, strokes=None, recipients, send_id):
    """Save a message once per send ID. Returns (message ID, whether it is new)."""
    image = secrets.token_hex(16)
    path = folder(data_dir) / f"{image}.png"
    try:
        with database(data_dir, write=True) as db:
            sent = db.execute("SELECT message_id FROM sends WHERE sender = ? AND send_id = ?",
                              (sender, send_id)).fetchone()
            if sent:
                return sent["message_id"], False
            with path.open("xb") as file:
                file.write(png)
                file.flush()
                os.fsync(file.fileno())
            now = time.time()
            message_id = db.execute(
                "INSERT INTO messages (sender, name, kind, text, image, strokes, created) VALUES (?, ?, ?, ?, ?, ?, ?)",
                (sender, name, kind, text, image, strokes or None, now)).lastrowid
            # The website has a message as soon as it is saved.
            db.executemany("INSERT INTO deliveries (message_id, recipient, delivered) VALUES (?, ?, ?)",
                           [(message_id, recipient, now if recipient == WEBSITE else None) for recipient in recipients])
            # Kept after a delete, so a late retry can't bring the message back.
            db.execute("INSERT INTO sends (sender, send_id, message_id) VALUES (?, ?, ?)",
                       (sender, send_id, message_id))
    except BaseException:
        path.unlink(missing_ok=True)
        raise
    return message_id, True


def history(data_dir, before=None, limit=24):
    """Return newest-first messages with their deliveries, and whether older ones remain."""
    with database(data_dir) as db:
        rows = [dict(row) for row in db.execute(
            "SELECT id, sender, name, kind, text, image, created FROM messages"
            " WHERE ? IS NULL OR id < ? ORDER BY id DESC LIMIT ?", (before, before, limit + 1))]
        for row in rows:
            row["deliveries"] = [dict(delivery) for delivery in db.execute(
                "SELECT recipient, delivered, read FROM deliveries WHERE message_id = ? ORDER BY recipient", (row["id"],))]
    return rows[:limit], len(rows) > limit


def message(data_dir, message_id, recipient=None):
    """Return one message, or None. With a recipient, only if it was sent to them."""
    with database(data_dir) as db:
        return db.execute(
            "SELECT * FROM messages WHERE id = ? AND (? IS NULL OR EXISTS (SELECT 1 FROM deliveries"
            " WHERE message_id = messages.id AND recipient = ?))", (message_id, recipient, recipient)).fetchone()


def delete_message(data_dir, message_id):
    with database(data_dir, write=True) as db:
        row = db.execute("DELETE FROM messages WHERE id = ? RETURNING image", (message_id,)).fetchone()
    if row:
        (folder(data_dir) / f"{row['image']}.png").unlink(missing_ok=True)
    return row is not None


def unread(data_dir, recipient):
    """Return (unread count, newest unread ID or 0)."""
    with database(data_dir) as db:
        return tuple(db.execute("SELECT COUNT(*), COALESCE(MAX(message_id), 0) FROM deliveries"
                                " WHERE recipient = ? AND read IS NULL", (recipient,)).fetchone())


def inbox(data_dir, recipient, before=None, limit=3):
    """Return (total messages, unread count, one page of rows)."""
    with database(data_dir) as db:
        total, waiting = db.execute("SELECT COUNT(*), COALESCE(SUM(read IS NULL), 0) FROM deliveries"
                                    " WHERE recipient = ?", (recipient,)).fetchone()
        rows = db.execute(
            "SELECT m.id, m.sender, m.name, m.kind, m.text, m.created, m.strokes IS NOT NULL AS replay,"
            " d.read IS NULL AS unread FROM messages m JOIN deliveries d ON d.message_id = m.id"
            " WHERE d.recipient = ? AND (? IS NULL OR m.id < ?) ORDER BY m.id DESC LIMIT ?",
            (recipient, before, before, limit)).fetchall()
    return total, waiting, rows


def mark_delivered(data_dir, message_id, recipient):
    with database(data_dir, write=True) as db:
        db.execute("UPDATE deliveries SET delivered = ? WHERE message_id = ? AND recipient = ? AND delivered IS NULL",
                   (time.time(), message_id, recipient))


def mark_read(data_dir, message_id, recipient):
    """Mark one message read, keeping the first time. Returns whether it was sent to them."""
    now = time.time()
    with database(data_dir, write=True) as db:
        return db.execute("UPDATE deliveries SET read = COALESCE(read, ?), delivered = COALESCE(delivered, ?)"
                          " WHERE message_id = ? AND recipient = ?", (now, now, message_id, recipient)).rowcount == 1


def mark_website_read(data_dir, newest):
    with database(data_dir, write=True) as db:
        db.execute("UPDATE deliveries SET read = ? WHERE recipient = ? AND read IS NULL AND message_id <= ?",
                   (time.time(), WEBSITE, newest))


# Quick replies

def quick_replies(data_dir):
    with database(data_dir) as db:
        return db.execute("SELECT id, text FROM replies WHERE position IS NOT NULL ORDER BY position").fetchall()


def quick_reply(data_dir, reply_id):
    """Find a phrase by ID, even one edited since the TV last fetched the list."""
    with database(data_dir) as db:
        row = db.execute("SELECT text FROM replies WHERE id = ?", (reply_id,)).fetchone()
    return row and row["text"]


def save_quick_replies(data_dir, texts):
    """Changed phrases get a new ID, so a TV always sends the words it showed."""
    with database(data_dir, write=True) as db:
        current = {row["text"]: row["id"] for row in
                   db.execute("SELECT id, text FROM replies WHERE position IS NOT NULL")}
        db.execute("UPDATE replies SET position = NULL")
        for position, text in enumerate(texts):
            if text in current:
                db.execute("UPDATE replies SET position = ? WHERE id = ?", (position, current[text]))
            else:
                db.execute("INSERT INTO replies (position, text) VALUES (?, ?)", (position, text))


# Sign-in guesses

def start_guess(data_dir, limit, seconds):
    """Reserve a sign-in try. Returns (its ID, 0), or (None, seconds to wait) at the limit.

    Reserving before the password check stops parallel guesses from passing the limit.
    """
    now = time.time()
    with database(data_dir, write=True) as db:
        db.execute("DELETE FROM guesses WHERE at <= ? OR at > ?", (now - seconds, now + 60))
        count, oldest = db.execute("SELECT COUNT(*), MIN(at) FROM guesses").fetchone()
        if count >= limit:
            return None, max(1, oldest + seconds - now)
        return db.execute("INSERT INTO guesses (at) VALUES (?)", (now,)).lastrowid, 0


def forgive_guess(data_dir, guess_id):
    with database(data_dir, write=True) as db:
        db.execute("DELETE FROM guesses WHERE id = ?", (guess_id,))


# Weather

def claim_weather(data_dir, home, retry_seconds):
    """Return True for the one worker that should fetch now. A crash only delays the next try."""
    now = time.time()
    with database(data_dir, write=True) as db:
        db.execute("INSERT OR IGNORE INTO weather (home) VALUES (?)", (home,))
        return db.execute("UPDATE weather SET next_try = ? WHERE home = ? AND next_try <= ?",
                          (now + retry_seconds, home, now)).rowcount == 1


def save_weather(data_dir, home, temperature, words, refresh_seconds):
    now = time.time()
    with database(data_dir, write=True) as db:
        db.execute("INSERT INTO weather (home, temperature, words, fetched, next_try) VALUES (?, ?, ?, ?, ?)"
                   " ON CONFLICT (home) DO UPDATE SET temperature = excluded.temperature, words = excluded.words,"
                   " fetched = excluded.fetched, next_try = excluded.next_try",
                   (home, temperature, words, now, now + refresh_seconds))


def weather(data_dir, max_age):
    """Return {home: row}, leaving out readings that are too old to show."""
    with database(data_dir) as db:
        return {row["home"]: row for row in
                db.execute("SELECT * FROM weather WHERE fetched > ?", (time.time() - max_age,))}
