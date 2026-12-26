"""Messages, quick replies, clock, weather and the sign-in guess limit."""
import hashlib
import io
import math
import multiprocessing
import os
import sqlite3
import struct
import time
import unittest
from datetime import datetime, timezone
from pathlib import Path
from unittest.mock import patch

import test_portal
from test_portal import image_bytes, portal
from PIL import Image
import cards
import store
import weather

LOCAL, REMOTE = "tv-local", "tv-remote"


def line(color, width, *points):
    return struct.pack(">BBH", color, width, len(points)) + b"".join(struct.pack(">HB", *point) for point in points)


def stamp(number, x, y):
    return struct.pack(">BBHHB", 0x80, number, 1, x, y)


DRAWING = line(1, 6, (20, 40), (300, 40)) + stamp(0, 160, 120)


# Module-level so other processes can run them.

def send_in_process(data_dir, results):
    results.put(store.add_message(Path(data_dir), sender=LOCAL, kind="drawing", png=b"png", strokes=b"x",
                                  recipients=[store.WEBSITE], send_id="a" * 32))


def guess_in_process(data_dir, results):
    for _ in range(5):
        results.put(store.start_guess(Path(data_dir), 10, 900)[0] is not None)


def claim_in_process(data_dir, results):
    results.put(store.claim_weather(Path(data_dir), LOCAL, 300))


class Case(unittest.TestCase):
    authorize = test_portal.PortalTest.authorize
    add = test_portal.PortalTest.add
    post = test_portal.PortalTest.post
    catalogue = test_portal.PortalTest.catalogue

    def setUp(self):
        test_portal.PortalTest.setUp(self)
        os.environ.setdefault("ADMIN_PASSWORD_HASH", "unused")
        clean = {key: "" for key in ("LOCAL_TIMEZONE", "LOCAL_LATITUDE", "LOCAL_LONGITUDE", "REMOTE_TIMEZONE",
                                     "REMOTE_LATITUDE", "REMOTE_LONGITUDE", "WEATHER_UNIT")}
        enable = patch.dict(os.environ, {"DEVICE_HEARTBEATS_ENABLED": "true", **clean})
        enable.start()
        self.addCleanup(enable.stop)
        self.authorize()

    def send(self, to="both", **data):
        response = self.client.post("/admin/messages", data={"csrf": "test-csrf", "name": "Sam", "to": to, **data},
                                    headers={"Accept": "application/json"}, base_url="https://localhost")
        return response

    def sent_id(self, **data):
        response = self.send(**data)
        self.assertEqual(response.status_code, 200, response.data)
        return response.get_json()["id"]

    def tv(self, path, device=LOCAL, method="get", **kwargs):
        return getattr(self.client, method)(path, headers={"X-Mini-TV-User": device}, **kwargs)

    def tv_send(self, device=LOCAL, data=DRAWING, to="website", send_id="1" * 32, **query):
        return self.tv("/device/messages", device, "post", data=data, query_string={"to": to, "send_id": send_id, **query})

    def run_processes(self, target, count=6):
        context = multiprocessing.get_context("spawn")
        results = context.Queue()
        processes = [context.Process(target=target, args=(self.tmp.name, results)) for _ in range(count)]
        for process in processes:
            process.start()
        for process in processes:
            process.join(60)
            self.assertEqual(process.exitcode, 0)
        values = []
        while len(values) < count * (5 if target is guess_in_process else 1):
            values.append(results.get(timeout=5))
        return values


