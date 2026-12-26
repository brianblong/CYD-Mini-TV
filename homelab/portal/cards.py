"""Draw 320 x 240 message cards from words, pen lines and pictures."""
import io
import math
import re
import struct
import unicodedata
from functools import lru_cache
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont, features

SIZE = (320, 240)
PAPER = (255, 247, 223)
INK = (56, 44, 33)
# The order is part of the device protocol. The last color rubs out earlier lines.
INKS = [INK, (172, 69, 28), (212, 154, 42), (97, 97, 58), (47, 111, 143), (201, 96, 124),
        (255, 255, 255), None]
INK_NAMES = ["Black", "Rust", "Gold", "Olive", "Blue", "Pink", "White", "Eraser"]
STAMPS = ["heart", "star", "flower", "smile", "sun", "note"]
STAMP_SIZE = 40
MAX_LINE_WIDTH = 24
MAX_TEXT = 400
SMALLEST_TEXT = 18  # About 3 mm tall on the TV.
SCALE = 4

FONT_DIR = Path("/usr/share/fonts/truetype")
TEXT_FONTS = [FONT_DIR / "liberation/LiberationSerif-BoldItalic.ttf",
              FONT_DIR / "liberation2/LiberationSerif-BoldItalic.ttf"]
EMOJI_FONTS = [FONT_DIR / "noto/NotoColorEmoji.ttf"]
EMOJI_PIXELS = 109  # The only size stored in Noto Color Emoji.

_BASE = ("(?:[\U0001F000-\U0001F1E5\U0001F200-\U0001F3FA\U0001F400-\U0001FAFF"
         "\u203c\u2049\u2122\u2139\u2194-\u21aa\u2300-\u23ff\u25a0-\u25ff\u2600-\u27bf"
         "\u2934\u2935\u2b00-\u2bff\u3030\u303d\u3297\u3299\u00a9\u00ae])")
_PART = _BASE + "\ufe0f?[\U0001F3FB-\U0001F3FF]?[\U000E0020-\U000E007F]*"
EMOJI = re.compile("[\U0001F1E6-\U0001F1FF]{2}|[0-9#*]\ufe0f?\u20e3|" + _PART + "(?:\u200d" + _PART + ")*")
_MODIFIERS = re.compile("[\ufe0f\u200d\u20e3\U0001F3FB-\U0001F3FF\U000E0020-\U000E007F]")


class CardError(ValueError):
    """A problem to show to the person sending the message."""


# Pen lines

def read_strokes(data):
    """Check the compact pen-line format in DEVICE_PROTOCOL.md and unpack it."""
    records, offset = [], 0
    while offset < len(data):
        if offset + 4 > len(data):
            raise CardError("The drawing is damaged.")
        flags, size, count = struct.unpack_from(">BBH", data, offset)
        offset += 4
        stamp, ink = bool(flags & 0x80), flags & 0x7F
        points = data[offset:offset + count * 3]
        if (not count or len(points) != count * 3 or ink >= len(INKS)
                or (stamp and (count != 1 or size >= len(STAMPS)))
                or (not stamp and not 1 <= size <= MAX_LINE_WIDTH)):
            raise CardError("The drawing is damaged.")
        offset += count * 3
        points = list(struct.iter_unpack(">HB", points))
        if any(x >= SIZE[0] or y >= SIZE[1] for x, y in points):
            raise CardError("The drawing is damaged.")
        records.append((stamp, ink, size, points))
    return records


def draw_strokes(records):
    """Return the lines on a clear layer, so the eraser never rubs out a picture."""
    layer = Image.new("RGBA", (SIZE[0] * SCALE, SIZE[1] * SCALE))
    draw = ImageDraw.Draw(layer)
    for stamp, ink, size, points in records:
        points = [((x + .5) * SCALE, (y + .5) * SCALE) for x, y in points]
        if stamp:
            draw_stamp(draw, STAMPS[size], *points[0])
            continue
        color = (0, 0, 0, 0) if INKS[ink] is None else (*INKS[ink], 255)
        thick_line(draw, smooth(points), size * SCALE, color)
    return layer.resize(SIZE, Image.Resampling.LANCZOS)


