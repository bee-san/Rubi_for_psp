#!/usr/bin/env python3
"""Rubi for PSP's bitmap fonts (ADR-0005, docs/design.md §6.3, docs/fonts.md).

Builds the .rfnt files the overlay reads (ui/font.h has the format) from pinned, freely redistributable pixel fonts,
fetched by URL and checked against their SHA-256 into a cache outside the repository; the files are release assets and
are never committed.

    python3 tools/make_font.py fetch                  # download the pinned sources into the cache (once)
    python3 tools/make_font.py build --out DIR        # rubi_ja16.rfnt, rubi_ja14.rfnt, rubi_ja12.rfnt, rubi_latin.rfnt
    python3 tools/make_font.py test --out DIR         # tiny synthetic fonts for the host tests (no download)
    python3 tools/make_font.py builtin --out ui/font_builtin.c    # the built-in 6 x 8 ASCII font, from misc-fixed 5x8
    python3 tools/make_font.py extra --dict F.vjdict ... --out tools/fonts/extra_ja.txt
    python3 tools/make_font.py coverage --fonts DIR [--dict F.vjdict ...] [--lines F.jsonl[.zst] ...]
    python3 tools/make_font.py dump FILE.rfnt PX U+XXXX ...

The Japanese files hold every code point Rubi for Vita's CP932 decoder can produce (core/hook_cp932.inc: the mapping is
recomputed from Python's cp932 codec and checked against the SHA-256 that file records), Latin-1, General Punctuation,
the symbols Rubi's strings use, and then as many of tools/fonts/extra_ja.txt's code points (the dictionary bundle's
other characters, most frequent first) as fit RUBI_BUDGET_XB_FONT together with rubi_latin.rfnt. `coverage` reads the
bundle and the hook farm's lines locally and prints counts only (it is never run in the gate, and its inputs are
private). Standard library only (zstd's command line for .zst lines). The cache is $RUBI_FONT_CACHE, else
$RUBI_TOOLS/fonts, else ~/.cache/rubi-psp-tools/fonts.
"""
import argparse
import gzip
import hashlib
import io
import json
import os
import re
import struct
import subprocess
import sys
import tarfile
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CP932_INC = ROOT / "third_party" / "Rubi_for_vita" / "core" / "hook_cp932.inc"
EXTRA_JA = ROOT / "tools" / "fonts" / "extra_ja.txt"
sys.path.insert(0, str(ROOT / "tools"))

MAGIC = b"RFNT"
VERSION = 1
HEADER = 32
STRIKE = 32
MAX_STRIKES = 8
MAX_CELL = 32

# ---- the pinned sources (docs/fonts.md has their licences and what each supplies)
SOURCES = {
    "shinonome": {
        "url": "http://openlab.ring.gr.jp/efont/dist/shinonome/shinonome-0.9.11p1.tar.bz2",
        "sha256": "95663c95c92ba5765f63ccbdf033eb93b707be01812a989c548db943479c838f",
        "licence": "public domain (the authors do not exercise their rights: LICENSE)",
    },
    "misaki": {
        "url": "https://littlelimit.net/arc/misaki/misaki_bdf_2021-05-05.zip",
        "sha256": "a275f173cf5935890f84d3e65d05b1bf73028e4d4bf41cb3de0ef3b5ebe8e217",
        "licence": "free software: unlimited permission to use, copy and distribute, with or without modification "
                   "(misaki.txt)",
    },
    "misc-fixed": {
        "url": "https://www.x.org/releases/individual/font/font-misc-misc-1.1.3.tar.xz",
        "sha256": "79abe361f58bb21ade9f565898e486300ce1cc621d5285bec26e14b6a8618fed",
        "licence": "public domain (COPYING: \"Public domain font. Share and enjoy.\")",
    },
    "unifont-jp": {
        "url": "https://ftp.gnu.org/gnu/unifont/unifont-17.0.05/unifont_jp-17.0.05.bdf.gz",
        "sha256": "d3a4c98e41efcf38b49bd520a049230cc040d44433ab9c2cdcd9f1f481443976",
        "licence": "SIL Open Font License 1.1, or GNU GPL 2 or later with the GNU Font Embedding Exception",
    },
    "unifont-all": {
        "url": "https://ftp.gnu.org/gnu/unifont/unifont-17.0.05/unifont_all-17.0.05.hex.gz",
        "sha256": "7b182454966046d35482469b979edce7d262fab5c53c2180e9b1fbb5d0b5e574",
        "licence": "SIL Open Font License 1.1, or GNU GPL 2 or later with the GNU Font Embedding Exception",
    },
    "efont": {
        "url": "http://openlab.ring.gr.jp/efont/dist/unicode-bdf/efont-unicode-bdf-0.4.2.tar.bz2",
        "sha256": "7d3ed2b18955ddd090adfd0865f88d23582b8f79e00e0afc22459d83e7fd9b73",
        "licence": "BSD 3-clause (COPYRIGHT)",
    },
}

# The symbols Rubi's strings use (· ▲ ▼ → … √) and those of the footer and the box drawer (○ × □ △ ← ↑ ↓).
UI_SYMBOLS = [0x00B7, 0x25B2, 0x25BC, 0x2192, 0x2026, 0x221A, 0x25CB, 0x00D7, 0x25A1, 0x25B3, 0x2190, 0x2191, 0x2193]
# JIS X 0208's own code points where CP932 maps the cell elsewhere (～ 〜, ∥ ‖, － −, ￠ ¢, ￡ £, ￢ ¬): dictionary text
# has both, so a Shinonome cell is entered under both.
LATIN1 = list(range(0xA0, 0x100))
GENERAL_PUNCTUATION = list(range(0x2000, 0x2065))
# The 12 px English set (misc-fixed 6x12 has all of them): what English definitions, romanised names, the status line
# and the footer use. Circled numbers (Daijirin's ① ②) are left to the Japanese size: at 6 px they cannot be read.
LATIN_BLOCKS = [
    (0x0020, 0x007E), (0x00A0, 0x017F),          # ASCII, Latin-1, Latin Extended-A (macrons: ā ī ū ē ō)
    (0x0391, 0x03C9), (0x0401, 0x0451),          # Greek, Cyrillic letters
    (0x2000, 0x2064), (0x2070, 0x209F), (0x20A0, 0x20BF), (0x2100, 0x214F), (0x2150, 0x218F),  # punctuation, ⁰, €, ℃ №, Ⅰ
    (0x2190, 0x21FF), (0x2200, 0x22FF),          # arrows (← → ↑ ↓), mathematical operators (√ ≠ ≤ ∞)
    (0x25A0, 0x25FF),                            # geometric shapes (○ □ △ ▲ ▼ ◆ ●)
    (0x2605, 0x2606), (0x2640, 0x2642), (0x2660, 0x266F), (0x2713, 0x2717),  # ★ ☆, ♀ ♂, ♠ ♪, ✓ ✗
]
# The 8 px readings: kana, the marks a reading can hold, ASCII and full-width digits.
READING_BLOCKS = [(0x3041, 0x3096), (0x3099, 0x30FF), (0x0020, 0x007E), (0xFF10, 0xFF19), (0x301C, 0x301C),
                  (0x3001, 0x3002), (0xFF5E, 0xFF5E)]

