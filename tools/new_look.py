"""The new look for DBI 921: another drawing code, font, icons, name and home menu tile.

DBI draws all its screens as a grid of text cells. ui/ui.c (compiled: ui/ui.dat) reads
that grid and draws a modern page from it. This module puts it into the DBI file:

- the place of DBI's own font becomes room for the code; the font moves to the end
- letters, icons, colours and the working memory also go to the end, so no address of
  DBI changes
- the functions of DBI which draw a cell or a picture, turn the screen around and show it
  are redirected; touches are translated back to DBI's grid
- DBI gets 36 rows instead of 45, so that its lists fit larger text
- the page of the FTP and HTTP server is drawn anew, because its address no longer fits there
- the result is an app of its own: DBI keeps its settings where it was started, and the
  few folders with a fixed place are moved from /switch/DBI to the folder of the new app
"""

from __future__ import annotations

import csv
import json
import re
from pathlib import Path
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
UI = ROOT / "ui"
THEMES = ROOT / "themes"
COLOURS = ("bg", "panel", "card", "line", "text", "muted", "accent", "on_accent", "select", "select_text",
           "red", "yellow", "green", "cyan", "blue", "magenta")

ROWS = 36
# The text viewer has its page of 45 - 10 lines in many places: address, 1 where it is one less
VIEWER = [(0x57BCB4, 0), (0x57BF84, 1), (0x57BFE0, 0), (0x57C0C8, 0), (0x57C1A4, 0), (0x57C1CC, 0), (0x57C1EC, 1),
          (0x57C200, 0), (0x57C214, 0), (0x582684, 0), (0x58268C, 1), (0x58545C, 0), (0x5854BC, 0), (0x5854C8, 0),
          (0x585568, 1), (0x585680, 0), (0x585698, 0), (0x58600C, 0), (0x5862C4, 0)]
IMAGE_END = 0x1274000                   # end of DBI in memory
FONT, FONT_SIZE = 0xC14DB0, 0x9116B     # DBI's font, compressed
CODE, CODE_END = 0xC15000, 0xCA5000     # its place, now for our code
RODATA_END = 0xFA5000
FONT_AT = IMAGE_END
ASSETS_AT = 0x1306000                   # these two: also in ui/ui.ld
MEMORY_AT, MEMORY = 0x141E000, 0x400000
PRESENT, CELL, IMAGE, TOUCH, SCREEN, FILL, ROTATE, COPY = (CODE + 4 * i for i in range(8))     # ui/start.s

OLD_FOLDER = "/switch/DBI/"
PATHS_AT = 0xCA4C00                     # the new paths, after the code
# Fixed paths of DBI: the text, where code takes its address, where it takes its end
PATHS = [("saves/", 0xBE60D8, (0x18E154, 0x193098, 0x199730, 0x4880D8), (0x18E160, 0x19973C)),
         ("dumps/", 0xBE6768, (0x1CE7F8, 0x3FACF0, 0x41D4D0, 0x43422C, 0x488CA8, 0x4AD200, 0x5E3010, 0x691300, 0x692908, 0x69CF14),
          (0x3FACFC, 0x4AD208)),
         ("temp/", 0xBE6CF8, (0x1F5910,), (0x1F591C,)),
         ("logs/", 0xBEA470, (0x488498, 0x684574), (0x68457C,))]
# Three places copy "dumps" by themselves: its length, first part, second part (load and store of each)
COPIES = [(0x1CE7D0, 0x1CE800, 0x1CE808, 0x1CE804, 0x1CE814), (0x41D4B0, 0x41D4D8, 0x41D4E0, 0x41D4DC, 0x41D4F0),
          (0x5E2FF0, 0x5E3018, 0x5E3020, 0x5E301C, 0x5E302C)]

ICONS = 0x2600                          # icons take these places among the letters; ui.c uses the first ones by name
FIXED = ["folder", "corner-left-up", "package", "app-window", "file-text", "file-archive", "image", "book-open", "music", "file", "circle-check"]


class LookError(Exception):
    pass


def themes() -> list[str]:
    return sorted(p.stem for p in THEMES.glob("*.json"))


def load_theme(name: str) -> dict[str, str]:
    theme = json.loads((THEMES / f"{name}.json").read_text(encoding="utf-8"))
    if set(theme) != set(COLOURS):
        raise LookError(f"theme {name}: needs exactly these colours: {', '.join(COLOURS)}")
    return theme


def menu_icons() -> dict[str, str]:
    """English menu text -> name of the icon."""
    with open(UI / "icons.csv", encoding="utf-8", newline="") as f:
        return {row[0]: row[1] for row in csv.reader(f) if row}


def icon_names() -> list[str]:
    return FIXED + sorted(set(menu_icons().values()) - set(FIXED))


def text_hash(text: str) -> int:
    value = 0x811C9DC5
    for c in text:
        value = ((value ^ ord(c)) * 0x01000193) & 0xFFFFFFFF
    return value


