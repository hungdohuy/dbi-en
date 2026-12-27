"""Run with: python -m unittest discover -s tests"""

from __future__ import annotations

import os
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import theme as th  # noqa: E402

try:
    import keystone  # noqa: F401
except ImportError:
    keystone = None

NRO_921 = os.environ.get("DBI_921_NRO")   # the DBI.nro of the DBIPatcher release


def contrast(a: str, b: str) -> float:
    def luminance(color):
        parts = [v / 255 for v in bytes.fromhex(color)]
        parts = [v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4 for v in parts]
        return sum(w * v for w, v in zip((0.2126, 0.7152, 0.0722), parts))
    low, high = sorted((luminance(a), luminance(b)))
    return (high + 0.05) / (low + 0.05)


class Themes(unittest.TestCase):
    def test_text_is_readable(self):
        self.assertIn("midnight", th.themes())
        for name in th.themes():
            theme = th.load_theme(name)
            text, back = theme["text"], theme["background"]
            pairs = [(text[c], back[b]) for b in ("blue", "black", "popup", "cursor")
                     for c in ("text", "white", "red", "green", "yellow", "orange", "cyan", "magenta")]
            pairs += [(text[c], back[b]) for b in ("text", "white") for c in ("blue", "black", "popup")]
            for front, behind in pairs:
                with self.subTest(theme=name, text=front, background=behind):
                    self.assertGreaterEqual(contrast(front, behind), 4)

    def test_payload(self):
        glyphs = th.load_glyphs()
        for c in "AzЖяéệ─│┌╔█➡":
            self.assertEqual(len(glyphs[ord(c)]), 512)
        self.assertNotIn(ord("漢"), glyphs)            # DBI's own glyph stays
        self.assertEqual(glyphs[ord("█")], b"\xff" * 512)
        data = th.payload(th.load_theme("midnight"), glyphs)
        self.assertEqual(len(data) % 0x1000, 0)
        number = struct.unpack_from("<H", data, th.INDEX + 2 * ord("A"))[0]
        at = th.BITMAPS + 512 * number
        self.assertEqual(data[at:at + 512], glyphs[ord("A")])
        self.assertEqual(struct.unpack_from("<H", data, th.INDEX + 2 * ord("漢"))[0], 0)

    @unittest.skipUnless(keystone, "needs requirements.txt")
    def test_renderer_fits_and_other_files_are_rejected(self):
        from dbi_translate.asm import assemble
        self.assertLessEqual(th.FREE + len(assemble(th.renderer(0x1274000), th.FREE)), th.CAVE_END)
        with self.assertRaises(th.ThemeError):
            th.apply_theme(bytes(0x1000000), th.load_theme("midnight"), th.load_glyphs())

    @unittest.skipUnless(keystone and NRO_921, "set DBI_921_NRO")
    def test_only_the_hooks_change(self):
        old = Path(NRO_921).read_bytes()
        new = th.apply_theme(old, th.load_theme("midnight"), th.load_glyphs())
        size, bss = struct.unpack_from("<I", old, 0x18)[0], struct.unpack_from("<I", old, 0x38)[0]
        allowed = [(0x18, 0x1C), (0x34, 0x3C), (th.DRAW_HOOK, th.DRAW_HOOK + 4),
                   (th.CURSOR_FN, th.CURSOR_FN + 12), (th.FREE, th.CAVE_END)]
        restored = bytearray(new[:size])
        for a, b in allowed:
            restored[a:b] = old[a:b]
        self.assertEqual(restored, old[:size])
        self.assertFalse(any(new[size:size + bss]))
        self.assertEqual(new[struct.unpack_from("<I", new, 0x18)[0]:], old[size:])
        with self.assertRaises(th.ThemeError):
            th.apply_theme(new, th.load_theme("midnight"), th.load_glyphs())


if __name__ == "__main__":
    unittest.main()