# ---- the strikes of each file: (px, cell w, cell h, ascent, advance, kind)
JA_SIZES = {
    16: {"full": (16, 16, 16, 14, 16), "half": (16, 8, 16, 14, 8),
         "kanji": "shnmk16.bdf", "latin1": "shnm8x16a.bdf", "kana": "shnm8x16r.bdf", "fill": "unifont"},
    14: {"full": (14, 14, 14, 12, 14), "half": (14, 7, 14, 12, 7),
         "kanji": "shnmk14.bdf", "latin1": "shnm7x14a.bdf", "kana": "shnm7x14r.bdf", "fill": "b14.bdf"},
    12: {"full": (12, 12, 12, 10, 12), "half": (12, 6, 12, 10, 6),
         "kanji": "shnmk12.bdf", "latin1": "shnm6x12a.bdf", "kana": "shnm6x12r.bdf", "fill": "b12.bdf"},
}
LATIN_STRIKE = (12, 6, 12, 10, 6)
# The footer's and the box drawer's button symbols at full width (○ × □ △ ← → ↑ ↓ and the in-Anki mark √): at 6 px
# they cannot be told apart. This strike comes first, so it wins at 12 px; ▲ ▼ stay narrow (the scroll marks sit in the
# 8 px margin).
LATIN_SYMBOLS = (12, 12, 12, 10, 12)
LATIN_SYMBOL_CPS = [0x25CB, 0x00D7, 0x25A1, 0x25B3, 0x2190, 0x2191, 0x2192, 0x2193, 0x221A]
READING_FULL = (8, 8, 8, 7, 8)
READING_HALF = (8, 4, 8, 7, 4)


class Glyph:
    """A glyph as its source has it: w x h pixels, offset (xoff, yoff) from the pen on the baseline, rows of w bits
    (the leftmost pixel in the high bit), and its advance."""
    __slots__ = ("w", "h", "xoff", "yoff", "dwidth", "rows")

    def __init__(self, w, h, xoff, yoff, dwidth, rows):
        self.w, self.h, self.xoff, self.yoff, self.dwidth, self.rows = w, h, xoff, yoff, dwidth, rows


def cache_dir() -> Path:
    if os.environ.get("RUBI_FONT_CACHE"):
        return Path(os.environ["RUBI_FONT_CACHE"])
    tools = os.environ.get("RUBI_TOOLS") or str(Path.home() / ".cache" / "rubi-psp-tools")
    return Path(tools) / "fonts"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def source_path(name: str, cache: Path, fetch: bool = True) -> Path:
    """The cached archive of a source, downloaded first if missing; its SHA-256 always checked."""
    src = SOURCES[name]
    path = cache / src["url"].rsplit("/", 1)[1]
    if not path.exists():
        if not fetch:
            raise SystemExit(f"{path}: missing; run: python3 tools/make_font.py fetch")
        cache.mkdir(parents=True, exist_ok=True)
        tmp = path.with_suffix(path.suffix + ".part")
        print(f"fetching {src['url']}", file=sys.stderr)
        with urllib.request.urlopen(src["url"], timeout=120) as r, tmp.open("wb") as out:  # noqa: S310 - pinned URL
            while True:
                chunk = r.read(1 << 20)
                if not chunk:
                    break
                out.write(chunk)
        tmp.rename(path)
    got = sha256_file(path)
    if got != src["sha256"]:
        raise SystemExit(f"{path}: SHA-256 {got}, pinned {src['sha256']}: refusing it (delete it to fetch again)")
    return path


def archive_member(path: Path, suffix: str) -> bytes:
    """The bytes of the archive's member whose name ends with /suffix (or the whole gzip file for a .gz)."""
    name = path.name
    if name.endswith(".zip"):
        with zipfile.ZipFile(path) as z:
            for m in z.namelist():
                if m == suffix or m.endswith("/" + suffix):
                    return z.read(m)
    elif ".tar" in name:
        with tarfile.open(path) as t:
            for m in t.getmembers():
                if m.isfile() and (m.name == suffix or m.name.endswith("/" + suffix)):
                    return t.extractfile(m).read()
    elif name.endswith(".gz"):
        return gzip.decompress(path.read_bytes())
    raise SystemExit(f"{path}: no member {suffix}")


# ---- readers
def parse_bdf(data: bytes):
    """(properties, {encoding: Glyph}) of a BDF font; unencoded glyphs (ENCODING -1) are skipped."""
    props, glyphs = {}, {}
    lines = data.decode("latin-1").splitlines()
    i, n = 0, len(lines)
    while i < n:
        line = lines[i]
        i += 1
        if line.startswith("FONT_ASCENT "):
            props["ascent"] = int(line.split()[1])
        elif line.startswith("FONT_DESCENT "):
            props["descent"] = int(line.split()[1])
        elif line.startswith("FONTBOUNDINGBOX "):
            props["bbx"] = tuple(int(v) for v in line.split()[1:5])
        elif line.startswith("STARTCHAR"):
            enc, bbx, dwidth, rows = None, None, None, []
            while i < n:
                line = lines[i]
                i += 1
                if line.startswith("ENCODING "):
                    enc = int(line.split()[1])
                elif line.startswith("DWIDTH "):
                    dwidth = int(line.split()[1])
                elif line.startswith("BBX "):
                    bbx = tuple(int(v) for v in line.split()[1:5])
                elif line.startswith("BITMAP"):
                    while i < n and not lines[i].startswith("ENDCHAR"):
                        rows.append(lines[i].strip())
                        i += 1
                    i += 1
                    break
            if enc is None or enc < 0 or bbx is None:
                continue
            w, h, xoff, yoff = bbx
            bits = []
            for r in rows[:h]:
                v = int(r, 16) if r else 0
                width = len(r) * 4
                bits.append(v >> (width - w) if width >= w else v << (w - width))
            bits += [0] * (h - len(bits))
            glyphs[enc] = Glyph(w, h, xoff, yoff, dwidth if dwidth is not None else w, bits)
    return props, glyphs


