"""Local time offsets, and weather from Open-Meteo, for the two homes."""
import json
import logging
import os
import threading
import time
import urllib.parse
import urllib.request
from datetime import datetime, timezone
from zoneinfo import ZoneInfo

import store

HOMES = {"tv-local": "LOCAL", "tv-remote": "REMOTE"}
URL = "https://api.open-meteo.com/v1/forecast"
CREDIT = "Weather data by Open-Meteo.com"
REFRESH_SECONDS = 30 * 60
RETRY_SECONDS = 5 * 60
MAX_AGE_SECONDS = 3 * 60 * 60
WORDS = [((0, 1), "clear"), ((2,), "some cloud"), ((3,), "cloudy"), ((45, 48), "fog"),
         ((51, 53, 55, 56, 57), "drizzle"), ((61, 63, 65, 66, 67), "rain"), ((80, 81, 82), "showers"),
         ((71, 73, 75, 77, 85, 86), "snow"), ((95, 96, 99), "storms")]
log = logging.getLogger(__name__)
_started = False
_start_lock = threading.Lock()


def location(home):
    """Return a rounded (latitude, longitude), or None when it isn't set."""
    prefix = HOMES[home]
    try:
        latitude, longitude = (float(os.environ[f"{prefix}_{part}"]) for part in ("LATITUDE", "LONGITUDE"))
    except (KeyError, ValueError):
        return None
    if not (-90 <= latitude <= 90 and -180 <= longitude <= 180):
        return None
    # One decimal is roughly 11 km, so the exact home never leaves the server.
    return round(latitude, 1), round(longitude, 1)


def zone(home):
    name = os.environ.get(f"{HOMES[home]}_TIMEZONE", "").strip()
    try:
        return ZoneInfo(name) if name else None
    except (OSError, ValueError, KeyError):  # An unknown zone raises a KeyError.
        return None


def offset_seconds(home, now=None):
    local = zone(home)
    if local is None:
        return None
    moment = datetime.fromtimestamp(time.time() if now is None else now, timezone.utc)
    return int(moment.astimezone(local).utcoffset().total_seconds())


def fetch(home):
    latitude, longitude = location(home)
    unit = "celsius" if os.environ.get("WEATHER_UNIT", "").lower() == "celsius" else "fahrenheit"
    query = urllib.parse.urlencode({"latitude": latitude, "longitude": longitude,
                                    "current": "temperature_2m,weather_code", "temperature_unit": unit})
    request = urllib.request.Request(f"{URL}?{query}", headers={"User-Agent": "mini-tv-portal"})
    with urllib.request.urlopen(request, timeout=15) as response:
        current = json.loads(response.read(20_000))["current"]
    code = int(current["weather_code"])
    words = next((words for codes, words in WORDS if code in codes), "")
    return round(float(current["temperature_2m"])), words


def refresh(data_dir):
    for home in HOMES:
        if location(home) is None or not store.claim_weather(data_dir, home, RETRY_SECONDS):
            continue
        try:
            store.save_weather(data_dir, home, *fetch(home), REFRESH_SECONDS)
        except (OSError, ValueError, KeyError, TypeError) as error:
            # Don't log the message: it could include the location.
            log.warning("Weather for %s failed (%s). Trying again in 5 minutes.", home, type(error).__name__)


def start(data_dir):
    """Start this worker's background check once. SQLite decides which worker fetches."""
    global _started
    with _start_lock:
        if _started or not any(location(home) for home in HOMES):
            return
        _started = True

    def loop():
        while True:
            try:
                refresh(data_dir)
            except Exception as error:
                log.error("Weather check failed (%s).", type(error).__name__)
            time.sleep(60)
    threading.Thread(target=loop, name="weather", daemon=True).start()
