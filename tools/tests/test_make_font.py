#!/usr/bin/env python3
"""tools/make_font.py does what the overlay relies on (run by ctest as `make_font`; no download): the .rfnt writer and
reader agree with ui/font.h's format, BDF glyphs land in their cells, the CP932 set is Rubi's decoder's (its SHA-256),
JIS X 0208's cells get both of their code points, the test fonts are deterministic, the committed extra list holds no
required code point, and the kanji-line rule is Rubi's."""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import make_font as m  # noqa: E402

BDF = b"""STARTFONT 2.1
FONT -test-test-medium-r-normal--8-80-75-75-c-80-iso10646-1
SIZE 8 75 75
FONTBOUNDINGBOX 8 8 0 -1
STARTPROPERTIES 2
FONT_ASCENT 7
FONT_DESCENT 1
ENDPROPERTIES
CHARS 3
STARTCHAR A
ENCODING 65
SWIDTH 500 0
DWIDTH 6 0
BBX 5 7 0 0
BITMAP
20
50
88
F8
88
88
88
ENDCHAR
STARTCHAR g
ENCODING 103
DWIDTH 6 0
BBX 4 5 1 -1
BITMAP
70
90
70
10
E0
ENDCHAR
STARTCHAR unencoded
ENCODING -1
DWIDTH 6 0
BBX 1 1 0 0
BITMAP
80
ENDCHAR
ENDFONT
"""


