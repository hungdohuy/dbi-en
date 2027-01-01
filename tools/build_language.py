#!/usr/bin/env python3
"""Build a translated DBI from an official (Russian) DBI.nro.

    python tools/build_language.py --nro DBI.nro              # English
    python tools/build_language.py --nro DBI.nro --lang en xx # several languages
    python tools/build_language.py --nro DBI.nro --theme midnight   # with a new look (DBI 921)
    python tools/build_language.py --lang en                  # only translation.bin

Every translations/<lang>.csv is a language. The output is one folder per language that
mirrors the SD card: <out>/<lang>/switch/DBI/{DBI.nro,translation.bin}. With a new look it
is an app of its own, beside DBI: <out>/<lang>/switch/Crate/{Crate.nro,translation.bin}.

DBI.nro is the same for every language: it is the official program with a loader that reads
sdmc:/switch/DBI/translation.bin. Without that file it runs in Russian as before.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TRANSLATIONS = ROOT / "translations"
THEMES = ROOT / "themes"
NAME = "Crate"                      # the app with the new look
# DBI 921 is only published already patched for translation, in the DBIPatcher release
PATCHED = {"c69e4fde1b26c7a1e520da31d3562ad5f10cf14af7ed29ee7f4adf5c838a2f85": "921"}
FALLBACK = "en"   # strings a language does not have yet are shown in English, not Russian

MAGIC = b"DBITRNS\x00"
TABLE_VERSION = 3
HEADER_SIZE = 0x20
RU_OFF = 4

FIELD_RE = re.compile(r"\{[^{}]*\}")
HIDDEN_FIELD = "{:.0}"   # consumes a string argument without showing it


class BuildError(Exception):
    """A translation or an input file cannot be used."""


# --- dictionaries ---------------------------------------------------------------------------

def unescape(text: str) -> str:
    """Expand the \\n, \\r, \\t and \\xHH escapes used in the CSV files."""
    text = text.replace("\\n", "\n").replace("\\r", "\r").replace("\\t", "\t")
    return re.sub(r"\\x([0-9a-fA-F]{2})", lambda m: chr(int(m.group(1), 16)), text)


def problem(original: str, translation: str) -> str | None:
    """Why this translation would break DBI, or None. DBI passes many strings to fmt, which
    throws when a field has another type than its argument, so the fields must stay in order."""
    want, got = FIELD_RE.findall(original), FIELD_RE.findall(translation)
    if len(want) != len(got) or any(g not in (w, HIDDEN_FIELD) for w, g in zip(want, got)):
        return f"fields {got} do not match {want}"
    return None


def read_csv(path: Path) -> dict[str, str]:
    """Read {original: translation}, skipping empty cells. Raises on a duplicate or bad row."""
    pairs: dict[str, str] = {}
    errors = []
    with path.open(encoding="utf-8-sig", newline="") as f:
        reader = csv.DictReader(f)
        if not {"original", "translation"} <= set(reader.fieldnames or ()):
            raise BuildError(f"{path}: needs 'original' and 'translation' columns")
        for row in reader:
            original = unescape(row["original"] or "")
            translation = unescape(row["translation"] or "")
            if not original or not translation:
                continue
            if original in pairs:
                errors.append(f"{path.name}:{reader.line_num}: duplicate original {original!r}")
                continue
            why = problem(original, translation)
            if why:
                errors.append(f"{path.name}:{reader.line_num}: {original!r}: {why}")
            pairs[original] = translation
    if errors:
        raise BuildError("\n".join(errors))
    return pairs


def languages() -> list[str]:
    return sorted(p.stem for p in TRANSLATIONS.glob("*.csv"))


def load_language(lang: str) -> dict[str, str]:
    """The dictionary of one language: its CSV plus its server category labels."""
    if lang not in languages():
        raise BuildError(f"unknown language {lang!r}; available: {', '.join(languages())}")
    pairs = read_csv(TRANSLATIONS / f"{lang}.csv")
    categories = TRANSLATIONS / "server-categories" / f"{lang}.csv"
    if categories.is_file():
        pairs = {**read_csv(categories), **pairs}
    return pairs


def with_fallback(lang: str) -> tuple[dict[str, str], int]:
    """(dictionary, number of strings taken from FALLBACK)."""
    pairs = load_language(lang)
    if lang == FALLBACK:
        return pairs, 0
    merged = {**load_language(FALLBACK), **pairs}
    return merged, len(merged) - len(pairs)


# --- translation.bin ------------------------------------------------------------------------

def fnv1a(data: bytes) -> int:
    h = 0x811C9DC5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def hash_index(strings: list[bytes], size: int) -> list[int]:
    """Open-addressing buckets of entry number + 1; the first of equal strings wins."""
    buckets, seen = [0] * size, set()
    for i, s in enumerate(strings):
        if s in seen:
            continue
        seen.add(s)
        slot = fnv1a(s) & (size - 1)
        while buckets[slot]:
            slot = (slot + 1) & (size - 1)
        buckets[slot] = i + 1
    return buckets


def build_table(pairs: dict[str, str]) -> bytes:
    """Pack a dictionary into the DBITRNS v3 table that the loader in DBI.nro reads:

    header   magic, u32 version, count, entry size, original offset, translation offset, 0
    entries  u16 original length, u16 translation length, both strings NUL-padded
    index    u32 n, then n buckets for the originals and n for the translations
    """
    entries = [(o.encode(), t.encode()) for o, t in pairs.items() if o != t]
    if not entries:
        raise BuildError("no translations")
    longest = max(len(s) for entry in entries for s in entry)
    if longest > 0xFFFF:
        raise BuildError(f"a string is too long ({longest} bytes)")
    tr_off = RU_OFF + (max(len(o) for o, _ in entries) + 3 & ~3)
    entry_size = tr_off + (max(len(t) for _, t in entries) + 3 & ~3)

    out = bytearray(MAGIC + struct.pack("<6I", TABLE_VERSION, len(entries), entry_size, RU_OFF, tr_off, 0))
    for original, translation in entries:
        out += struct.pack("<HH", len(original), len(translation))
        out += original.ljust(tr_off - RU_OFF, b"\0")
        out += translation.ljust(entry_size - tr_off, b"\0")
    size = 1
    while size < 2 * len(entries):
        size *= 2
    out += struct.pack("<I", size)
    for column in zip(*entries):
        out += struct.pack(f"<{size}I", *hash_index(list(column), size))
    return bytes(out)


# --- command line ---------------------------------------------------------------------------

def renamed(pairs: dict[str, str], name: str) -> dict[str, str]:
    """The app with the new look calls itself by its name. An update still brings DBI."""
    def replace(match: re.Match) -> str:
        return name + (match[1] or "")[max(0, len(name) - 3):]            # keep the columns behind it
    return {o: t if re.search("бнов|перезапуск|ПОДПИСЬ", o) else re.sub(r"(?<![\w/.:])DBI(?![\w/:]|\.\w)( {8,})?", replace, t)
            for o, t in pairs.items()}


def menu_texts(name: str = NAME) -> dict[str, str]:
    """Text in any of the languages -> icon, for the new look."""
    from new_look import menu_icons
    english, named = load_language(FALLBACK), {}
    for lang in languages():
        pairs = renamed(with_fallback(lang)[0], name)
        for text, icon in menu_icons().items():
            for found in [text] + [pairs[o] for o, t in english.items() if t == text]:
                named.setdefault(found.strip(), icon)
                named.setdefault(found.strip() + "...", icon)
    return named


def patch(nro: Path, output: Path, theme: str | None, name: str) -> str:
    """Write the patched DBI.nro and return its version."""
    from patch_dbi import patch_dbi   # needs the packages in requirements.txt
    from dbi_translate import PatchError
    from new_look import LookError, apply, load_theme
    try:
        data = nro.read_bytes()
        look = load_theme(theme) if theme else None
        version = PATCHED.get(hashlib.sha256(data).hexdigest())
        if not version:
            version = patch_dbi(nro, output)
            data = output.read_bytes()
        output.write_bytes(apply(data, look, name, menu_texts(name)) if look else data)
        return version
    except (PatchError, LookError, RuntimeError, ValueError) as err:
        output.unlink(missing_ok=True)
        raise BuildError(str(err)) from err


def build(lang: str, nro: Path | None, out: Path, theme: str | None = None, name: str = NAME) -> Path:
    """Write one language and return its folder."""
    pairs, borrowed = with_fallback(lang)
    app = "DBI"
    if theme:
        from new_look import LookError, folder as folder_of
        try:
            app = folder_of(name)
        except LookError as err:
            raise BuildError(str(err)) from err
        pairs = renamed(pairs, name)
    table = build_table(pairs)
    folder = out / lang / "switch" / app
    folder.mkdir(parents=True, exist_ok=True)
    if nro:
        version = patch(nro, folder / f"{app}.nro", theme, name)
        print(f"{lang}: patched DBI {version}" + (f", theme {theme}" if theme else ""))
    (folder / "translation.bin").write_bytes(table)
    print(f"{lang}: {len(pairs)} strings" + (f", {borrowed} of them not translated yet (English)" if borrowed else ""))
    return folder


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--nro", type=Path, help="official DBI.nro; without it only translation.bin is built")
    parser.add_argument("--lang", nargs="+", default=[FALLBACK], metavar="LANG",
                        help=f"languages to build (default: {FALLBACK}); available: {', '.join(languages())}")
    parser.add_argument("--out", type=Path, default=ROOT / "dist", help="output folder (default: dist)")
    parser.add_argument("--theme", choices=sorted(p.stem for p in THEMES.glob("*.json")),
                        help="new look for DBI 921, with these colours; without it DBI keeps its own")
    parser.add_argument("--name", default=NAME, help=f"name and folder of the app with the new look (default: {NAME})")
    args = parser.parse_args(argv)
    if args.theme and not args.nro:
        parser.error("--theme changes DBI.nro, so it needs --nro")
    try:
        for lang in args.lang:
            print(f"Copy the contents of {build(lang, args.nro, args.out, args.theme, args.name).parents[1]} to the root of the SD card")
    except ImportError as err:
        print(f"error: {err}; run: python -m pip install -r requirements.txt", file=sys.stderr)
        return 1
    except (BuildError, OSError, ValueError) as err:
        print(f"error: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