class WebsiteTest(Case):
    def test_page_needs_sign_in_and_posts_need_csrf(self):
        stranger = portal.app.test_client()
        for path in ("/admin/messages", "/admin/messages/1.png"):
            self.assertEqual(stranger.get(path).status_code, 302)
        for path in ("/admin/messages", "/admin/messages/words", "/admin/messages/seen", "/admin/messages/replies",
                     "/admin/messages/1/delete", "/admin/messages/1/keep"):
            self.assertEqual(self.client.post(path).status_code, 400, path)
            self.assertEqual(stranger.post(path, data={"csrf": "x"}).status_code, 302, path)

    def test_words_drawing_and_picture_on_one_card(self):
        message_id = self.sent_id(text="Hello", strokes=(io.BytesIO(DRAWING), "strokes"),
                                  picture=(image_bytes("blue", (640, 480)), "lake.png"))
        response = self.client.get(f"/admin/messages/{message_id}.png")
        with Image.open(io.BytesIO(response.data)) as card:
            self.assertEqual(card.size, (320, 240))
            self.assertEqual(card.getpixel((5, 5)), (0, 0, 255))
            self.assertEqual(card.getpixel((60, 40)), cards.INKS[1])
            self.assertIn(cards.PAPER, card.crop((0, 200, 320, 240)).getdata())
        response.close()
        with store.database(portal.DATA_DIR) as db:
            self.assertEqual(db.execute("SELECT kind, name FROM messages").fetchone()[:], ("picture", "Sam"))
        self.assertTrue((portal.DATA_DIR / ".messages/messages.db").is_file())

    def test_send_checks_and_retry(self):
        for data in ({"text": ""}, {"text": "x", "to": "website"}, {"text": "x", "to": ""}, {"text": "x", "name": " "},
                     {"text": "x", "name": "n" * 25}, {"text": "x", "send_id": "../x"}, {"text": "word " * 79},
                     {"text": "x", "picture": (io.BytesIO(b"not a picture"), "x.png")},
                     {"strokes": (io.BytesIO(b"\1"), "strokes")},
                     {"strokes": (io.BytesIO(line(7, 6, (1, 1))), "strokes")},
                     {"strokes": (io.BytesIO(line(0, 1, (1, 1)) * 5000), "strokes")}):
            response = self.send(**data)
            self.assertEqual(response.status_code, 400, data)
            self.assertTrue(response.get_json()["error"])
        self.assertEqual(self.sent_id(text="x", send_id="b" * 32), self.sent_id(text="x", send_id="b" * 32))
        self.assertEqual(len(store.history(portal.DATA_DIR)[0]), 1)

    def test_fit_is_reported_before_sending(self):
        def check(text, alone="1"):
            return self.post("/admin/messages/words", {"text": text, "alone": alone})
        self.assertTrue(check("Good luck today!").get_json()["image"].startswith("data:image/png;base64,"))
        self.assertIsNone(check("  ").get_json()["image"])
        long = "A few more words than usual. " * 5
        self.assertEqual(check(long).status_code, 200)
        self.assertIn("too long", check(long, "0").get_json()["error"])
        self.assertEqual(store.history(portal.DATA_DIR)[0], [])

    def test_history_shows_each_tv_and_escapes_text(self):
        message_id = self.sent_id(text="<script>alert(1)</script>", name="<b>Sam</b>")
        page = self.client.get("/admin/messages").get_data(as_text=True)
        self.assertNotIn("<script>alert", page)
        self.assertNotIn("<b>Sam", page)
        self.assertEqual(page.count("Waiting for Display"), 2)
        self.tv(f"/device/messages/{message_id}/frame", LOCAL)
        self.tv(f"/device/messages/{message_id}/read", REMOTE, "post")
        page = self.client.get("/admin/messages").get_data(as_text=True)
        self.assertIn("Delivered to Display 1", page)
        self.assertIn("Opened on Display 2", page)

    def test_history_pages(self):
        for number in range(26):
            store.add_message(portal.DATA_DIR, sender="website", name="Sam", kind="words", png=b"x",
                              recipients=[LOCAL], send_id=f"{number:032x}")
        page = self.client.get("/admin/messages").get_data(as_text=True)
        self.assertEqual(page.count("<article"), 24)
        self.assertIn("/admin/messages?before=3", page)
        self.assertEqual(self.client.get("/admin/messages?before=3").get_data(as_text=True).count("<article"), 2)
        self.assertEqual(self.client.get("/admin/messages?before=x").status_code, 400)

    def test_delete_everywhere(self):
        message_id = self.sent_id(text="Oops")
        self.assertEqual(len(list((portal.DATA_DIR / ".messages").glob("*.png"))), 1)
        self.assertEqual(self.post(f"/admin/messages/{message_id}/delete").status_code, 302)
        self.assertEqual(list((portal.DATA_DIR / ".messages").glob("*.png")), [])
        self.assertEqual(self.client.get(f"/admin/messages/{message_id}.png").status_code, 404)
        self.assertEqual(self.tv(f"/device/messages/{message_id}/frame").status_code, 404)
        self.assertEqual(self.tv("/device/next").headers["X-Unread-Count"], "0")
        self.assertGreater(self.sent_id(text="Next"), message_id)  # IDs are never reused.

    def test_add_to_pictures_once_and_keep_after_delete(self):
        message_id = self.sent_id(text="Keep me")
        for _ in range(2):
            self.post(f"/admin/messages/{message_id}/keep")
        photos = self.catalogue()["photos"]
        self.assertEqual([photo["name"] for photo in photos], ["Message from Sam"])
        self.assertIn("In pictures", self.client.get("/admin/messages").get_data(as_text=True))
        self.post(f"/admin/messages/{message_id}/delete")
        self.assertEqual(self.tv("/device/next").status_code, 200)

    def test_new_badge_clears_when_seen(self):
        self.tv_send()
        self.assertIn('class="count">1', self.client.get("/admin/").get_data(as_text=True))
        self.post("/admin/messages/seen", {"newest": "1"})
        self.assertNotIn('class="count"', self.client.get("/admin/").get_data(as_text=True))


