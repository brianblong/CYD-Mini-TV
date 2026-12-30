"""Presses the test build's screens over USB and saves its log and screenshots. Linux only.

    python3 ui_driver.py /dev/ttyUSB0 folder < steps.txt

Steps, one per line: restart | tap x y | swipe x y x y | draw x y x y ... | sleep seconds |
hold x y seconds |
wait seconds words to look for in new log lines | shot name |
pending (act as if just updated) | offline (drop Wi-Fi for a few seconds) |
fill points (a page of the slowest drawing) |
squeeze milliseconds (leave too little memory for the next connection) |
repeat seconds words | step | step ... (until the words are logged)
Stops at the first "wait" that isn't met.
"""
import fcntl
import os
import select
import struct
import sys
import termios
import time
import zlib
from pathlib import Path

port, folder = sys.argv[1], Path(sys.argv[2])
folder.mkdir(parents=True, exist_ok=True)
fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
mode = termios.tcgetattr(fd)
mode[0] = mode[1] = mode[3] = 0
mode[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
mode[4] = mode[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, mode)
DTR, RTS = (struct.pack("I", pin) for pin in (termios.TIOCM_DTR, termios.TIOCM_RTS))
fcntl.ioctl(fd, termios.TIOCMBIC, DTR)
fcntl.ioctl(fd, termios.TIOCMBIC, RTS)
log = open(folder / "ui.log", "a", buffering=1)
pending, lines = b"", []


def listen(seconds, wanted=None):
    global pending
    end = time.time() + seconds
    while time.time() < end:
        if select.select([fd], [], [], 0.02)[0]:
            try:
                pending += os.read(fd, 4096)
            except BlockingIOError:
                continue
        *done, pending = pending.split(b"\n")
        for raw in done:
            text = raw.decode("utf8", "replace").strip("\r\0")
            lines.append(text)
            if not text.startswith("[Shot] "):
                log.write(time.strftime("%H:%M:%S ") + text + "\n")
        if wanted:
            for at, text in enumerate(lines):
                if wanted in text:
                    del lines[:at + 1]
                    return True
    return False


def send(text):
    os.write(fd, text.encode() + b"\n")
    listen(0.06)  # Longer than the few readings a press needs to settle.


def press(points):
    send("d %d %d" % points[0])
    for point in points[1:]:
        send("m %d %d" % point)
    send("u")
    listen(0.05)


def between(a, b, step=14):
    count = max(1, int(max(abs(b[0] - a[0]), abs(b[1] - a[1])) / step))
    return [(a[0] + (b[0] - a[0]) * i // count, a[1] + (b[1] - a[1]) * i // count) for i in range(1, count + 1)]


def png(name, rows):
    data = b""
    for row in rows:
        data += b"\0" + b"".join(bytes(((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31)) for c in row)

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    (folder / f"{name}.png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 320, 240, 8, 2, 0, 0, 0))
                                         + chunk(b"IDAT", zlib.compress(data)) + chunk(b"IEND", b""))


def shot(name, again=True):
    lines.clear()
    send("shot")
    end = time.time() + 25
    while time.time() < end and not any("[Shot] end" in line or "[Shot] no memory" in line for line in lines):
        listen(0.2)
    rows = {}
    for line in lines:
        parts = line.split()
        if parts[:1] == ["[Shot]"] and len(parts) > 2 and parts[1].isdigit():
            row = []
            try:
                for run in parts[2:]:
                    color, count = run.split("*")
                    row += [int(color, 16)] * int(count)
            except ValueError:
                continue
            rows[int(parts[1])] = row
    lines.clear()
    good = len(rows) == 240 and all(len(row) == 320 for row in rows.values())
    if good:
        png(name, [rows[y] for y in range(240)])
    if not good and again:  # Another log line can land in the middle of a row.
        return shot(name, False)
    print("shot", name, "saved" if good else f"FAILED ({len(rows)} rows)", flush=True)


def repeat(limit, wanted, steps):
    """Does the steps over and over until the words appear, looking at everything logged meanwhile."""
    begin, end = os.path.getsize(folder / "ui.log"), time.time() + limit
    while time.time() < end:
        for step in steps:
            run(step)
            with open(folder / "ui.log", errors="replace") as text:
                text.seek(begin)
                if wanted in text.read():
                    print("seen while repeating:", wanted, flush=True)
                    return
    print("NOT SEEN:", wanted, flush=True)
    sys.exit(1)


def run(step):
    word, *rest = step.split()
    if word == "restart":
        fcntl.ioctl(fd, termios.TIOCMBIS, RTS)
        time.sleep(0.2)
        fcntl.ioctl(fd, termios.TIOCMBIC, RTS)
    elif word in ("pending", "offline"):
        send(word)
    elif word == "hold":
        send(f"d {rest[0]} {rest[1]}")
        listen(float(rest[2]))
        send("u")
    elif word == "repeat":
        condition, *steps = step.split("|")
        repeat(float(rest[0]), " ".join(condition.split()[2:]), steps)
    elif word in ("fill", "squeeze"):
        send(step.strip())
    elif word == "sleep":
        listen(float(rest[0]))
    elif word == "shot":
        shot(rest[0])
    elif word == "wait":
        wanted = " ".join(rest[1:])
        started = time.time()
        if not listen(float(rest[0]), wanted):
            print("NOT SEEN:", wanted, flush=True)
            sys.exit(1)
        print(f"seen after {time.time() - started:.1f} s: {wanted}", flush=True)
    else:
        numbers = list(map(int, rest))
        points = list(zip(numbers[::2], numbers[1::2]))
        lines.clear()
        path = points[:1]
        for a, b in zip(points, points[1:]):
            path += between(a, b, 14 if word == "swipe" else 6)
        press(path)


for line in sys.stdin:
    run(line)
listen(0.5)
