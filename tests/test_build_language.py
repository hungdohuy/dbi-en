"""Run with: python -m unittest discover -s tests"""

from __future__ import annotations

import contextlib
import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import build_language as bl  # noqa: E402

VERSION_LINE = "{}-{} FW:{}{} SDK:{}"


def lookup(table: bytes, text: str) -> str | None:
    """Find a string through the hash index, the way the loader in DBI.nro does."""
    count, size, o_off, t_off = struct.unpack_from("<4I", table, 12)
    index = bl.HEADER_SIZE + count * size
    buckets = struct.unpack_from("<I", table, index)[0]
    key = text.encode()
    slot = bl.fnv1a(key) & (buckets - 1)
    while entry := struct.unpack_from("<I", table, index + 4 + 4 * slot)[0]:
        at = bl.HEADER_SIZE + (entry - 1) * size
        o_len, t_len = struct.unpack_from("<HH", table, at)
        if table[at + o_off:at + o_off + o_len] == key:
            return table[at + t_off:at + t_off + t_len].decode()
        slot = (slot + 1) & (buckets - 1)
    return None


class ShippedLanguages(unittest.TestCase):
    def test_every_language_is_valid_and_shows_its_code(self):
        self.assertIn("en", bl.languages())
        for lang in bl.languages():
            with self.subTest(lang):
                pairs = bl.load_language(lang)   # raises on duplicates and broken fields
                self.assertEqual(pairs[VERSION_LINE], "{}-" + lang + "{:.0} FW:{}{} SDK:{}")

    def test_server_categories_are_merged(self):
        self.assertEqual(bl.load_language("en")["3. Все Игры"], "3. All games")

    def test_every_string_is_found_in_the_table(self):
        for lang in bl.languages():
            pairs, _ = bl.with_fallback(lang)
            table = bl.build_table(pairs)
            for original, translation in pairs.items():
                if original != translation:
                    self.assertEqual(lookup(table, original), translation)
            self.assertIsNone(lookup(table, "нет в словаре"))


class Rules(unittest.TestCase):
    def test_fields_must_match(self):
        self.assertIsNone(bl.problem("Файл {} из {:d}", "File {} of {:d}"))
        self.assertIsNone(bl.problem("{}-{}", "{}-en{:.0}"))
        self.assertIsNotNone(bl.problem("Файл {}", "File"))
        self.assertIsNotNone(bl.problem("{} из {:d}", "{:d} of {}"))

    def test_partial_language_falls_back_to_english(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "en.csv").write_text("original,translation\nДа,Yes\nНет,No\n", encoding="utf-8")
            (root / "xx.csv").write_text("original,translation\nДа,Si\nНет,\n", encoding="utf-8")
            with mock.patch.object(bl, "TRANSLATIONS", root):
                self.assertEqual(bl.with_fallback("xx"), ({"Да": "Si", "Нет": "No"}, 1))

    def test_command_line(self):
        with tempfile.TemporaryDirectory() as td, contextlib.redirect_stdout(io.StringIO()), \
                contextlib.redirect_stderr(io.StringIO()) as err:
            self.assertEqual(bl.main(["--out", td]), 0)
            table = (Path(td) / "en/switch/DBI/translation.bin").read_bytes()
            self.assertEqual(lookup(table, "Выход"), "Exit")
            self.assertEqual(bl.main(["--out", td, "--lang", "nope"]), 1)
            self.assertIn("unknown language", err.getvalue())

    def test_unknown_nro_is_rejected(self):
        try:
            import keystone, capstone, zstandard  # noqa: F401, E401
        except ImportError:
            self.skipTest("needs requirements.txt")
        with tempfile.TemporaryDirectory() as td, contextlib.redirect_stdout(io.StringIO()), \
                contextlib.redirect_stderr(io.StringIO()) as err:
            nro = Path(td) / "DBI.nro"
            nro.write_bytes(b"not DBI")
            self.assertEqual(bl.main(["--nro", str(nro), "--out", td]), 1)
            self.assertIn("supported pristine DBI releases", err.getvalue())
            self.assertFalse((Path(td) / "en/switch/DBI/DBI.nro").exists())


if __name__ == "__main__":
    unittest.main()
