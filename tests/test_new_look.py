"""Run with: python -m unittest discover -s tests"""

from __future__ import annotations

import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import build_language as bl  # noqa: E402
import new_look as nl  # noqa: E402

NRO_921 = os.environ.get("DBI_921_NRO")   # the DBI.nro of the DBIPatcher release


def contrast(a: str, b: str) -> float:
    def luminance(color):
        parts = [v / 255 for v in bytes.fromhex(color)]
        parts = [v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4 for v in parts]
        return sum(w * v for w, v in zip((0.2126, 0.7152, 0.0722), parts))
    low, high = sorted((luminance(a), luminance(b)))
    return (high + 0.05) / (low + 0.05)


def made(theme: str = "midnight") -> bytes:
    return nl.assets(nl.load_theme(theme), "Crate", bl.menu_texts())


class Parts(unittest.TestCase):
    def test_text_is_readable(self):
        self.assertIn("midnight", nl.themes())
        for name in nl.themes():
            t = nl.load_theme(name)
            pairs = [(t[c], t[b]) for b in ("bg", "panel", "card", "select")
                     for c in ("text", "red", "yellow", "green", "cyan", "blue", "magenta")]
            pairs += [(t["muted"], t[b]) for b in ("bg", "panel", "card")]
            pairs += [(t["on_accent"], t["accent"]), (t["select_text"], t["select"])]
            for front, behind in pairs:
                with self.subTest(theme=name, text=front, background=behind):
                    self.assertGreaterEqual(contrast(front, behind), 4.5)

    def test_menu_icons_match_the_translation(self):
        texts = set(bl.load_language("en").values())
        for text in nl.menu_icons():
            with self.subTest(text=text):
                self.assertTrue({text, text + "..."} & {t.strip() for t in texts})

    def test_assets(self):
        data = made()
        index, bits, faces = struct.unpack_from("<III", data, 4)
        self.assertEqual((data[:4], faces, index % 4, bits % 4), (b"UI01", 8, 0, 0))
        for c in "AzЖяéệ…":
            self.assertTrue(struct.unpack_from("<H", data, index + 2 * ord(c))[0], c)
        self.assertLess(nl.ASSETS_AT + len(data), nl.MEMORY_AT)

    def test_code_is_built_for_the_same_addresses(self):
        script = (nl.UI / "ui.ld").read_text()
        for address in (nl.CODE, nl.PATHS_AT, nl.ASSETS_AT, nl.MEMORY_AT, nl.MEMORY_AT + nl.MEMORY):
            self.assertIn(f"{address:#x}", script)
        code = (nl.UI / "ui.dat").read_bytes()
        self.assertLessEqual(len(code), nl.PATHS_AT - nl.CODE)
        for entry in range(8):
            self.assertEqual(struct.unpack_from("<I", code, 4 * entry)[0] >> 26, 5)      # a jump

    def test_tile(self):
        icon = (nl.UI / "icon.jpg").read_bytes()
        at = icon.index(b"\xff\xc0")                 # baseline; the homebrew menu cannot show other kinds
        self.assertEqual(struct.unpack_from(">HH", icon, at + 5), (256, 256))

    def test_name_and_tile_are_replaced(self):
        nacp = bytearray(0x4000)
        for language in (0, 1):
            nacp[0x300 * language:0x300 * language + 3] = b"DBI"
            nacp[0x300 * language + 0x200:0x300 * language + 0x203] = b"-me"
        parts, body, head = (b"old", bytes(nacp), b"romfs"), b"", b"ASET\0\0\0\0"
        for part in parts:
            head += struct.pack("<QQ", 56 + len(body), len(part))
            body += part
        new = nl.rename(head + body, "Crate", b"new icon")
        icon, meta, romfs = (new[o:o + n] for o, n in (struct.unpack_from("<QQ", new, 8 + 16 * i) for i in range(3)))
        self.assertEqual((icon, romfs), (b"new icon", b"romfs"))
        self.assertEqual((meta[:6], meta[0x200:0x203], meta[0x300:0x306]), (b"Crate\0", b"-me", b"Crate\0"))
        self.assertEqual(meta[0x600:], bytes(nacp[0x600:]))

    def test_folder(self):
        self.assertEqual((nl.folder("Crate"), nl.folder("My: App/2")), ("Crate", "My App2"))
        for name in ("DBI", "dbi", "", "..", "Ящик"):
            with self.subTest(name=name), self.assertRaises(nl.LookError):
                nl.folder(name)

    def test_the_app_calls_itself_by_its_name(self):
        new = bl.renamed({"Выйти из DBI  : ": "Exit DBI                : ", "Ярлык для DBI...": "Shortcut for DBI...",
                          "Обновить DBI": "Update DBI", "Установка через DBIbackend": "Install via DBIbackend"}, "Crate")
        self.assertEqual(list(new.values()), ["Exit Crate              : ", "Shortcut for Crate...", "Update DBI", "Install via DBIbackend"])

    def test_other_files_are_rejected(self):
        with self.assertRaises(nl.LookError):
            nl.apply(bytes(0x1000000), nl.load_theme("midnight"), "Crate", {})


