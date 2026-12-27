"""Give DBI 921 a new look: smooth text, thin rounded borders and a colour theme.

DBI draws every screen as a grid of 80x45 cells of 16x16 pixels, all through one function.
`apply_theme` redirects the drawing step of that function to a small renderer that
  - replaces DBI's colours, separately for text and for backgrounds, and
  - blends an 8-bit glyph instead of copying a 1-bit one, where the theme font has the character
    (Chinese, Japanese, Korean, button icons, ... keep DBI's own glyphs).
What DBI writes into the cells, and everything else it does, stays the same.

The renderer goes into the free end of the translation runtime's code cave. Its data goes after
the program's memory image: the .data segment is extended over the (zero) .bss up to a new page,
so no existing address moves.
"""

from __future__ import annotations

import json
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
THEMES = ROOT / "themes"
sys.path.insert(0, str(ROOT / "vendor"))

GLYPHS = THEMES / "glyphs.dat"
GLYPH_MAGIC = b"DBIGLYPH"

# DBI 921 (file offsets)
CAVE_END = 0x94FD5C + 5208
FREE = 0x950FD8              # after the translation runtime (it ends at 0x950FD0)
DRAW_HOOK = 0x1B1114         # in draw_cell, after blinking is resolved: w2 = text, w3 = background,
DRAW_INSN = 0xB94292A0       # x1 = cell, x21 = console, w22/w20 = column/row.  LDR W0,[X21,#0x290]
DRAW_DONE = 0x1B11C0         # unlock and return
CURSOR_FN = 0x1B00CC         # picks the cursor colour code: black, or blue when the background is black
CURSOR_CODE = b"\x1b[46m\0"  # a colour DBI does not use, so a theme can tell the cursor from black

# payload layout
TABLE_SIZE = 48              # colour pairs per table
FG_TABLE, BG_TABLE, CURSOR_STR = 0x000, 0x200, 0x400
INDEX, BITMAPS = 0x1000, 0x21000

# colours DBI uses, by the names that the theme files use
SOURCE = {
    "black": "000000", "dark_red": "800000", "dark_green": "008000", "dark_yellow": "808000",
    "blue": "000080", "dark_magenta": "800080", "cursor": "008080", "text": "C0C0C0",
    "dim": "808080", "red": "FF0000", "green": "00FF00", "yellow": "FFFF00", "bright_blue": "0000FF",
    "magenta": "FF00FF", "cyan": "00FFFF", "white": "FFFFFF",
    "faint_red": "400000", "faint_green": "004000", "faint_yellow": "404000", "faint_blue": "000040",
    "faint_magenta": "400040", "faint_cyan": "004040", "faint": "606060",
    "popup": "0D686B", "lime": "32CD32", "orange": "FF8000",
    "grey_80": "505050", "grey_140": "8C8C8C", "grey_200": "C8C8C8", "grey_220": "DCDCDC",
}


class ThemeError(Exception):
    """The theme or the NRO cannot be used."""


def bgr(rgb: str) -> int:
    """RRGGBB -> the 0x00BBGGRR word of DBI's frame buffer."""
    if not re.fullmatch(r"#?[0-9A-Fa-f]{6}", rgb):
        raise ThemeError(f"bad colour {rgb!r}")
    r, g, b = bytes.fromhex(rgb.lstrip("#"))
    return b << 16 | g << 8 | r


def themes() -> list[str]:
    return sorted(p.stem for p in THEMES.glob("*.json"))


def load_theme(name: str) -> dict[str, dict[str, str]]:
    if name not in themes():
        raise ThemeError(f"unknown theme {name!r}; available: {', '.join(themes())}")
    theme = json.loads((THEMES / f"{name}.json").read_text(encoding="utf-8"))
    for part in ("text", "background"):
        unknown = set(theme.get(part, {})) - set(SOURCE)
        if part not in theme or unknown:
            raise ThemeError(f"{name}.json: bad {part!r} colours {sorted(unknown)}")
    return theme