def smooth(points):
    """Round gentle bends and keep sharp corners. messages.js uses the same steps."""
    points = [point for index, point in enumerate(points) if not index or point != points[index - 1]]
    if len(points) < 3:
        return points
    lengths = [math.dist(a, b) for a, b in zip(points, points[1:])]
    directions = [((b[0] - a[0]) / length, (b[1] - a[1]) / length)
                  for a, b, length in zip(points, points[1:], lengths)]
    bends = [None] * len(points)
    for index in range(1, len(points) - 1):
        (ax, ay), (bx, by) = directions[index - 1:index + 1]
        if ax * bx + ay * by > .77:  # Turns under 40 degrees.
            before, after = points[index - 1], points[index + 1]
            length = math.dist(before, after)
            bends[index] = ((after[0] - before[0]) / length, (after[1] - before[1]) / length)
    result = points[:1]
    for index, (a, b, length, direction) in enumerate(zip(points, points[1:], lengths, directions)):
        leave, arrive = bends[index] or direction, bends[index + 1] or direction
        third = length / 3
        result += curve(a, (a[0] + leave[0] * third, a[1] + leave[1] * third),
                        (b[0] - arrive[0] * third, b[1] - arrive[1] * third), b,
                        max(1, min(24, round(length / SCALE))))[1:]
    return result


def thick_line(draw, points, width, color):
    radius = width / 2
    if len(points) > 1:
        draw.line(points, fill=color, width=round(width))
    for x, y in points:
        draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=color)


def curve(a, b, c, d, steps=24):
    return [tuple((1 - t) ** 3 * p + 3 * (1 - t) ** 2 * t * q + 3 * (1 - t) * t * t * r + t ** 3 * s
                  for p, q, r, s in zip(a, b, c, d)) for t in (i / steps for i in range(steps + 1))]


def draw_stamp(draw, name, x, y):
    # Shapes use the 34-unit grid of the stamp buttons in docs/messaging/mockups/tv.html.
    unit = STAMP_SIZE * SCALE / 34

    def at(points):
        return [(x + (px - 17) * unit, y + (py - 17) * unit) for px, py in points]

    def dot(px, py, radius, color, outline=None):
        (left, top), (right, bottom) = at([(px - radius, py - radius), (px + radius, py + radius)])
        draw.ellipse((left, top, right, bottom), fill=color, outline=outline, width=round(2 * unit))

    def line(points, width, color):
        thick_line(draw, at(points), width * unit, color)

    ink, rust, gold, _, blue, pink = ((*color, 255) for color in INKS[:6])
    if name == "heart":
        draw.polygon(at(curve((17, 30), (-3, 17), (7, 3), (17, 12))
                        + curve((17, 12), (27, 3), (37, 17), (17, 30))), fill=rust)
    elif name == "star":
        points = [(17, 3), (21, 13), (32, 14), (24, 21), (26, 32), (17, 26), (8, 32), (10, 21), (2, 14), (13, 13)]
        draw.polygon(at(points), fill=gold)
        line(points + points[:1], 1, ink)
    elif name == "flower":
        for px, py in ((17, 8), (26, 15), (22, 25), (12, 25), (8, 15)):
            dot(px, py, 6, pink)
        dot(17, 17, 5, gold)
    elif name == "smile":
        dot(17, 17, 15, gold, ink)
        line([(12, 12), (12, 15)], 2, ink)
        line([(22, 12), (22, 15)], 2, ink)
        line(curve((10, 20), (14.7, 24.7), (19.3, 24.7), (24, 20)), 2, ink)
    elif name == "sun":
        dot(17, 17, 8.5, gold)
        for start, end in (((17, 2), (17, 5)), ((17, 29), (17, 32)), ((2, 17), (5, 17)), ((29, 17), (32, 17)),
                           ((6, 6), (8, 8)), ((26, 26), (28, 28)), ((28, 6), (26, 8)), ((8, 26), (6, 28))):
            line([start, end], 3, gold)
    else:
        line([(12, 26), (12, 7), (27, 4), (27, 23)], 3, blue)
        dot(9, 26, 5, blue)
        dot(24, 23, 5, blue)