class CardTest(unittest.TestCase):
    def test_strokes_are_checked(self):
        self.assertEqual(len(cards.read_strokes(DRAWING)), 2)
        for bad in (b"\0", line(0, 6), line(0, 0, (1, 1)), line(0, 25, (1, 1)), line(8, 6, (1, 1)), line(0, 6, (320, 1)),
                    line(0, 6, (1, 240)), DRAWING[:-1], stamp(6, 1, 1)):
            with self.assertRaises(cards.CardError):
                cards.read_strokes(bad)

    def test_eraser_leaves_the_picture(self):
        picture = image_bytes("blue", (320, 240)).getvalue()
        records = cards.read_strokes(line(0, 12, (20, 40), (300, 40)) + line(7, 12, (160, 20), (160, 60)))
        with Image.open(io.BytesIO(cards.make_card("", records, picture))) as card:
            self.assertEqual(card.getpixel((160, 40)), (0, 0, 255))
            self.assertEqual(card.getpixel((60, 40)), cards.INK)

    def test_bends_are_smoothed_but_corners_stay(self):
        corner = [(0, 0), (100, 0), (100, 100)]
        self.assertIn((100, 0), [tuple(map(round, point)) for point in cards.smooth(corner)])
        self.assertTrue(all(round(x) == 100 or round(y) == 0 for x, y in cards.smooth(corner)))
        circle = [(100 + 80 * math.cos(i * math.pi / 5), 100 + 80 * math.sin(i * math.pi / 5)) for i in range(11)]
        radii = [math.dist(point, (100, 100)) for point in cards.smooth(circle)[24:-24]]
        self.assertTrue(all(78.5 < radius < 81.5 for radius in radii), (min(radii), max(radii)))
        self.assertEqual(cards.smooth([(5, 5), (5, 5)]), [(5, 5)])

    def test_every_stamp_draws(self):
        for number in range(len(cards.STAMPS)):
            self.assertIsNotNone(cards.draw_strokes(cards.read_strokes(stamp(number, 160, 120))).getbbox())

    @unittest.skipUnless(any(path.is_file() for path in cards.EMOJI_FONTS)
                         and any(path.is_file() for path in cards.TEXT_FONTS), "The card fonts aren't installed")
    def test_accents_and_emoji(self):
        def has_color(layer):
            return any(a > 200 and max(r, g, b) - min(r, g, b) > 120 for r, g, b, a in layer.getdata())
        self.assertFalse(has_color(cards.words_layer("Žluťoučký café, señor", True)))
        self.assertTrue(has_color(cards.words_layer("Hi ❤️", True)))
        with self.assertRaisesRegex(cards.CardError, "漢"):
            cards.words_layer("漢字", True)
        with patch.object(cards, "joins_emoji", return_value=False):
            cards.emoji_image.cache_clear()
            self.addCleanup(cards.emoji_image.cache_clear)
            for emoji in ("👍🏽", "5️⃣", "👨‍👩‍👧", "🇫🇷"):
                self.assertIsNotNone(cards.words_layer(emoji, True).getbbox())

    def test_plain_text_for_tv_labels(self):
        self.assertEqual(cards.plain_text("Café — ❤️ “ok”\n\tstraße", 40), 'Cafe - "ok" strasse')
        self.assertEqual(cards.plain_text("abcdefgh", 6), "abcd..")
        self.assertEqual(cards.plain_text("❤️", 6), "")