def color_table(colors: dict[str, str]) -> bytes:
    out = b"".join(struct.pack("<II", bgr(SOURCE[k]), bgr(v)) for k, v in colors.items())
    if len(colors) > TABLE_SIZE:
        raise ThemeError("too many colours")
    # unused pairs map a value that no colour has
    return out.ljust(TABLE_SIZE * 8, b"\xff")


def load_glyphs(path: Path = GLYPHS) -> dict[int, bytes]:
    """{codepoint: 512 coverage bytes, regular then bold}. The file is zlib data of magic,
    u32 count, count u16 codepoints, and the bitmaps."""
    data = zlib.decompress(path.read_bytes())
    if data[:8] != GLYPH_MAGIC:
        raise ThemeError(f"{path}: not a glyph file")
    n = struct.unpack_from("<I", data, 8)[0]
    points = struct.unpack_from(f"<{n}H", data, 12)
    at = 12 + 2 * n
    return {c: data[at + 512 * i:at + 512 * (i + 1)] for i, c in enumerate(points)}


def payload(theme: dict, glyphs: dict[int, bytes]) -> bytes:
    out = bytearray(BITMAPS + 512 * (len(glyphs) + 1))
    for at, part in ((FG_TABLE, "text"), (BG_TABLE, "background")):
        table = color_table(theme[part])
        out[at:at + len(table)] = table
    out[CURSOR_STR:CURSOR_STR + len(CURSOR_CODE)] = CURSOR_CODE
    for i, (c, bitmap) in enumerate(sorted(glyphs.items()), 1):   # number 0 = no glyph
        struct.pack_into("<H", out, INDEX + 2 * c, i)
        out[BITMAPS + 512 * i:BITMAPS + 512 * (i + 1)] = bitmap
    return bytes(out.ljust(len(out) + 0xFFF & ~0xFFF, b"\0"))


def renderer(data_addr: int):
    """The hook at DRAW_HOOK. Free registers: all caller-saved ones, and x30 (saved by DBI)."""
    I, L = (lambda s: ("I", s)), (lambda s: ("L", s))
    return [
        ("ADRP", 16, data_addr),
        I(f"add x13, x16, #{FG_TABLE:#x}"), I("mov w14, w2"), I("bl {remap}"), I("mov w2, w14"),
        I(f"add x13, x16, #{BG_TABLE:#x}"), I("mov w14, w3"), I("bl {remap}"), I("mov w3, w14"),
        I("ldr w0, [x1]"), I("and w0, w0, #0xffff"),
        I(f"add x13, x16, #{INDEX:#x}"), I("ldrh w13, [x13, w0, uxtw #1]"),
        I("cbnz w13, {smooth}"),
        I("ldr w0, [x21, #0x290]"), I(f"b {DRAW_HOOK + 4:#x}"),   # DBI's own 1-bit glyph

        L("remap"),   # w14 = colour, x13 = table -> w14 = theme colour, or unchanged
        I(f"mov w15, #{TABLE_SIZE}"),
        L("next"),
        I("ldp w17, w0, [x13], #8"), I("cmp w17, w14"), I("b.eq {found}"),
        I("subs w15, w15, #1"), I("b.ne {next}"), I("ret"),
        L("found"), I("mov w14, w0"), I("ret"),

        L("smooth"),
        I("ldr w12, [x1, #0xc]"),                      # 1 = bold, 8 = underlined, 0x100 = struck out
        I("bfi w13, w12, #31, #1"), I("ror w13, w13, #31"),        # number * 2 + bold
        I("add x13, x16, x13, lsl #8"), I(f"add x13, x13, #{BITMAPS >> 12:#x}, lsl #12"),
        I("ldr w8, [x21, #0x290]"), I("ldr x4, [x21, #0x288]"),    # pixels per line, frame buffer
        I("madd w9, w20, w8, w22"), I("lsl w9, w9, #4"),
        I("add x4, x4, w9, uxtw #2"), I("sub w8, w8, #16"), I("mov w9, #0"),
        I("and w5, w2, #0xff00ff"), I("and w6, w3, #0xff00ff"),
        I("and w10, w2, #0xff00"), I("and w11, w3, #0xff00"),
        L("row"),
        I("mov w15, #16"),
        I("tbz w12, #3, {strike}"), I("cmp w9, #14"), I("b.eq {line}"),
        L("strike"),
        I("tbz w12, #8, {pixel}"), I("cmp w9, #8"), I("b.eq {line}"),
        L("pixel"),
        I("ldrb w0, [x13], #1"), I("mov w1, w3"), I("cbz w0, {store}"),
        I("add w0, w0, w0, lsr #7"), I("mov w14, #256"), I("sub w14, w14, w0"),
        I("mul w1, w6, w14"), I("madd w1, w5, w0, w1"), I("lsr w1, w1, #8"), I("and w1, w1, #0xff00ff"),
        I("mul w17, w11, w14"), I("madd w17, w10, w0, w17"), I("lsr w17, w17, #8"), I("and w17, w17, #0xff00"),
        I("orr w1, w1, w17"),
        L("store"),
        I("str w1, [x4], #4"), I("subs w15, w15, #1"), I("b.ne {pixel}"),
        L("row_end"),
        I("add x4, x4, w8, uxtw #2"), I("add w9, w9, #1"), I("cmp w9, #16"), I("b.ne {row}"),
        I(f"b {DRAW_DONE:#x}"),
        L("line"),
        I("add x13, x13, #16"),
        L("line_pixel"),
        I("str w2, [x4], #4"), I("subs w15, w15, #1"), I("b.ne {line_pixel}"), I("b {row_end}"),
    ]