# Words

@lru_cache(maxsize=64)
def text_font(size):
    for path in TEXT_FONTS:
        if path.is_file():
            return ImageFont.truetype(path, size)
    return ImageFont.load_default(size)  # No accents, but the preview still runs.


@lru_cache(maxsize=1)
def emoji_font():
    for path in EMOJI_FONTS:
        if path.is_file():
            return ImageFont.truetype(path, EMOJI_PIXELS)
    return None


@lru_cache(maxsize=2048)
def in_text_font(character):
    font = text_font(24)
    missing = font.getmask("\U0010ffff")
    glyph = font.getmask(character)
    return (glyph.size, bytes(glyph)) != (missing.size, bytes(missing))


def joins_emoji():
    """True when Pillow can merge emoji parts, such as a skin tone. It needs libfribidi."""
    return features.check("raqm") and features.check("fribidi")


@lru_cache(maxsize=256)
def emoji_image(emoji):
    """Return a cropped color emoji, or None when the font doesn't have it."""
    font = emoji_font()
    if font is None:
        return None
    if not joins_emoji():  # Show the plain parts: no skin tone, and a flag as its letters.
        emoji = _MODIFIERS.sub("", emoji)
    canvas = Image.new("RGBA", (EMOJI_PIXELS * 2 * max(1, len(emoji)), EMOJI_PIXELS * 2))
    ImageDraw.Draw(canvas).text((10, 20), emoji, font=font, embedded_color=True)
    bounds = canvas.getbbox()
    return canvas.crop(bounds) if bounds else None


def sized_emoji(emoji, size):
    image = emoji_image(emoji)
    scale = size * 1.05 / max(100, image.height)
    return image.resize((max(1, round(image.width * scale)), max(1, round(image.height * scale))),
                        Image.Resampling.LANCZOS)


def pieces(text):
    """Split text into (is_emoji, text) runs."""
    result, last = [], 0
    for match in EMOJI.finditer(text):
        if len(match[0]) == 1 and in_text_font(match[0]):
            continue
        if match.start() > last:
            result.append((False, text[last:match.start()]))
        result.append((True, match[0]))
        last = match.end()
    if last < len(text):
        result.append((False, text[last:]))
    return result


def clean_text(text):
    text = unicodedata.normalize("NFC", text).replace("\r\n", "\n").replace("\r", "\n").replace("\ufe0e", "")
    text = "".join(c if c == "\n" or not unicodedata.category(c) in {"Cc", "Zl", "Zp"} else " " for c in text)
    lines = [re.sub(r"[^\S\n]+", " ", line).strip() for line in text.split("\n")]
    return re.sub(r"\n{3,}", "\n\n", "\n".join(lines)).strip()


def width_of(text, size):
    return sum(sized_emoji(part, size).width + size * .08 if emoji else text_font(size).getlength(part)
               for emoji, part in pieces(text))


def wrap(text, size, width, break_words):
    lines = []
    for paragraph in text.split("\n"):
        line = ""
        for word in paragraph.split(" "):
            joined = f"{line} {word}" if line else word
            if width_of(joined, size) <= width:
                line = joined
                continue
            if line:
                lines.append(line)
            line = word
            if width_of(word, size) <= width:
                continue
            if not break_words:
                return None
            line = ""
            for emoji, part in pieces(word):
                for unit in [part] if emoji else part:
                    if line and width_of(line + unit, size) > width:
                        lines.append(line)
                        line = ""
                    line += unit
        lines.append(line)
    return lines