def assets(theme: dict[str, str], name: str, named: dict[str, str]) -> bytes:
    """Font, colours and menu icons, in the format of `Assets` in ui.c. named: text -> icon."""
    data = zlib.decompress((UI / "glyphs.dat").read_bytes())
    limit, count, bits_size = struct.unpack_from("<III", data)
    faces = [struct.unpack_from("<HH", data, 12 + 4 * i) for i in range(8)]
    body = data[12 + 4 * 8:].ljust(limit * 2 + 8 * count * 12 + bits_size + 3 & ~3, b"\0")
    index = 16 + 8 * 8 + 4 * len(COLOURS) + 32 + 8
    tables, bits = index + limit * 2, index + limit * 2 + 8 * count * 12
    names = icon_names()
    table = b"".join(struct.pack("<II", text_hash(text), ICONS + names.index(icon)) for text, icon in named.items())
    head = b"UI01" + struct.pack("<III", index, bits, 8)
    head += b"".join(struct.pack("<HHI", *face, tables + i * count * 12) for i, face in enumerate(faces))
    head += b"".join(bytes.fromhex(theme[c]) + b"\0" for c in COLOURS)
    head += name.encode("ascii", "replace")[:31].ljust(32, b"\0") + struct.pack("<II", index + len(body), len(named))
    assert len(head) == index
    return head + body + table


def _branch(source: int, target: int, link: bool = False) -> int:
    return (0x94000000 if link else 0x14000000) | ((target - source) >> 2 & 0x3FFFFFF)


def _u32(data: bytes, at: int) -> int:
    return struct.unpack_from("<I", data, at)[0]


def folder(name: str) -> str:
    """The folder of the app on the SD card, in /switch."""
    found = re.sub(r"[^A-Za-z0-9 ._-]", "", name).strip(" .")[:32]
    if not found or found.lower() == "dbi":
        raise LookError(f"the name {name!r} gives no folder of its own; choose another one with Latin letters")
    return found


def _set_address(image: bytearray, at: int, old: int, new: int) -> None:
    """Change the address that adrp + add at `at` make."""
    adrp, add = _u32(image, at), _u32(image, at + 4)
    pages = (adrp >> 5 & 0x7FFFF) << 2 | adrp >> 29 & 3
    pages -= (pages & 0x100000) << 1                    # signed
    if adrp & 0x9F000000 != 0x90000000 or add & 0xFFC00000 != 0x91000000 or (at >> 12) + pages << 12 | add >> 10 & 0xFFF != old:
        raise LookError(f"unexpected code at {at:#x}")
    pages = (new >> 12) - (at >> 12)
    struct.pack_into("<II", image, at, adrp & 0x9F00001F | (pages & 3) << 29 | (pages >> 2 & 0x7FFFF) << 5,
                     add & 0xFFC003FF | (new & 0xFFF) << 10)


def move_folders(image: bytearray, name: str) -> None:
    base, at = f"sdmc:/switch/{folder(name)}/", PATHS_AT
    for file, old, starts, ends in PATHS + [("translation.bin", image.index(f"sdmc:{OLD_FOLDER}translation.bin".encode()), None, ())]:
        text, before = (base + file).encode(), f"sdmc:{OLD_FOLDER}{file}".encode()
        if image[old:old + len(before) + 1] != before + b"\0":
            raise LookError(f"unexpected text at {old:#x}")
        image[at:at + len(text) + 1] = text + b"\0"
        if starts is None:                              # the loader of translations: mov x0, length; adrp; add
            page = old >> 12
            starts = [a for a in range(old & ~3, old + 0x2000, 4) if _u32(image, a) == 0xD2800000 | len(before) << 5
                      and _u32(image, a + 4) == 0x90000001 | (page - (a + 4 >> 12) & 3) << 29 | (page - (a + 4 >> 12) >> 2 & 0x7FFFF) << 5]
            if len(starts) != 1:
                raise LookError("the loader of translations is not where it should be")
            struct.pack_into("<I", image, starts[0], 0xD2800000 | len(text) << 5)
            starts = [starts[0] + 4]
        for a in starts:
            _set_address(image, a, old, at)
        for a in ends:
            _set_address(image, a, old + len(before), at + len(text))
        if file == "dumps/":
            for length, load, store, load2, store2 in COPIES:
                if [_u32(image, a) for a in (length, load, store, load2, store2)] != [0xD28002E0, 0xA9400C22, 0xA9000C02, 0xF840F021, 0xF800F001]:
                    raise LookError(f"unexpected code at {length:#x}")
                for a, word in ((length, 0xD2800000 | len(text) << 5), (load, _branch(load, COPY, True)), *((a, 0xD503201F) for a in (store, load2, store2))):
                    struct.pack_into("<I", image, a, word)
        at += len(text) + 1