def parse_hex(data: bytes, ascent: int = 14):
    """Unifont's .hex: one glyph a line, 16 rows of 8 or 16 pixels from the cell's top; given as BDF-like glyphs."""
    glyphs = {}
    for line in data.decode("ascii").splitlines():
        if ":" not in line:
            continue
        cp, hexbits = line.split(":", 1)
        hexbits = hexbits.strip()
        w = 8 if len(hexbits) == 32 else 16 if len(hexbits) == 64 else 0
        if not w:
            continue
        step = w // 4
        rows = [int(hexbits[k:k + step], 16) for k in range(0, len(hexbits), step)]
        glyphs[int(cp, 16)] = Glyph(w, 16, 0, ascent - 16, w, rows)
    return glyphs


def place(g: Glyph, cw: int, ch: int, ascent: int):
    """The glyph's rows in a cw x ch cell whose baseline is `ascent` rows below its top, and how many of its pixels fell
    outside the cell."""
    rows, clipped = [0] * ch, 0
    for r, bits in enumerate(g.rows):
        cy = ascent - (g.yoff + g.h) + r
        for c in range(g.w):
            if bits >> (g.w - 1 - c) & 1:
                cx = g.xoff + c
                if 0 <= cx < cw and 0 <= cy < ch:
                    rows[cy] |= 1 << (cw - 1 - cx)
                else:
                    clipped += 1
    return rows, clipped


# ---- the code points Rubi's CP932 decoder produces
def cp932_mapping():
    """Rubi for Vita's tools/gen_cp932.py mapping: each of the 60 x 188 double-byte cells' code point (0: none; the
    user-defined rows left out), checked against the SHA-256 core/hook_cp932.inc records."""
    leads = list(range(0x81, 0xA0)) + list(range(0xE0, 0xFD))
    trails = list(range(0x40, 0x7F)) + list(range(0x80, 0xFD))
    values = []
    for lead in leads:
        for trail in trails:
            try:
                text = bytes((lead, trail)).decode("cp932")
            except UnicodeDecodeError:
                text = ""
            cp = ord(text) if len(text) == 1 else 0
            if 0xE000 <= cp <= 0xF8FF:
                cp = 0
            values.append(cp)
    digest = hashlib.sha256(struct.pack("<%dH" % len(values), *values)).hexdigest()
    m = re.search(r'VJO_CP932_MAP_SHA256 "([0-9a-f]{64})"', CP932_INC.read_text("utf-8"))
    if not m:
        raise SystemExit(f"{CP932_INC}: no VJO_CP932_MAP_SHA256 (is the submodule checked out?)")
    if digest != m.group(1):
        raise SystemExit(f"this Python's cp932 codec gives mapping {digest}, Rubi's decoder {m.group(1)}: the font "
                         "would not match the decoder")
    return values


def cp932_codepoints():
    """Every printable code point the decoder can produce: the double-byte cells, ASCII and half-width katakana."""
    return sorted({v for v in cp932_mapping() if v} | set(range(0x20, 0x7F)) | set(range(0xFF61, 0xFFA0)))


def jis_unicode(j: int):
    """A JIS X 0208 cell (0x2121..0x7E7E) as CP932 decodes it, and as JIS X 0208 itself maps it (EUC-JP) when that
    differs."""
    j1, j2 = j >> 8, j & 0xFF
    if not (0x21 <= j1 <= 0x7E and 0x21 <= j2 <= 0x7E):
        return None, None
    s1 = (j1 + 1) // 2 + (0x70 if j1 <= 0x5E else 0xB0)
    s2 = j2 + (0x1F if j2 <= 0x5F else 0x20) if j1 % 2 else j2 + 0x7E
    try:
        a = bytes((s1, s2)).decode("cp932")
    except UnicodeDecodeError:
        a = ""
    try:
        b = bytes((j1 | 0x80, j2 | 0x80)).decode("euc_jp")
    except UnicodeDecodeError:
        b = ""
    a = ord(a) if len(a) == 1 else None
    b = ord(b) if len(b) == 1 else None
    return a, (b if b != a else None)