def words_layer(text, alone):
    """Draw words on a clear layer: centered when alone, else along the bottom.

    Raises CardError when they can't be shown at a readable size.
    """
    if len(text) > MAX_TEXT:
        raise CardError(f"Keep the words under {MAX_TEXT} characters.")
    missing = []
    for emoji, part in pieces(text):
        if emoji:
            missing += [part] if emoji_image(part) is None else []
        else:
            missing += [c for c in part if not c.isspace() and c not in "\u200d\ufe0f" and not in_text_font(c)]
    if missing:
        raise CardError("The TV can’t show these characters: " + " ".join(dict.fromkeys(missing[:8])))
    width, height, largest = (296, 220, 48) if alone else (300, 78, 28)
    for size in range(largest, SMALLEST_TEXT - 1, -2):
        lines = wrap(text, size, width, size == SMALLEST_TEXT)
        spacing = round(size * 1.18)
        if lines and len(lines) * spacing <= height:
            break
    else:
        raise CardError("That’s too long to read on the TV. Shorten it a little." if alone else
                        "That’s too long to fit under a drawing or picture. Shorten it, or send the words alone.")
    top = (SIZE[1] - len(lines) * spacing) // 2 if alone else SIZE[1] - 8 - len(lines) * spacing
    font = text_font(size)
    outline, letters = Image.new("L", SIZE), Image.new("L", SIZE)
    outline_draw, letters_draw = ImageDraw.Draw(outline), ImageDraw.Draw(letters)
    emojis = []
    for index, line in enumerate(lines):
        x = (SIZE[0] - width_of(line, size)) / 2
        baseline = top + index * spacing + round(size * .9)
        for emoji, part in pieces(line):
            if emoji:
                image = sized_emoji(part, size)
                emojis.append((image, (round(x + size * .04), round(baseline - size * .36 - image.height / 2))))
                x += image.width + size * .08
            else:
                outline_draw.text((x, baseline), part, 255, font=font, anchor="ls", stroke_width=3)
                letters_draw.text((x, baseline), part, 255, font=font, anchor="ls")
                x += font.getlength(part)
    layer = Image.new("RGBA", SIZE, (*PAPER, 0))
    layer.putalpha(outline)
    top_layer = Image.new("RGBA", SIZE, (*INK, 0))
    top_layer.putalpha(letters)
    layer.alpha_composite(top_layer)
    for image, position in emojis:
        clear = Image.new("RGBA", SIZE)
        clear.paste(image, position)
        layer.alpha_composite(clear)
    return layer


def as_png(image):
    buffer = io.BytesIO()
    image.save(buffer, "PNG", optimize=True)
    return buffer.getvalue()


def make_card(text="", records=(), picture=None):
    """Return a 320 x 240 PNG. `picture` is an already prepared 320 x 240 PNG."""
    if picture:
        with Image.open(io.BytesIO(picture)) as source:
            card = source.convert("RGBA")
    else:
        card = Image.new("RGBA", SIZE, (*PAPER, 255))
    if records:
        card.alpha_composite(draw_strokes(records))
    if text:
        card.alpha_composite(words_layer(text, alone=not records and not picture))
    return as_png(card.convert("RGB"))


_PLAIN = str.maketrans({"ß": "ss", "æ": "ae", "Æ": "AE", "œ": "oe", "Œ": "OE", "ø": "o", "Ø": "O", "ł": "l",
                        "Ł": "L", "đ": "d", "Đ": "D", "‘": "'", "’": "'", "“": '"', "”": '"', "–": "-", "—": "-"})


def plain_text(text, limit):
    """Return the ASCII form for labels the TV draws itself, cut to `limit` characters."""
    text = unicodedata.normalize("NFKD", text.translate(_PLAIN)).encode("ascii", "ignore").decode()
    text = " ".join("".join(c if c.isprintable() else " " for c in text).split())
    return text if len(text) <= limit else text[:limit - 2].rstrip() + ".."