@unittest.skipUnless(shutil.which("gcc"), "needs gcc")
class Drawing(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.folder.cleanup)
        cls.host = Path(cls.folder.name) / "ui_host"
        cls.assets = Path(cls.folder.name) / "assets"
        cls.assets.write_bytes(made())
        subprocess.run(["gcc", "-O1", "-g", "-w", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        "-o", cls.host, ROOT / "tests" / "ui_host.c"], check=True)

    def run_host(self, *args) -> str:
        done = subprocess.run([self.host, self.assets, *map(str, args)], capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr[:3000])
        return done.stdout

    def test_any_screen_is_drawn_without_memory_errors(self):
        self.assertEqual(self.run_host("fuzz", 200), "ok\n")

    def test_a_touch_goes_to_the_row_under_it(self):
        rows = ["┌" + "─" * 78 + "┐", "│" + " " * 78 + "│", "│" + "Main menu".center(78) + "│", "│" + " " * 78 + "│",
                "├" + "─" * 78 + "┤", "│" + " " * 78 + "│"]
        rows += ["│ " + text.ljust(77) + "│" for text in ("Browse SD card", "Installed games", "Tools")]
        rows += ["│" + " " * 78 + "│"] * (35 - len(rows)) + ["└" + "─" * 78 + "┘"]
        grid = Path(self.folder.name) / "grid"
        grid.write_bytes(b"".join(struct.pack("<4I", ord(c), 0xFFFFFF, 0 if y == 6 and 0 < x < 79 else 0x800000, 0)
                                  for y, row in enumerate(rows) for x, c in enumerate(row)))
        found = [int(self.run_host("touch", grid, 100, y).split()[1]) for y in (100, 144, 188)]
        self.assertEqual(found, [6, 7, 8])


    def test_the_page_of_the_ftp_server(self):
        # a QR code, or at least its corners; DBI writes the address above it, which then moves out of the list
        n, address = 25, "ftp://192.168.100.150:5000/"
        def dark(x, y):
            i, j = min(x, n - 1 - x), min(y, n - 1 - y)
            ring = min(i, j, 6 - max(i, j))
            return ring in (0, 2, 3) if i < 8 and j < 8 and not (x > 12 and y > 12) else (x * 7 + y * 3) % 5 < 2
        def page(lines):
            rows = ["┌" + "─" * 78 + "┐", "", "FTP server (press B to stop)".center(78), "", "├" + "─" * 78 + "┤"] + lines
            rows = [r if r[:1] in "┌├" and r else "│" + r.ljust(78) + "│" for r in rows + [""] * (35 - len(rows))] + ["└" + "─" * 78 + "┘"]
            return b"".join(struct.pack("<4I", ord(c), 0xFFFFFF, 0x800000, 0) for row in rows for c in row)
        code = [" " * 9 + "".join("█" if dark(x, y) else " " for x in range(n)) for y in range(n)]
        files = [Path(self.folder.name) / name for name in ("first", "second", "third", "shot")]
        files[0].write_bytes(page(["FTP server address: " + address, "", "", " " * 10 + "Install games (SD Card)"]))
        files[1].write_bytes(page(["", " " * 10 + "Install games (SD Card)", ""] + code))
        self.assertEqual(self.run_host("server", files[3], *files[:2]), address + "\n")
        shot, size = files[3].read_bytes(), 460 // (n + 8)
        def pixel(x, y):
            return shot[4 * (y * 1280 + x):][:3]
        for y in range(-4, n + 4):                       # square dots, dark on white, with an empty edge around them
            for x in range(-4, n + 4):
                inside = 0 <= x < n and 0 <= y < n
                want = b"\0\0\0" if inside and dark(x, y) else b"\xff\xff\xff"
                place = 48 + (x + 4) * size + size // 2, 92 + (y + 4) * size + size // 2
                self.assertEqual(pixel(*place), want, (x, y))
        # the list of received files pushes the code up: what is left of it goes away
        files[2].write_bytes(page(code[9:] + ["game.nca : [OK]", "Game installation completed"]))
        white = b"\xff\xff\xff\0" * 20
        self.assertIn(white, shot)
        self.run_host("server", files[3], *files[:3])
        self.assertNotIn(white, files[3].read_bytes())


@unittest.skipUnless(NRO_921, "set DBI_921_NRO")
class RealFile(unittest.TestCase):
    def test_only_the_planned_places_change(self):
        old = Path(NRO_921).read_bytes()
        new = nl.apply(old, nl.load_theme("midnight"), "Crate", bl.menu_texts())
        size, new_size = (struct.unpack_from("<I", d, 0x18)[0] for d in (old, new))
        places = {a for a in range(0, nl.RODATA_END, 4) if old[a:a + 4] != new[a:a + 4] and not nl.CODE <= a < nl.CODE_END}
        self.assertLess(max(places), 0x950200)
        moved = 2 * sum(len(starts) + len(ends) for _, _, starts, ends in nl.PATHS) + 5 * len(nl.COPIES) + 3
        self.assertEqual(len({a for a in places if a >= 0x80}), 23 + len(nl.VIEWER) + moved)
        self.assertEqual(old[nl.RODATA_END:size], new[nl.RODATA_END:size])             # DBI's data
        self.assertFalse(any(new[size:nl.IMAGE_END]))
        self.assertEqual(old[nl.FONT:nl.FONT + nl.FONT_SIZE], new[nl.FONT_AT:nl.FONT_AT + nl.FONT_SIZE])
        text, ro, data = (struct.unpack_from("<II", new, 0x20 + 8 * i) for i in range(3))
        self.assertEqual((text[0], text[1], ro[0] + ro[1], data[0] + data[1]), (0, ro[0], data[0], new_size))
        self.assertFalse(any(v % 0x1000 for v in text + ro + data))
        self.assertEqual(new[new_size:new_size + 4], b"ASET")
        paths = new[nl.PATHS_AT:nl.CODE_END].rstrip(b"\0").split(b"\0")
        self.assertEqual(paths, [b"sdmc:/switch/Crate/" + p for p in (b"saves/", b"dumps/", b"temp/", b"logs/", b"translation.bin")])
        with self.assertRaises(nl.LookError):
            nl.apply(new, nl.load_theme("midnight"), "Crate", {})


if __name__ == "__main__":
    unittest.main()