def apply_theme(nro: bytes, theme: dict, glyphs: dict[int, bytes]) -> bytes:
    """Return the NRO of DBI 921 (already patched for translation) with the theme."""
    from dbi_translate.asm import assemble, enc_adrp, enc_b

    word = lambda at: struct.unpack_from("<I", nro, at)[0]
    size, bss = word(0x18), word(0x38)
    data_off, data_size = word(0x30), word(0x34)
    if nro[0x10:0x14] != b"NRO0" or data_off + data_size != size:
        raise ThemeError("not an NRO")
    if (word(DRAW_HOOK) != DRAW_INSN or nro[CURSOR_FN:CURSOR_FN + 12] != struct.pack("<3I", *cursor_insns())
            or any(nro[FREE:CAVE_END])):
        raise ThemeError("themes need DBI 921, and this file is another version or already has a theme")

    image_end = size + bss
    if image_end & 0xFFF:
        raise ThemeError("the memory image does not end on a page")
    code = assemble(renderer(image_end), FREE)
    if FREE + len(code) > CAVE_END:
        raise ThemeError(f"the renderer does not fit ({len(code)} bytes)")
    extra = payload(theme, glyphs)

    out = bytearray(nro[:size]) + bytes(bss) + extra
    out[FREE:FREE + len(code)] = code
    struct.pack_into("<I", out, DRAW_HOOK, enc_b(DRAW_HOOK, FREE))
    # always the "[46m" of the payload: no mode test, and x20 = that string
    struct.pack_into("<3I", out, CURSOR_FN, 0xD503201F, enc_adrp(CURSOR_FN + 4, image_end, 20),
                     0x91000000 | CURSOR_STR << 10 | 20 << 5 | 20)
    struct.pack_into("<I", out, 0x18, len(out))                    # NRO size
    struct.pack_into("<I", out, 0x34, len(out) - data_off)         # .data size
    struct.pack_into("<I", out, 0x38, 0)                           # .bss is part of .data now
    return bytes(out) + nro[size:]                                 # icon, title and RomFS


def cursor_insns() -> tuple[int, int, int]:
    """tbz w0,#0,+0x3c / adrp x20,0xbe6000 / add x20,x20,#0x4a0"""
    from dbi_translate.asm import enc_adrp
    return 0x36000000 | (0x3C >> 2) << 5, enc_adrp(CURSOR_FN + 4, 0xBE6000, 20), 0x91000000 | 0x4A0 << 10 | 20 << 5 | 20