def read_extra(path: Path = EXTRA_JA):
    """The committed list of the bundle's other code points, most frequent first."""
    out = []
    if not path.exists():
        return out
    for line in path.read_text("utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            out.append(int(line[2:] if line.upper().startswith("U+") else line, 16))
    return out


# ---- the .rfnt writer (ui/font.h)
def fnv1a(data: bytes) -> int:
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def strike_bytes(px, w, h, ascent, advance, glyphs):
    """(record fields, index bytes, bitmap bytes) of a strike: glyphs is {code point: rows of w bits}."""
    if not glyphs:
        raise ValueError("an empty strike")
    if not (1 <= w <= MAX_CELL and 1 <= h <= MAX_CELL and 0 <= ascent <= h and 1 <= advance <= 64 and 1 <= px <= 64):
        raise ValueError(f"strike metrics out of range: px {px} {w}x{h} ascent {ascent} advance {advance}")
    row_bytes = (w + 7) // 8
    cps = sorted(glyphs)
    index = b"".join(struct.pack("<I", cp) for cp in cps)
    bits = bytearray()
    for cp in cps:
        rows = glyphs[cp]
        if len(rows) != h:
            raise ValueError(f"U+{cp:04X}: {len(rows)} rows, the cell has {h}")
        for r in rows:
            bits += (r << (row_bytes * 8 - w)).to_bytes(row_bytes, "big")
    return (px, w, h, ascent, advance, len(cps)), index, bytes(bits)


def write_rfnt(strikes) -> bytes:
    """strikes: [(px, w, h, ascent, advance, {cp: rows})], searched in this order."""
    if not 1 <= len(strikes) <= MAX_STRIKES:
        raise ValueError("1 to 8 strikes")
    parts = [strike_bytes(*s) for s in strikes]
    off = HEADER + STRIKE * len(parts)
    table, body = bytearray(), bytearray()
    for (px, w, h, ascent, advance, count), index, bits in parts:
        pad = (-(off + len(body))) % 4
        body += b"\0" * pad
        index_off = off + len(body)
        body += index
        bits_off = off + len(body)
        body += bits
        table += struct.pack("<BBBBBBHIII12x", px, w, h, ascent, advance, 0, 0, count, index_off, bits_off)
    data = bytes(table) + bytes(body)
    size = HEADER + len(data)
    header = MAGIC + struct.pack("<HHHHII12x", VERSION, HEADER, len(parts), 0, size, fnv1a(data))
    return header + data


def read_rfnt(data: bytes):
    """[(px, w, h, ascent, advance, {cp: rows})] of an .rfnt file (for dump, coverage and the tests)."""
    if data[:4] != MAGIC:
        raise ValueError("not an .rfnt file")
    version, hdr, n, flags, size, checksum = struct.unpack_from("<HHHHII", data, 4)
    if version != VERSION or hdr != HEADER or size != len(data) or fnv1a(data[HEADER:]) != checksum:
        raise ValueError("bad header, size or checksum")
    out = []
    for s in range(n):
        px, w, h, ascent, advance, _flags, _r, count, index_off, bits_off = struct.unpack_from(
            "<BBBBBBHIII", data, HEADER + STRIKE * s)
        row_bytes = (w + 7) // 8
        glyphs = {}
        for i in range(count):
            cp = struct.unpack_from("<I", data, index_off + 4 * i)[0]
            g = data[bits_off + i * row_bytes * h: bits_off + (i + 1) * row_bytes * h]
            glyphs[cp] = [int.from_bytes(g[r * row_bytes:(r + 1) * row_bytes], "big") >> (row_bytes * 8 - w)
                          for r in range(h)]
        out.append((px, w, h, ascent, advance, glyphs))
    return out


def font_budget() -> int:
    from check_ledger import parse_budget  # noqa: E402 - tools/ is on the path
    return parse_budget(ROOT / "include" / "rubi_ledger_budget.h")["RUBI_BUDGET_XB_FONT"]


# ---- building the release files
class Pool:
    """Glyphs from the pinned sources, read once."""

    def __init__(self, cache: Path, fetch: bool = True):
        self.cache, self.fetch, self._fonts = cache, fetch, {}

    def bdf(self, source: str, member: str):
        key = (source, member)
        if key not in self._fonts:
            self._fonts[key] = parse_bdf(archive_member(source_path(source, self.cache, self.fetch), member))
        return self._fonts[key]

    def unifont(self):
        if ("unifont", "") not in self._fonts:
            self._fonts[("unifont", "")] = parse_bdf(archive_member(source_path("unifont-jp", self.cache, self.fetch),
                                                                    ""))
        return self._fonts[("unifont", "")]

    def unifont_all(self):
        if ("unifont-all", "") not in self._fonts:
            self._fonts[("unifont-all", "")] = parse_hex(archive_member(source_path("unifont-all", self.cache,
                                                                                    self.fetch), ""))
        return self._fonts[("unifont-all", "")]


def downscale(g: Glyph, tw: int, th: int, ascent: int) -> Glyph:
    """A 16 px Unifont glyph (16 or 8 wide) scaled to a tw x th cell by area: a target pixel is set when at least 35 %
    of the source pixels it covers are (so 1-pixel strokes survive). Only for the few code points no 14 or 12 px source
    has."""
    sw = 16 if g.dwidth > 8 else 8
    src_rows, _ = place(g, sw, 16, 14)
    rows = []
    for ty in range(th):
        y0, y1 = ty * 16 / th, (ty + 1) * 16 / th
        bits = 0
        for tx in range(tw):
            x0, x1 = tx * sw / tw, (tx + 1) * sw / tw
            covered = total = 0.0
            for sy in range(int(y0), min(16, int(y1 + 0.999))):
                hy = min(y1, sy + 1) - max(y0, sy)
                for sx in range(int(x0), min(sw, int(x1 + 0.999))):
                    hx = min(x1, sx + 1) - max(x0, sx)
                    a = hx * hy
                    total += a
                    if src_rows[sy] >> (sw - 1 - sx) & 1:
                        covered += a
            if total and covered / total >= 0.35:
                bits |= 1 << (tw - 1 - tx)
        rows.append(bits)
    return Glyph(tw, th, 0, ascent - th, tw, rows)


# Unicode's spaces (U+2000-200A, U+202F, U+205F): blank half-width glyphs where no source has one.
SPACES = [*range(0x2000, 0x200B), 0x202F, 0x205F]


def ja_candidates(pool: Pool, px: int):
    """{cp: (kind, Glyph, source)} for a Japanese size, by source priority: Shinonome's kanji font (both of a cell's
    code points), its Latin-1 and JIS X 0201 fonts (half-width), then the fill font (Unifont JP at 16 px, efont's at 14
    and 12; a glyph's width decides full or half), then at 14 and 12 px Unifont JP's full-width glyphs scaled down."""
    spec = JA_SIZES[px]
    full_w = spec["full"][1]
    out = {}
    _, kanji = pool.bdf("shinonome", spec["kanji"])
    for jis, g in kanji.items():
        for cp in jis_unicode(jis):
            if cp is not None and cp not in out:
                out[cp] = ("full", g, "shinonome")
    _, latin1 = pool.bdf("shinonome", spec["latin1"])
    for cp, g in latin1.items():
        if 0x20 <= cp <= 0x7E or 0xA0 <= cp <= 0xFF:
            out.setdefault(cp, ("half", g, "shinonome"))
    _, kana = pool.bdf("shinonome", spec["kana"])
    for enc, g in kana.items():
        if 0xA1 <= enc <= 0xDF:
            out.setdefault(0xFF61 + enc - 0xA1, ("half", g, "shinonome"))
    fill = pool.unifont()[1] if spec["fill"] == "unifont" else pool.bdf("efont", spec["fill"])[1]
    for cp, g in fill.items():
        if cp not in out and cp >= 0x20:
            out[cp] = ("full" if g.dwidth > full_w * 3 // 4 else "half", g, "unifont-jp" if px == 16 else "efont")
    if px == 16:
        for cp, g in pool.unifont_all().items():
            if cp > 0xFFFF and cp not in out:
                out[cp] = ("full" if g.w > 8 else "half", g, "unifont-all")
    else:
        half = spec["half"]
        for cp, g in pool.unifont()[1].items():
            if cp not in out and cp >= 0x20:
                kind, s = ("full", spec["full"]) if g.dwidth > 8 else ("half", half)
                out[cp] = (kind, downscale(g, s[1], s[2], s[3]), "unifont-jp scaled")
    for cp in SPACES:
        if cp not in out:
            out[cp] = ("half", Glyph(1, 1, 0, 0, spec["half"][4], [0]), "blank")
    return out


def jis_alternates():
    """JIS X 0208's own code points for the cells CP932 decodes elsewhere (〜 ‖ − ¢ £ ¬): dictionary and UTF-8 hook
    text use them."""
    out = []
    for j1 in range(0x21, 0x7F):
        for j2 in range(0x21, 0x7F):
            a, b = jis_unicode(j1 << 8 | j2)
            if a is not None and b is not None:
                out.append(b)
    return out


def required_ja():
    """The Japanese files' required code points, in order: the decoder's, Latin-1, General Punctuation, the UI's, and
    JIS X 0208's own code points where CP932 differs."""
    req = []
    seen = set()
    for cp in cp932_codepoints() + LATIN1 + GENERAL_PUNCTUATION + UI_SYMBOLS + jis_alternates():
        if cp not in seen:
            seen.add(cp)
            req.append(cp)
    return req


def latin_file(pool: Pool):
    """rubi_latin.rfnt's strikes: Shinonome 12's button symbols at full width, misc-fixed 6x12 for the English set,
    Misaki Gothic 2nd 8 x 8 for the readings."""
    _, fixed = pool.bdf("misc-fixed", "6x12.bdf")
    px, w, h, ascent, advance = LATIN_STRIKE
    en, clipped = {}, 0
    for lo, hi in LATIN_BLOCKS:
        for cp in range(lo, hi + 1):
            if cp in fixed and not (0x300 <= cp <= 0x36F):
                en[cp], c = place(fixed[cp], w, h, ascent)
                clipped += c
    _, kanji12 = pool.bdf("shinonome", "shnmk12.bdf")
    by_cp = {}
    for jis, g in kanji12.items():
        for cp in jis_unicode(jis):
            if cp is not None:
                by_cp.setdefault(cp, g)
    symbols = {}
    for cp in LATIN_SYMBOL_CPS:
        if cp not in by_cp:
            raise SystemExit(f"U+{cp:04X}: not in Shinonome 12")
        symbols[cp], c = place(by_cp[cp], LATIN_SYMBOLS[1], LATIN_SYMBOLS[2], LATIN_SYMBOLS[3])
        clipped += c
    props, misaki = pool.bdf("misaki", "misaki_gothic_2nd.bdf")
    full, half = {}, {}
    for lo, hi in READING_BLOCKS:
        for cp in range(lo, hi + 1):
            g = misaki.get(cp)
            if g is None:
                continue
            spec = READING_FULL if g.dwidth > 4 else READING_HALF
            rows, c = place(g, spec[1], spec[2], spec[3])
            (full if g.dwidth > 4 else half)[cp] = rows
            clipped += c
    # ゔ (a reading's vu: ゔぁいおりん) is not in JIS X 0208, so not in Misaki, and う has no room for a dakuten at 8 x 8:
    # Misaki's ヴ stands in for it (it reads the same; a box would not)
    if 0x3094 not in full and 0x30F4 in full:
        full[0x3094] = list(full[0x30F4])
    strikes = [LATIN_SYMBOLS + (symbols,), (px, w, h, ascent, advance, en), READING_FULL + (full,),
               READING_HALF + (half,)]
    return strikes, clipped


def ja_file(pool: Pool, px: int, room: int, extra, latin_has=frozenset()):
    """A Japanese size's strikes: the required set, then extra code points while the file stays within room bytes
    (those the 12 px English set already draws are left to it: they are definition text). Returns (strikes, report)."""
    spec = JA_SIZES[px]
    cand = ja_candidates(pool, px)
    full, half, missing, clipped, sources = {}, {}, [], 0, {}

    def add(cp):
        nonlocal clipped
        c = cand.get(cp)
        if c is None:
            return False
        kind, g, src = c
        s = spec[kind]
        rows, k = place(g, s[1], s[2], s[3])
        clipped += k
        (full if kind == "full" else half)[cp] = rows
        sources[src] = sources.get(src, 0) + 1
        return True

    for cp in required_ja():
        if not add(cp):
            missing.append(cp)
    if 0x20 not in half and 0x20 not in full:
        missing.append(0x20)

    def size():
        return len(write_rfnt([spec["full"] + (full,), spec["half"] + (half,)]))

    full_bytes = 4 + (spec["full"][1] + 7) // 8 * spec["full"][2]
    half_bytes = 4 + (spec["half"][1] + 7) // 8 * spec["half"][2]
    used = size()
    added = 0
    for cp in extra:
        if cp in full or cp in half or cp not in cand or cp in latin_has:
            continue
        cost = full_bytes if cand[cp][0] == "full" else half_bytes
        if used + cost + 4 > room:  # + the alignment padding a strike may need
            break
        add(cp)
        used += cost
        added += 1
    strikes = [spec["full"] + (full,), spec["half"] + (half,)]
    report = {"glyphs": len(full) + len(half), "missing_required": missing, "extra_added": added,
              "clipped_pixels": clipped, "sources": sources}
    return strikes, report


def rounded(n: int) -> int:
    """What the ledger counts for an allocation of n bytes (include/rubi_ledger.h rubi_alloc_rounded)."""
    return (n + 255) // 256 * 256


# Each source's licence as its archive states it: (member, encoding, how much of it); docs/fonts.md has the summary.
LICENCE_FILES = {
    "shinonome": [("LICENSE", "euc_jp", None), ("AUTHORS", "euc_jp", None)],
    "misaki": [("misaki.txt", "utf-8", ("Copyright", "-------")), ("misaki.txt", "utf-8", ("ライセンス", "制作履歴"))],
    "misc-fixed": [("COPYING", "utf-8", None)],
    # efont's own licence, its parts list (the 12 and 14 px fonts hold Baekmuk glyphs, which need their notice kept),
    # and that notice
    "efont": [("COPYRIGHT", "utf-8", None), ("README", "utf-8", ("efont-unicode-bdf", "16 pixels")),
              ("README.baekmuk", "utf-8", None)],
}


def licence_texts(pool: Pool) -> str:
    """The notices the release ships with the font files (FONTS-LICENCES.txt): every source, its pin and its licence,
    in its own words."""
    out = ["The bitmap fonts of Rubi for PSP (rubi_ja16.rfnt, rubi_ja14.rfnt, rubi_ja12.rfnt, rubi_latin.rfnt) are",
           "built by tools/make_font.py from these pixel fonts (docs/fonts.md). The Unifont glyphs are used under the",
           "GNU GPL (version 2 or later, with the GNU Font Embedding Exception), one of Unifont's two licences, so the",
           "files are distributed under the GNU GPL with the release.", ""]
    for name, src in SOURCES.items():
        out += [f"== {name}: {src['url']}", f"   sha256 {src['sha256']}", f"   {src['licence']}"]
        for member, enc, cut in LICENCE_FILES.get(name, []):
            text = archive_member(source_path(name, pool.cache, pool.fetch), member).decode(enc, "replace")
            if cut:
                a = text.find(cut[0])
                b = text.find(cut[1], a + 1)
                text = text[a:b if b > a else None]
            out += ["", f"-- {member}" + (" (part)" if cut else ""), "", text.strip(), ""]
        if name == "unifont-jp":
            props = archive_member(source_path(name, pool.cache, pool.fetch), "")[:4096].decode("utf-8", "replace")
            m = re.search(r'^COPYRIGHT "(.*)"$', props, re.M)
            out += ["", m.group(1) if m else "(see the BDF's COPYRIGHT)", ""]
        if name not in LICENCE_FILES and name != "unifont-jp":
            out.append("")
    return "\n".join(out) + "\n"


def cmd_build(args):
    pool = Pool(Path(args.cache) if args.cache else cache_dir())
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    budget = font_budget()
    latin_strikes, latin_clipped = latin_file(pool)
    latin = write_rfnt(latin_strikes)
    (out / "rubi_latin.rfnt").write_bytes(latin)
    print(f"rubi_latin.rfnt: {len(latin):,} B, strikes "
          + ", ".join(f"{s[0]} px {s[1]}x{s[2]}: {len(s[5])}" for s in latin_strikes)
          + f"; {latin_clipped} source pixels outside their cells")
    extra = read_extra(Path(args.extra) if args.extra else EXTRA_JA)
    latin_has = frozenset().union(*(set(s[5]) for s in latin_strikes if s[0] == LATIN_STRIKE[0]))
    ok = True
    for px in (int(p) for p in args.sizes.split(",")):
        # the two files may be read into two blocks, each rounded up to 256 B
        strikes, rep = ja_file(pool, px, budget - rounded(len(latin)) - 255, extra, latin_has)
        data = write_rfnt(strikes)
        (out / f"rubi_ja{px}.rfnt").write_bytes(data)
        total = rounded(len(data)) + rounded(len(latin))
        print(f"rubi_ja{px}.rfnt: {len(data):,} B ({rep['glyphs']} glyphs: {len(strikes[0][5])} full, "
              f"{len(strikes[1][5])} half; {rep['extra_added']} of extra_ja.txt's {len(extra)}); with rubi_latin.rfnt "
              f"{total:,} B of RUBI_BUDGET_XB_FONT {budget:,} B; sources {rep['sources']}; "
              f"{rep['clipped_pixels']} source pixels outside their cells")
        if rep["missing_required"]:
            print(f"  required but in no source: {len(rep['missing_required'])}: "
                  + " ".join(f"U+{cp:04X}" for cp in rep["missing_required"][:40]))
            if px == 16:
                ok = False
        if total > budget:
            print(f"  over the budget by {total - budget:,} B")
            ok = False
    for name, src in SOURCES.items():
        print(f"source {name}: {src['url']} sha256 {src['sha256']} ({src['licence']})")
    (out / "FONTS-LICENCES.txt").write_text(licence_texts(pool), "utf-8")
    print(f"{out / 'FONTS-LICENCES.txt'}: the sources' notices, for the release")
    return 0 if ok else 1


# ---- the host tests' synthetic fonts
def synthetic(cp: int, w: int, h: int):
    """A glyph no real font has: blank for a space, else a box with the code point's bits inside, so each glyph differs
    and every pixel is deterministic."""
    if cp in (0x20, 0x3000, 0xA0) or 0x2000 <= cp <= 0x200A:
        return [0] * h
    full = (1 << w) - 1
    rows = []
    for r in range(h):
        if r in (0, h - 1):
            rows.append(full)
        else:
            inner = ((cp * 2654435761) >> ((r * 3) % 24)) & ((1 << max(w - 2, 0)) - 1)
            rows.append((1 << (w - 1)) | 1 | (inner << 1))
    return rows


TEST_JA_FULL = ([*range(0x3041, 0x3097), *range(0x30A1, 0x30FB), 0x30FC, 0x3000, 0x3001, 0x3002, 0x300C, 0x300D,
                 0x300E, 0x300F, 0xFF08, 0xFF09, 0xFF01, 0xFF1F, 0xFF5E, 0x2026, 0x00D7, 0x25CB, 0x25A1, 0x25B3,
                 0x25B2, 0x25BC, 0x2190, 0x2191, 0x2192, 0x2193, 0x221A]
                + [ord(c) for c in "灰沢一樹学校東京食今日行本図書館会話読見聞言出入来上下中大小人子女男手口目耳"
                   "私彼何時間前後先生気持自分電車駅家帰明天"])
TEST_JA_HALF = [*range(0x20, 0x7F), *range(0xFF61, 0xFFA0), 0x00B7, 0x00E9]
TEST_LATIN_EN = [*range(0x20, 0x7F), 0x00B7, 0x00D7, 0x00E9, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2026,
                 0x2190, 0x2191, 0x2192, 0x2193, 0x2212, 0x221A, 0x25A1, 0x25B2, 0x25B3, 0x25BC, 0x25CB, 0x2665]
TEST_READING_FULL = [*range(0x3041, 0x3097), *range(0x30A1, 0x30FB), 0x30FC]
TEST_READING_HALF = [*range(0x20, 0x7F)]


def test_ja(px: int) -> bytes:
    """A synthetic Japanese file of one size: the release file's strike shapes, the test's code points."""
    full, half = JA_SIZES[px]["full"], JA_SIZES[px]["half"]
    return write_rfnt([full + ({cp: synthetic(cp, full[1], full[2]) for cp in TEST_JA_FULL},),
                       half + ({cp: synthetic(cp, half[1], half[2]) for cp in TEST_JA_HALF},)])


def test_fonts():
    """(rubi_ja16.rfnt, rubi_latin.rfnt) bytes of the synthetic test fonts: the release files' strike shapes."""
    ja = test_ja(16)
    latin = write_rfnt([LATIN_SYMBOLS + ({cp: synthetic(cp, 12, 12) for cp in LATIN_SYMBOL_CPS},),
                        LATIN_STRIKE + ({cp: synthetic(cp, 6, 12) for cp in TEST_LATIN_EN},),
                        READING_FULL + ({cp: synthetic(cp, 8, 8) for cp in TEST_READING_FULL},),
                        READING_HALF + ({cp: synthetic(cp, 4, 8) for cp in TEST_READING_HALF},)])
    return ja, latin


def cmd_test(args):
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    ja, latin = test_fonts()
    (out / "test_ja16.rfnt").write_bytes(ja)
    (out / "test_ja12.rfnt").write_bytes(test_ja(12))
    (out / "test_latin.rfnt").write_bytes(latin)
    return 0


# ---- the built-in font (ui/font_builtin.c)
BUILTIN_HEAD = """/* The built-in font (ui/font.h): the 95 printable ASCII characters, 6 x 8 cells (the glyphs are misc-fixed 5x8's, a
 * column of space on their right), baseline 7 rows down. Generated by tools/make_font.py builtin from {member} in
 * {url}
 * (sha256 {sha}),
 * {licence}. Do not edit: change the generator. */
#include "font.h"

static const uint8_t bits[95 * 8] = {{
"""


def cmd_builtin(args):
    path = source_path("misc-fixed", Path(args.cache) if args.cache else cache_dir())
    props, glyphs = parse_bdf(archive_member(path, "5x8.bdf"))
    lines = []
    for cp in range(0x20, 0x7F):
        rows, clipped = place(glyphs[cp], 6, 8, 7)
        if clipped:
            raise SystemExit(f"U+{cp:04X}: {clipped} pixels outside the 6 x 8 cell")
        art = "".join("|" + "".join("#" if r >> (5 - c) & 1 else "." for c in range(6)) for r in rows)
        ch = chr(cp) if cp not in (0x5C, 0x2A, 0x2F) else "U+%04X" % cp
        lines.append("    " + ", ".join(f"0x{(r << 2) & 0xFF:02X}" for r in rows) + f", /* {ch} {art}| */")
    src = SOURCES["misc-fixed"]
    text = BUILTIN_HEAD.format(member="5x8.bdf", url=src["url"], sha=src["sha256"], licence=src["licence"])
    text += "\n".join(lines) + "\n};\n\n"
    text += ("const RubiFont rubi_font_builtin = {\n"
             "    {{NULL, bits, 95, 0x20, 8, RUBI_FONT_BUILTIN_PX, 6, 8, 7, 6, 1}},\n"
             "    1,\n};\n")
    Path(args.out).write_text(text, "utf-8")
    return 0


# ---- the dictionary bundle and the farm's lines (local only)
VJ_HEADER = struct.Struct("<8sIIIIQQQQQ")
HASH_RECORD = struct.Struct("<QQIHH")
POSTING = struct.Struct("<QIHH")
PAGE_HEADER = struct.Struct("<4sIQ")


def vjdict_entries(path: Path):
    """(spelling, reading, definition) of every entry of a Rubi .vjdict (format 2 or 3), each once."""
    with path.open("rb") as f:
        head = f.read(4096)
        magic, version, _hs, _count, _rs, page, data_off, size, buckets, pages = VJ_HEADER.unpack_from(head, 0)
        if magic not in (b"VJDICT2\0", b"VJDICT3\0"):
            raise SystemExit(f"{path}: not a format 2 or 3 .vjdict")
        offsets = {}
        for p in range(pages):
            f.seek(page * (1 + p))
            block = f.read(page)
            pmagic, take, _following = PAGE_HEADER.unpack_from(block, 0)
            if pmagic != b"VJHP":
                continue
            for slot in range(take):
                _h, group_off, n, key_len, _flags = HASH_RECORD.unpack_from(block, PAGE_HEADER.size +
                                                                            slot * HASH_RECORD.size)
                f.seek(group_off + key_len)
                postings = f.read(n * POSTING.size)
                for k in range(n):
                    entry_off, length, _rules, _hint = POSTING.unpack_from(postings, k * POSTING.size)
                    offsets[entry_off] = length
        for off in sorted(offsets):
            f.seek(off)
            payload = f.read(offsets[off])
            if version == 3:
                payload = payload[4:]
            parts = payload.split(b"\0")
            if len(parts) >= 3:
                yield tuple(p.decode("utf-8", "replace") for p in parts[:3])


def kanji_block(text: str) -> int:
    """Rubi's vjo_kanji_block: where the trailing "漢=meaning" lines start (len(text) when there are none)."""
    end = len(text)
    block = end
    while end > 0:
        line = text.rfind("\n", 0, end) + 1
        s = text[line:end]
        cp = ord(s[0]) if s else 0
        if not ((0x3400 <= cp <= 0x9FFF or 0xF900 <= cp <= 0xFAFF or 0x20000 <= cp <= 0x3FFFF) and len(s) > 2
                and s[1] == "="):
            break
        block = line
        if not line:
            break
        end = line - 1
    return block


def count_into(counter: dict, text: str):
    for ch in text:
        cp = ord(ch)
        if cp >= 0x20:
            counter[cp] = counter.get(cp, 0) + 1


def dictionary_counts(paths):
    """{part: {cp: occurrences}} for headwords (spelling and reading), definitions and kanji lines."""
    parts = {"headwords": {}, "definitions": {}, "kanji lines": {}}
    for path in paths:
        for spelling, reading, definition in vjdict_entries(Path(path)):
            count_into(parts["headwords"], spelling)
            count_into(parts["headwords"], reading)
            k = kanji_block(definition)
            count_into(parts["definitions"], definition[:k])
            count_into(parts["kanji lines"], definition[k:])
    return parts


def farm_counts(paths):
    """{title: {cp: occurrences}} of the hook farm's lines.jsonl(.zst) files (their 'text')."""
    out = {}
    for path in paths:
        p = Path(path)
        raw = subprocess.run(["zstd", "-dc", str(p)], check=True, capture_output=True).stdout \
            if p.suffix == ".zst" else p.read_bytes()
        counter = out.setdefault(p.parent.name.split(" ")[0], {})
        for line in raw.decode("utf-8").splitlines():
            if line.strip():
                count_into(counter, json.loads(line).get("text") or "")
    return out


def cmd_extra(args):
    counts = {}
    for part in dictionary_counts(args.dict).values():
        for cp, n in part.items():
            counts[cp] = counts.get(cp, 0) + n
    covered = set(required_ja()) | set(range(0, 0x20))
    rank = sorted((cp for cp in counts if cp not in covered and not (0xD800 <= cp <= 0xDFFF)),
                  key=lambda cp: (-counts[cp], cp))[:args.limit]
    digests = ", ".join(f"{Path(d).name} sha256 {sha256_file(Path(d))}" for d in args.dict)
    lines = ["# The dictionary bundle's code points outside the Japanese fonts' required set, most frequent first:",
             "# tools/make_font.py takes as many as fit RUBI_BUDGET_XB_FONT (docs/fonts.md). Generated by",
             f"# tools/make_font.py extra from {digests}; occurrences after each.",
             *(f"U+{cp:04X}  # {counts[cp]}" for cp in rank)]
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text("\n".join(lines) + "\n", "utf-8")
    print(f"{len(rank)} code points written (of {len(counts)} distinct in the bundle)")
    return 0


def coverage_line(name, counts, has):
    distinct = len(counts)
    occ = sum(counts.values())
    miss = {cp: n for cp, n in counts.items() if not has(cp)}
    mocc = sum(miss.values())
    top = " ".join(f"U+{cp:04X}" for cp, _ in sorted(miss.items(), key=lambda kv: -kv[1])[:12])
    return (f"  {name}: {distinct:,} distinct, {distinct - len(miss):,} covered ({100 * (distinct - len(miss)) / max(distinct, 1):.2f} %); "
            f"{occ:,} characters, {100 * (occ - mocc) / max(occ, 1):.4f} % covered; most frequent missing: {top or '-'}")


def cmd_coverage(args):
    fonts = Path(args.fonts)
    ja = read_rfnt((fonts / f"rubi_ja{args.px}.rfnt").read_bytes())
    latin = read_rfnt((fonts / "rubi_latin.rfnt").read_bytes())
    ja_set = set().union(*(set(s[5]) for s in ja))
    en_set = set().union(*(set(s[5]) for s in latin if s[0] == 12))
    rd_set = set().union(*(set(s[5]) for s in latin if s[0] == 8))
    print(f"rubi_ja{args.px}.rfnt: {len(ja_set):,} code points; rubi_latin.rfnt: {len(en_set):,} at 12 px, "
          f"{len(rd_set):,} at 8 px")
    if args.dict:
        parts = dictionary_counts(args.dict)
        print("dictionary bundle (" + ", ".join(Path(d).name for d in args.dict) + "):")
        print(coverage_line(f"headwords at {args.px} px, else 12 px", parts["headwords"],
                            lambda cp: cp in ja_set or cp in en_set))
        print(coverage_line("definitions at 12 px, else the Japanese size", parts["definitions"],
                            lambda cp: cp in en_set or cp in ja_set))
        print(coverage_line(f"kanji lines (kanji at {args.px} px, the rest at 12 px)", parts["kanji lines"],
                            lambda cp: cp in en_set or cp in ja_set))
        print(coverage_line("headwords' kana as 8 px readings", {cp: n for cp, n in parts["headwords"].items()
                                                                if 0x3040 <= cp <= 0x30FF},
                            lambda cp: cp in rd_set))
    if args.lines:
        farm = farm_counts(args.lines)
        print("hook farm lines:")
        total = {}
        for title, counts in sorted(farm.items()):
            print(coverage_line(title, counts, lambda cp: cp in ja_set or cp in en_set))
            for cp, n in counts.items():
                total[cp] = total.get(cp, 0) + n
        print(coverage_line("all titles", total, lambda cp: cp in ja_set or cp in en_set))
    return 0


def cmd_fetch(args):
    cache = Path(args.cache) if args.cache else cache_dir()
    for name in SOURCES:
        print(f"{name}: {source_path(name, cache)}")
    return 0


def cmd_dump(args):
    strikes = read_rfnt(Path(args.file).read_bytes())
    for spec in args.cps:
        cp = int(spec[2:], 16) if spec.upper().startswith("U+") else ord(spec)
        for px, w, h, ascent, advance, glyphs in strikes:
            if px == args.px and cp in glyphs:
                print(f"U+{cp:04X} {px} px {w}x{h} ascent {ascent} advance {advance}")
                for r in glyphs[cp]:
                    print("  " + "".join("#" if r >> (w - 1 - c) & 1 else "." for c in range(w)))
                break
        else:
            print(f"U+{cp:04X}: not at {args.px} px")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("fetch")
    p.add_argument("--cache")
    p.set_defaults(fn=cmd_fetch)
    p = sub.add_parser("build")
    p.add_argument("--out", required=True)
    p.add_argument("--cache")
    p.add_argument("--sizes", default="16,14,12")
    p.add_argument("--extra", help="another extra code point list (default tools/fonts/extra_ja.txt)")
    p.set_defaults(fn=cmd_build)
    p = sub.add_parser("test")
    p.add_argument("--out", required=True)
    p.set_defaults(fn=cmd_test)
    p = sub.add_parser("builtin")
    p.add_argument("--out", required=True)
    p.add_argument("--cache")
    p.set_defaults(fn=cmd_builtin)
    p = sub.add_parser("extra")
    p.add_argument("--dict", action="append", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--limit", type=int, default=4000)
    p.set_defaults(fn=cmd_extra)
    p = sub.add_parser("coverage")
    p.add_argument("--fonts", required=True)
    p.add_argument("--px", type=int, default=16)
    p.add_argument("--dict", action="append", default=[])
    p.add_argument("--lines", action="append", default=[])
    p.set_defaults(fn=cmd_coverage)
    p = sub.add_parser("dump")
    p.add_argument("file")
    p.add_argument("px", type=int)
    p.add_argument("cps", nargs="+")
    p.set_defaults(fn=cmd_dump)
    args = ap.parse_args()
    return args.fn(args)


if __name__ == "__main__":
    sys.exit(main())
