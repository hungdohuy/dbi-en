#!/usr/bin/env python3
"""Draw themes/glyphs.dat, the smooth 16x16 glyphs of the themes. Only needed to change them.

    python -m pip install pillow fonttools brotli
    npm pack @fontsource-variable/jetbrains-mono && tar xzf fontsource-variable-jetbrains-mono-*.tgz
    python tools/make_glyphs.py package/files

Letters are JetBrains Mono (SIL Open Font License, themes/OFL.txt), widened to DBI's square
cells. Borders, blocks, arrows and symbols are drawn here.
"""

from __future__ import annotations

import io
import struct
import sys
import zlib
from pathlib import Path

from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
from theme import GLYPH_MAGIC, GLYPHS  # noqa: E402

CELL, SS = 16, 16                      # cell size, supersampling
N = CELL * SS
SIZE, STRETCH, BASELINE = 15.5, 1.58, 12.7
REGULAR, BOLD = 420, 700               # font weights
SUBSETS = ("latin", "latin-ext", "vietnamese", "greek", "cyrillic", "cyrillic-ext")
THIN, DOUBLE, HEAVY = (1.4, 90), (1.4, 165), (3, 255)    # line width and opacity


def letters(folder: Path, weight: int) -> dict[int, Image.Image]:
    out: dict[int, Image.Image] = {}
    for subset in SUBSETS:
        font = TTFont(folder / f"jetbrains-mono-{subset}-wght-normal.woff2")
        font.flavor = None
        data = io.BytesIO()
        font.save(data)
        face = ImageFont.truetype(io.BytesIO(data.getvalue()), SIZE * SS)
        face.set_variation_by_axes([weight])
        advance = 0.6 * SIZE * SS
        left = (N - advance * STRETCH) / 2
        for c in font.getBestCmap():
            if c <= 0x20 or c in out or 0x7F <= c <= 0xA0 or 0x300 <= c < 0x370 or c > 0xFFFF:
                continue
            if 0x2190 <= c < 0x2600:       # arrows, borders and blocks are drawn below
                continue
            im = Image.new("L", (2 * N, N))
            ImageDraw.Draw(im).text((SS, BASELINE * SS), chr(c), font=face, fill=255, anchor="ls")
            out[c] = im.transform((N, N), Image.AFFINE, (1 / STRETCH, 0, SS - left / STRETCH, 0, 1, 0),
                                  Image.BICUBIC)
    return out


def border(arms: str, style, rounded=True) -> Image.Image:
    """Lines from the cell centre to the sides named in `arms` (l r u d)."""
    width, alpha = style
    im = Image.new("L", (N, N))
    d = ImageDraw.Draw(im)
    c, h = N / 2, width * SS / 2
    if rounded and len(arms) == 2 and arms not in ("lr", "ud"):
        r = 6 * SS                                    # corner: a quarter ring and two straight ends
        x = c + r if "r" in arms else c - r
        y = c + r if "d" in arms else c - r
        d.ellipse((x - r - h, y - r - h, x + r + h, y + r + h), fill=alpha)
        d.ellipse((x - r + h, y - r + h, x + r - h, y + r - h), fill=0)
        keep = Image.new("L", (N, N))
        ImageDraw.Draw(keep).rectangle((min(x, x - r * 2 if "r" in arms else x), min(y, y - r * 2 if "d" in arms else y),
                                        x if "r" in arms else N * 2, y if "d" in arms else N * 2), fill=255)
        im = Image.composite(im, Image.new("L", (N, N)), keep)
        d = ImageDraw.Draw(im)
        d.rectangle((x, c - h, N, c + h - 1) if "r" in arms else (0, c - h, x, c + h - 1), fill=alpha)
        d.rectangle((c - h, y, c + h - 1, N) if "d" in arms else (c - h, 0, c + h - 1, y), fill=alpha)
        return im
    for a in arms:
        d.rectangle({"l": (0, c - h, c + h - 1, c + h - 1), "r": (c - h, c - h, N, c + h - 1),
                     "u": (c - h, 0, c + h - 1, c + h - 1), "d": (c - h, c - h, c + h - 1, N)}[a], fill=alpha)
    return im