def rename(sections: bytes, name: str, icon: bytes) -> bytes:
    """Put another name and tile into the part of an NRO that the homebrew menu reads."""
    if sections[:4] != b"ASET":
        raise LookError("the file has no icon and name section")
    parts = [sections[o:o + n] for o, n in (struct.unpack_from("<QQ", sections, 8 + 16 * i) for i in range(3))]
    nacp = bytearray(parts[1])
    for language in range(16):
        if nacp[0x300 * language]:
            nacp[0x300 * language:0x300 * language + 0x200] = name.encode("utf-8")[:0x1FF].ljust(0x200, b"\0")
    parts[0], parts[1] = icon, bytes(nacp)
    head, body = b"ASET" + sections[4:8], b""
    for part in parts:
        head += struct.pack("<QQ", 56 + len(body), len(part))
        body += part
    return head + body


def apply(nro: bytes, theme: dict[str, str], name: str, named: dict[str, str]) -> bytes:
    size, bss = _u32(nro, 0x18), _u32(nro, 0x38)
    words = {                                           # what must be there, and what goes there
        0x1B0C34: (0x9424A07B, _branch(0x1B0C34, PRESENT, True)),
        0x1B1040: (None, _branch(0x1B1040, CELL)),
        0x1B0CC0: (0xA9BB7BFD, _branch(0x1B0CC0, IMAGE)),
        0x1B0E20: (0xA9BB7BFD, _branch(0x1B0E20, SCREEN)),
        0x1B0F20: (0xA9BB7BFD, _branch(0x1B0F20, FILL)),
        0x1B0C60: (_branch(0x1B0C60, 0x1B0740, True), _branch(0x1B0C60, ROTATE, True)),
        0x1B0978: (_branch(0x1B0978, 0x1B0740, True), 0xD503201F),      # not needed: each picture is drawn anew
        0x1B69A0: (None, _branch(0x1B69A0, TOUCH, True)),
        0x1B04F0: (0x1B037C42, 0x52805A02),             # mov w2, #720: the picture keeps its height
        0x34384: (0xF2C005A0, 0xF2C00000 | ROWS << 5),
        0x34428: (0xF2C005A0, 0xF2C00000 | ROWS << 5),
        0x67C178: (0xD28005A1, 0xD2800001 | ROWS << 5),
        0x679E44: (0x528005A4, 0x52800004 | ROWS << 5),
        0x677558: (0x52800580, 0x52800000 | ROWS - 1 << 5),
        0x6775CC: (0x52800580, 0x52800000 | ROWS - 1 << 5),
        0x679ED4: (0x52800581, 0x52800001 | ROWS - 1 << 5),
        **{at: (0x52800581, 0x52800001 | ROWS - 1 << 5) for at in (0x679F24, 0x679F5C, 0x679F70, 0x679F84, 0x679F98)},
    }
    page = FONT_AT - 0x1B0000 >> 12
    words[0x1B0160] = (None, 0x90000002 | (page & 3) << 29 | (page >> 2) << 5)      # adrp x2, font
    words[0x1B0164] = (0x9136C042, 0x91000042)                                      # add x2, x2, #0
    if size + bss != IMAGE_END or any(old is not None and _u32(nro, at) != old for at, (old, _) in words.items()):
        raise LookError("the new look needs DBI 921 without another look, and this file is something else")
    image = bytearray(nro[:size]) + bytes(IMAGE_END - size)
    image += nro[FONT:FONT + FONT_SIZE]
    image += bytes(ASSETS_AT - len(image)) + assets(theme, name, named)
    if len(image) > MEMORY_AT:
        raise LookError("the font is too large")
    image += bytes(MEMORY_AT - len(image))
    for at, less in VIEWER:
        old = _u32(nro, at)
        shift, mask = (5, 0xFFFF) if old & 0x1F800000 == 0x12800000 else (10, 0xFFF)      # mov, else add/sub/cmp
        if old >> shift & mask != 35 - less:
            raise LookError(f"unexpected code at {at:#x}")
        words[at] = (old, old & ~(mask << shift) | ROWS - 10 - less << shift)
    code = (UI / "ui.dat").read_bytes()
    if len(code) > PATHS_AT - CODE:
        raise LookError("the code is too large")
    image[CODE:CODE_END] = code.ljust(CODE_END - CODE, b"\0")
    for at, (_, new) in words.items():
        struct.pack_into("<I", image, at, new)
    move_folders(image, name)
    struct.pack_into("<I", image, 0x18, len(image))
    struct.pack_into("<6I", image, 0x20, 0, CODE_END, CODE_END, RODATA_END - CODE_END, RODATA_END, len(image) - RODATA_END)
    struct.pack_into("<I", image, 0x38, MEMORY)
    return bytes(image) + rename(nro[size:], name, (UI / "icon.jpg").read_bytes())
