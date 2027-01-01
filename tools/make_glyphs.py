#!/usr/bin/env python3
"""Draw the letters (Inter) and icons (Lucide) of the new look into ui/glyphs.dat.

Only needed to change the font, its sizes or the icons. Needs pillow, fonttools and
brotli, and the unpacked npm packages @fontsource-variable/inter and lucide-static:

    python tools/make_glyphs.py path/to/inter/files path/to/lucide/font
"""

from __future__ import annotations

import io
import json
from pathlib import Path
import struct
import sys
import zlib

from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

from new_look import ICONS, UI, icon_names

OUT = UI / "glyphs.dat"
SUBSETS = ("latin", "latin-ext", "vietnamese", "cyrillic", "cyrillic-ext", "greek", "extra")
FACES = [(15, 460), (18, 440), (21, 440), (28, 440), (15, 640), (18, 620), (21, 620), (28, 660)]
LIMIT = 0x2700
SPAN = {0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E, 0x2020, 0x2022, 0x2026, 0x2030, 0x2039, 0x203A,
        0x20AB, 0x20AC, 0x20B4, 0x20BD, 0x2116, 0x2122, 0x2190, 0x2191, 0x2192, 0x2193, 0x2194, 0x2195, 0x2212, 0x2248, 0x2260, 0x2264, 0x2265}


def wanted(c: int) -> bool:
    return 32 < c < 0x250 or 0x370 <= c < 0x530 or 0x1EA0 <= c < 0x1F00 or c in SPAN


def draw(bits: bytearray, text: str, font, x: int, base: int, anchor: str, size: int, wide: int) -> bytes:
    image = Image.new("L", (size * 4, size * 4))
    ImageDraw.Draw(image).text((size + x, base + size), text, 255, font=font, anchor=anchor)
    box = image.getbbox() or (0, 0, 0, 0)
    pixels = [min(15, (v * 15 + 127) // 255) for v in image.crop(box).tobytes()]
    at = len(bits)
    for i in range(0, len(pixels), 2):
        bits.append(pixels[i] | (pixels[i + 1] if i + 1 < len(pixels) else 0) << 4)
    return struct.pack("<IHbbBBH", at, wide, box[0] - size, box[1] - size, box[2] - box[0], box[3] - box[1], 0)


def main(folder: str, lucide: str) -> None:
    fonts = []
    for name in SUBSETS:
        path = Path(folder) / f"inter-{name}-wght-normal.woff2"
        if path.is_file():
            font = TTFont(path)
            font.flavor = None
            raw = io.BytesIO()
            font.save(raw)
            fonts.append((set(font.getBestCmap()), raw.getvalue()))
    source: dict[int, bytes] = {}
    for cmap, raw in fonts:
        for c in cmap:
            if wanted(c):
                source.setdefault(c, raw)
    chars = [32, 0xA0] + sorted(source)
    index = [0] * LIMIT
    for number, c in enumerate(chars, 1):
        index[c] = number
    info = json.loads((Path(lucide) / "info.json").read_text(encoding="utf-8"))
    icons = [chr(int(info[name]["encodedCode"][1:], 16)) for name in icon_names()]
    for i in range(len(icons)):
        index[ICONS + i] = len(chars) + 1 + i
    bits, tables, heads = bytearray(), [], []
    for size, weight in FACES:
        cache = {}
        base = round(size * 1.25 / 2 + size * 0.364)                    # capitals centred in the line
        table = [bytes(12)]
        for c in chars:
            raw = source.get(c, source[ord("n")])
            if id(raw) not in cache:
                cache[id(raw)] = ImageFont.truetype(io.BytesIO(raw), size)
                cache[id(raw)].set_variation_by_axes([weight])
            font = cache[id(raw)]
            wide = font.getlength(" " if c in (32, 0xA0) else chr(c))
            if c in (32, 0xA0):
                table.append(struct.pack("<IHbbBBH", 0, round(wide * 64), 0, 0, 0, 0, 0))
                continue
            table.append(draw(bits, chr(c), font, 0, base, "ls", size, round(wide * 64)))
        big = {15: 16, 18: 20, 21: 24, 28: 30}[size]
        font = ImageFont.truetype(str(Path(lucide) / "lucide.ttf"), big)
        for c in icons:
            table.append(draw(bits, c, font, 0, round(size * 1.25 / 2), "lm", size, big * 64))
        heads.append((size, base))
        tables.append(b"".join(table))
    data = struct.pack("<III", LIMIT, len(chars) + 1 + len(icons), len(bits)) + b"".join(struct.pack("<HH", *h) for h in heads)
    data += struct.pack(f"<{LIMIT}H", *index) + b"".join(tables) + bytes(bits)
    OUT.write_bytes(zlib.compress(data, 9))
    print(f"{len(chars)} characters, {len(icons)} icons, {len(data)} bytes, {OUT.stat().st_size} compressed")


if __name__ == "__main__":
    main(*sys.argv[1:3])