def shape(*polygons, alpha=255) -> Image.Image:
    im = Image.new("L", (N, N))
    for p in polygons:
        ImageDraw.Draw(im).polygon([(x * SS, y * SS) for x, y in p], fill=alpha)
    return im


def box(x0, y0, x1, y1, alpha=255) -> Image.Image:
    im = Image.new("L", (N, N))
    ImageDraw.Draw(im).rectangle((x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1), fill=alpha)
    return im


def symbols() -> dict[int, Image.Image]:
    s = {" ": Image.new("L", (N, N))}
    light = {"─": "lr", "│": "ud", "┌": "rd", "┐": "ld", "└": "ru", "┘": "lu",
             "├": "udr", "┤": "udl", "┬": "lrd", "┴": "lru", "┼": "lrud"}
    double = {"═": "lr", "║": "ud", "╔": "rd", "╗": "ld", "╚": "ru", "╝": "lu",
              "╠": "udr", "╣": "udl", "╦": "lrd", "╩": "lru", "╬": "lrud", "╟": "udr", "╢": "udl"}
    heavy = {"━": "lr", "┃": "ud", "┳": "lrd", "┻": "lru", "╋": "lrud", "┏": "rd", "┓": "ld", "┗": "ru", "┛": "lu"}
    for chars, style in ((light, THIN), (double, DOUBLE), (heavy, HEAVY)):
        for ch, arms in chars.items():
            s[ch] = border(arms, style)
    s["╂"] = Image.composite(border("ud", HEAVY), border("lr", HEAVY), border("ud", HEAVY))
    s["┊"] = Image.new("L", (N, N))
    for y in (1, 5, 9, 13):
        ImageDraw.Draw(s["┊"]).rectangle((7.3 * SS, y * SS, 8.7 * SS, (y + 2) * SS), fill=140)
    # blocks fill the cell exactly
    s["█"] = box(0, 0, 16, 16)
    for i, ch in enumerate("▏▎▍▌▋▊▉", 1):
        s[ch] = box(0, 0, 2 * i, 16)
    for i, ch in enumerate("▁▂▃▄▅▆▇", 1):
        s[ch] = box(0, 16 - 2 * i, 16, 16)
    s["▀"], s["▐"] = box(0, 0, 16, 8), box(8, 0, 16, 16)
    s["░"], s["▒"], s["▓"] = box(0, 0, 16, 16, 40), box(0, 0, 16, 16, 90), box(0, 0, 16, 16, 170)
    s["▮"] = box(3, 2, 13, 14)
    s["▲"], s["▼"] = shape([(8, 3.5), (13.5, 12), (2.5, 12)]), shape([(8, 12.5), (13.5, 4), (2.5, 4)])
    s["►"] = s["▶"] = shape([(12.5, 8), (4, 2.5), (4, 13.5)])
    s["◄"] = s["◀"] = shape([(3.5, 8), (12, 2.5), (12, 13.5)])
    right = [(2, 7), (8.6, 7), (8.6, 3), (14, 8), (8.6, 13), (8.6, 9), (2, 9)]
    left = [(16 - x, y) for x, y in right]
    s["➡"] = s["→"] = shape(right)
    s["⬅"] = s["←"] = shape(left)
    s["↑"] = s["⬆"] = shape([(y, x) for x, y in left])
    s["↓"] = s["⬇"] = shape([(y, x) for x, y in right])
    s["↯"] = shape([(9.5, 1.5), (3.5, 9), (7.5, 9), (6.3, 14.5), (12.5, 6.6), (8.4, 6.6)])
    return {ord(k): v for k, v in s.items()}


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    regular, bold = ({**letters(Path(sys.argv[1]), weight), **symbols()} for weight in (REGULAR, BOLD))
    points = sorted(regular)
    data = GLYPH_MAGIC + struct.pack(f"<I{len(points)}H", len(points), *points)
    data += b"".join(im[c].resize((CELL, CELL), Image.BOX).tobytes() for c in points for im in (regular, bold))
    GLYPHS.write_bytes(zlib.compress(data, 9))
    print(f"{GLYPHS}: {len(points)} glyphs, {GLYPHS.stat().st_size} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