class DeviceMessageTest(Case):
    def test_photo_route_adds_unread_headers_only(self):
        self.assertEqual(self.tv("/device/next").headers["X-Unread-ID"], "0")  # Also on an empty 204.
        self.add("red")
        before = self.tv("/device/next")
        message_id = self.sent_id(text="Hi", to=LOCAL)
        after = self.tv("/device/next")
        self.assertEqual(len(after.data), 153600)
        self.assertEqual(before.data, after.data)
        self.assertEqual((after.headers["X-Unread-Count"], after.headers["X-Unread-ID"]), ("1", str(message_id)))
        only = self.tv("/device/next?after=" + after.headers["X-Photo-ID"])
        self.assertEqual((only.status_code, only.headers["X-Unread-Count"]), (204, "1"))
        self.assertEqual(self.tv("/device/next", REMOTE).headers["X-Unread-Count"], "0")

    def test_photos_survive_a_broken_message_store(self):
        self.add("red")
        with patch.object(store, "unread", side_effect=sqlite3.DatabaseError("broken")), \
                self.assertLogs(portal.app.logger, "ERROR"):
            response = self.tv("/device/next")
        self.assertEqual((response.status_code, len(response.data)), (200, 153600))

    def test_all_routes_need_the_proxy_identity(self):
        for method, path in (("get", "/device/messages"), ("get", "/device/messages/1/frame"), ("get", "/device/clock"),
                             ("get", "/device/messages/1/strokes"), ("get", "/device/replies"),
                             ("post", "/device/messages"), ("post", "/device/messages/1/read")):
            self.assertEqual(getattr(self.client, method)(path).status_code, 403, path)
            self.assertEqual(self.tv(path, "stranger", method).status_code, 403, path)

    def test_frame_read_and_isolation(self):
        message_id = self.sent_id(text="Hi", to=LOCAL)
        frame = self.tv(f"/device/messages/{message_id}/frame")
        self.assertEqual(len(frame.data), 153600)
        self.assertEqual(frame.data[:2], b"\xff\xbb")  # Paper, as big-endian RGB565.
        self.assertEqual(hashlib.sha256(frame.data).hexdigest(), frame.headers["X-Frame-SHA256"])
        self.assertEqual([frame.headers[f"X-Message-{name}"] for name in ("ID", "Sender", "From", "Replay")],
                         [str(message_id), "website", "Sam", "0"])
        for path, method in (("frame", "get"), ("strokes", "get"), ("read", "post")):
            self.assertEqual(self.tv(f"/device/messages/{message_id}/{path}", REMOTE, method).status_code, 404)
        self.assertEqual(self.tv("/device/next").headers["X-Unread-Count"], "1")  # Downloading isn't reading.
        for _ in range(2):
            self.assertEqual(self.tv(f"/device/messages/{message_id}/read", method="post").status_code, 204)
        self.assertEqual(self.tv("/device/next").headers["X-Unread-Count"], "0")
        self.assertEqual(self.tv("/device/messages/99999999999999999999/frame").status_code, 404)

    def test_inbox_rows_and_pages(self):
        with patch.dict(os.environ, {"LOCAL_TIMEZONE": "Etc/GMT+5"}):
            ids = [self.sent_id(text="Déjà vu ❤️\nagain", to=LOCAL)]
            ids.append(int(self.tv_send(REMOTE, to="tv-local").data))
            ids += [self.sent_id(text=f"Number {number}", to=LOCAL, name="Zoë") for number in range(2)]
            self.sent_id(text="Not yours", to=REMOTE)
            self.tv(f"/device/messages/{ids[3]}/read", method="post")
            response = self.tv("/device/messages")
            self.assertTrue(response.data.isascii())
            lines = response.get_data(as_text=True).splitlines()
            self.assertEqual(lines[0], "4\t3")
            rows = [row.split("\t") for row in lines[1:]]
            self.assertEqual([row[0] for row in rows], [str(value) for value in ids[:0:-1]])
            self.assertEqual(rows[0][1:4] + rows[0][5:], ["0", "0", "words", "Zoe", "Number 1"])
            self.assertEqual(rows[2][1:4] + rows[2][5:], ["1", "1", "drawing", "Display 2", "Drawing"])
            older = self.tv(f"/device/messages?before={ids[1]}").get_data(as_text=True).splitlines()
            self.assertEqual(older[1].split("\t")[-1], "Deja vu again")
            self.assertEqual(self.tv("/device/messages?before=-1").status_code, 400)

    def test_inbox_times(self):
        now = datetime(2030, 6, 14, 22, 42, tzinfo=timezone.utc).timestamp()
        with patch.object(portal.time, "time", return_value=now), patch.dict(os.environ, {"LOCAL_TIMEZONE": "Etc/GMT+4"}):
            self.assertEqual([portal.short_time(now - ago, LOCAL) for ago in (0, 86400, 10 * 86400)],
                             ["6:42", "Thu", "Jun 4"])

    def test_tv_sends_a_drawing_once(self):
        first, again = self.tv_send(to="website,tv-remote"), self.tv_send(to="website,tv-remote")
        self.assertEqual((first.status_code, again.status_code, first.data), (201, 200, again.data))
        message_id = int(first.data)
        self.assertEqual(self.tv(f"/device/messages/{message_id}/strokes", REMOTE).data, DRAWING)
        self.assertEqual(self.tv(f"/device/messages/{message_id}/frame", REMOTE).headers["X-Message-Sender"], LOCAL)
        self.assertEqual(self.tv(f"/device/messages/{message_id}/frame", LOCAL).status_code, 404)
        # The same ID from the other TV is a different message.
        self.assertEqual(self.tv_send(REMOTE).status_code, 201)
        # A late retry can't bring a deleted message back.
        self.post(f"/admin/messages/{message_id}/delete")
        self.assertEqual(self.tv_send(to="website,tv-remote").status_code, 200)
        self.assertEqual(len(store.history(portal.DATA_DIR)[0]), 1)

    def test_tv_send_checks(self):
        for changes in ({"to": ""}, {"to": "tv-local"}, {"to": "website,website"}, {"to": "both"}, {"send_id": "1"},
                        {"data": b""}, {"data": b"junk"}, {"reply": "1"}, {"data": b"", "reply": "x"}):
            self.assertEqual(self.tv_send(**changes).status_code, 400, changes)
        self.assertEqual(self.tv_send(data=b"", reply="999").status_code, 404)
        largest = line(0, 6, *[(1, 1)] * 2729)
        self.assertEqual(len(largest), 8191)
        self.assertEqual(self.tv_send(data=largest).status_code, 201)
        self.assertEqual(self.tv_send(data=b"\0" * 8193, send_id="2" * 32).status_code, 413)
        # The ESP32's HTTP library may label a body as a form.
        response = self.tv("/device/messages", method="post", data=DRAWING, content_type="application/x-www-form-urlencoded",
                           query_string={"to": "website", "send_id": "3" * 32})
        self.assertEqual(response.status_code, 201)

    def test_quick_replies_keep_the_words_the_tv_showed(self):
        rows = self.tv("/device/replies").get_data(as_text=True).splitlines()
        self.assertEqual([row.split("\t")[1] for row in rows], store.FIRST_REPLIES)
        self.post("/admin/messages/replies", {"reply": ["Très bien ❤️", "Call me", "", ""]})
        new = self.tv("/device/replies").get_data(as_text=True).splitlines()
        self.assertEqual([row.split("\t")[1] for row in new], ["Tres bien", "Call me"])
        self.assertEqual(new[1], rows[1])  # An unchanged phrase keeps its ID.
        self.assertEqual(self.tv_send(data=b"", reply=rows[0].split("\t")[0]).status_code, 201)
        self.assertEqual(self.tv_send(data=b"", reply=new[0].split("\t")[0], send_id="2" * 32).status_code, 201)
        self.assertEqual([row["text"] for row in store.history(portal.DATA_DIR)[0]], ["Très bien ❤️", "On my way"])
        for replies in ([""], ["❤️"], ["x" * 19], list("abcde")):
            self.post("/admin/messages/replies", {"reply": replies})
        self.assertEqual(self.tv("/device/replies").get_data(as_text=True).splitlines(), new)