def main() -> int:
    fails = 0

    def expect(cond, what):
        nonlocal fails
        if not cond:
            fails += 1
            print(f"FAIL {what}")

    # BDF: two encoded glyphs (the unencoded one skipped), metrics and bitmaps
    props, glyphs = m.parse_bdf(BDF)
    expect(props.get("ascent") == 7 and props.get("descent") == 1, "BDF properties")
    expect(sorted(glyphs) == [65, 103], "BDF encodings (ENCODING -1 skipped)")
    a = glyphs[65]
    expect((a.w, a.h, a.xoff, a.yoff, a.dwidth) == (5, 7, 0, 0, 6) and a.rows[3] == 0b11111, "BDF A")
    # placed in a 6 x 8 cell with the baseline 7 rows down: A's bottom row on the baseline's row above
    rows, clipped = m.place(a, 6, 8, 7)
    expect(clipped == 0 and rows[0] == 0b001000 and rows[3] == 0b111110 and rows[6] == 0b100010 and rows[7] == 0,
           "A in its cell")
    rows, clipped = m.place(glyphs[103], 6, 8, 7)  # g: one pixel left in, its descender on the last row
    expect(clipped == 0 and rows[7] == 0b011100 and rows[3] == 0b001110, "g's descender in the cell")
    rows, clipped = m.place(a, 4, 8, 7)  # a cell too narrow: the pixels past it counted, not written
    expect(clipped == 5 and all(r < 16 for r in rows), "clipped pixels counted")

    # the writer and the reader: ui/font.h's layout
    strikes = [(16, 16, 16, 14, 16, {0x3042: [0xFFFF] + [0x8001] * 14 + [0xFFFF], 0x4E00: [0] * 7 + [0xFFFF] + [0] * 8}),
               (16, 8, 16, 14, 8, {0x41: [0x18] * 16})]
    data = m.write_rfnt(strikes)
    expect(data[:4] == b"RFNT" and struct.unpack_from("<HHHHI", data, 4) == (1, 32, 2, 0, len(data)), "the header")
    expect(struct.unpack_from("<I", data, 16)[0] == m.fnv1a(data[32:]), "the checksum: FNV-1a of what follows the header")
    for s in range(2):
        px, w, h, ascent, advance, flags, _r, count, index_off, bits_off = struct.unpack_from("<BBBBBBHIII", data,
                                                                                          32 + 32 * s)
        expect(index_off % 4 == 0 and index_off >= 32 + 64 and bits_off >= index_off + 4 * count, f"strike {s} offsets")
        expect(flags == 0 and px == 16, f"strike {s} fields")
    back = m.read_rfnt(data)
    expect([(s[0], s[1], s[2], s[3], s[4]) for s in back] == [s[:5] for s in strikes], "strikes read back")
    expect(back[0][5] == strikes[0][5] and back[1][5] == strikes[1][5], "glyphs read back")
    first_bits = struct.unpack_from("<I", data, 32 + 16)[0]
    expect(data[first_bits:first_bits + 2] == b"\xff\xff", "a 16 px row is 2 bytes, the leftmost pixel high")
    try:
        m.write_rfnt([(16, 33, 16, 14, 16, {1: [0] * 16})])
        expect(False, "a 33 px cell is refused")
    except ValueError:
        pass
    try:
        m.read_rfnt(data[:-1])
        expect(False, "a truncated file is refused")
    except (ValueError, struct.error):
        pass

    # CP932: Rubi's decoder's set, checked against core/hook_cp932.inc's SHA-256 (cp932_mapping raises otherwise)
    cps = m.cp932_codepoints()
    expect(len(cps) == 7484, f"the decoder's code points: {len(cps)}")
    expect(0xFF5E in cps and 0x301C not in cps, "CP932 0x8160 is U+FF5E, not U+301C")
    expect(0x2460 in cps and 0x9AD9 in cps and 0xFA11 in cps, "NEC row 13 and the IBM extensions are in")
    expect(0x41 in cps and 0xFF71 in cps and 0x7F not in cps, "ASCII and half-width katakana; no DEL")
    expect(m.jis_unicode(0x2141) == (0xFF5E, 0x301C), "JIS 1-33: both code points")
    expect(m.jis_unicode(0x3021) == (0x4E9C, None), "JIS 16-01 is 亜, once")
    expect(m.jis_unicode(0x2020) == (None, None), "outside the cells")
    req = m.required_ja()
    expect(len(req) == len(set(req)), "the required set has no duplicate")
    for cp in (0xB7, 0x25B2, 0x25BC, 0x2192, 0x2026, 0x221A, 0xE9, 0x2014):
        expect(cp in req, f"U+{cp:04X} is required")

    # the extra list: generated from the bundle, none of it already required, parsed as written
    extra = m.read_extra()
    expect(len(extra) > 1000 and len(set(extra)) == len(extra), "the extra list")
    expect(not set(extra) & set(req), "no required code point in the extra list")

    # the test fonts: deterministic, the release files' strike shapes
    ja1, la1 = m.test_fonts()
    ja2, la2 = m.test_fonts()
    expect(ja1 == ja2 and la1 == la2, "the test fonts are deterministic")
    ja = m.read_rfnt(ja1)
    la = m.read_rfnt(la1)
    expect([s[:3] for s in ja] == [(16, 16, 16), (16, 8, 16)], "the test Japanese file's strikes")
    expect([s[:3] for s in la] == [(12, 12, 12), (12, 6, 12), (8, 8, 8), (8, 4, 8)], "the test Latin file's strikes")
    expect(0x7070 in ja[0][5] and 0x7070 not in la[1][5], "灰: Japanese, not English (the fallback's case)")
    expect(ja[1][5][0x20] == [0] * 16, "a blank space")

    # the kanji-line rule (Rubi's vjo_kanji_block)
    text = "library\n\n図=map; drawing\n書=write"
    expect(m.kanji_block(text) == text.index("図"), "kanji lines found")
    expect(m.kanji_block("no kanji lines") == len("no kanji lines"), "none")
    expect(m.kanji_block("図=map") == 0, "a text of kanji lines only")
    expect(m.kanji_block("図=") == len("図="), "a kanji line needs a meaning")

    expect(m.font_budget() == 320 * 1024, "RUBI_BUDGET_XB_FONT read from the budget header")
    expect(m.rounded(1) == 256 and m.rounded(256) == 256 and m.rounded(257) == 512, "the ledger's 256 B rounding")
    print("make_font: " + ("FAIL" if fails else "PASS"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