class ClockTest(Case):
    # Made-up places in the middle of two oceans.
    PLACES = {"LOCAL_LATITUDE": "10.1234", "LOCAL_LONGITUDE": "-40.5678", "REMOTE_LATITUDE": "-20.98",
              "REMOTE_LONGITUDE": "80.04", "LOCAL_TIMEZONE": "America/New_York"}

    def test_offset_follows_daylight_saving(self):
        with patch.dict(os.environ, self.PLACES):
            winter, summer = (datetime(2030, month, 15, tzinfo=timezone.utc).timestamp() for month in (1, 7))
            self.assertEqual([weather.offset_seconds(LOCAL, moment) for moment in (winter, summer)], [-18000, -14400])
            self.assertIn("offset\t-", self.tv("/device/clock").get_data(as_text=True))
        with patch.dict(os.environ, {"LOCAL_TIMEZONE": "Not/AZone"}):
            self.assertEqual(self.tv("/device/clock").data, b"")

    def test_fetch_rounds_the_location_and_shares_one_result(self):
        urls = []

        def reply(request, timeout):
            urls.append(request.full_url)
            return io.BytesIO(b'{"current":{"temperature_2m":40.6,"weather_code":61}}')
        with patch.dict(os.environ, self.PLACES), patch("urllib.request.urlopen", reply):
            weather.refresh(portal.DATA_DIR)
            weather.refresh(portal.DATA_DIR)
        self.assertEqual(len(urls), 2)  # One for each home. The second refresh was too soon.
        self.assertIn("latitude=10.1&longitude=-40.6&", urls[0])
        lines = self.tv("/device/clock").get_data(as_text=True).splitlines()
        self.assertEqual(lines[0].split("\t")[:4], ["weather", "Display 1", "41", "rain"])
        self.assertEqual(lines[2], "credit\tWeather data by Open-Meteo.com")
        self.assertIn("Weather data by Open-Meteo.com", self.client.get("/admin/messages").get_data(as_text=True))
        with store.database(portal.DATA_DIR, write=True) as db:
            db.execute("UPDATE weather SET fetched = ?", (time.time() - 3 * 3600 - 1,))
        self.assertEqual(self.tv("/device/clock").data, b"")

    def test_failed_fetch_retries_sooner_without_logging_the_place(self):
        with patch.dict(os.environ, self.PLACES), \
                patch("urllib.request.urlopen", side_effect=OSError("10.1 -40.6")) as call, \
                self.assertLogs("weather", "WARNING") as logs:
            weather.refresh(portal.DATA_DIR)
            with store.database(portal.DATA_DIR) as db:
                wait = db.execute("SELECT MAX(next_try) FROM weather").fetchone()[0] - time.time()
        self.assertEqual(call.call_count, 2)
        self.assertNotIn("10.1", "".join(logs.output))
        self.assertTrue(200 < wait <= 300)

    def test_nothing_is_fetched_without_locations(self):
        with patch("urllib.request.urlopen") as call:
            weather.refresh(portal.DATA_DIR)
        call.assert_not_called()


class GuessLimitTest(Case):
    def setUp(self):
        super().setUp()
        test_portal.PortalTest.setUpClass()

    def login(self, password, client=None):
        client = client or portal.app.test_client()
        with client.session_transaction() as session:
            session["csrf"] = "test-csrf"
        self.post("/admin/login", {"password": password}, client)
        with client.session_transaction() as session:
            return bool(session.get("authenticated"))

    def test_limit_blocks_then_expires(self):
        for _ in range(12):
            self.assertTrue(self.login("test-password"))  # Right passwords never count.
        for _ in range(portal.MAX_WRONG_GUESSES):
            self.assertFalse(self.login("wrong"))
        client = portal.app.test_client()
        self.assertFalse(self.login("test-password", client))
        self.assertIn(b"Too many wrong passwords. Try again in 15 minutes.", client.get("/admin/").data)
        self.assertEqual(self.client.get("/admin/messages").status_code, 200)  # Signed-in browsers carry on.
        with store.database(portal.DATA_DIR, write=True) as db:
            db.execute("UPDATE guesses SET at = at - 901")
        self.assertTrue(self.login("test-password"))


class ProcessTest(Case):
    """Gunicorn runs two workers, so these use real separate processes on one database."""

    def test_one_send_id_saves_one_message(self):
        results = self.run_processes(send_in_process)
        self.assertEqual(len({message_id for message_id, _ in results}), 1)
        self.assertEqual(sum(new for _, new in results), 1)
        self.assertEqual(len(list((portal.DATA_DIR / ".messages").glob("*.png"))), 1)

    def test_guess_limit_is_shared(self):
        self.assertEqual(sum(self.run_processes(guess_in_process)), 10)

    def test_one_worker_fetches_weather(self):
        self.assertEqual(sum(self.run_processes(claim_in_process)), 1)


if __name__ == "__main__":
    unittest.main()
