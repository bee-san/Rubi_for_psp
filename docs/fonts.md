# Fonts

The overlay draws with 1-bit bitmap fonts (ADR-0005, design §6.3). They are release assets: built by
`tools/make_font.py` from pinned, freely redistributable pixel fonts, never committed (`*.rfnt` is in `.gitignore`).
The format is in [`ui/font.h`](../ui/font.h); the overlay's use of them is in [overlay.md](overlay.md).

```sh
python3 tools/make_font.py fetch                 # the pinned sources into ~/.cache/rubi-psp-tools/fonts (SHA-256 checked)
python3 tools/make_font.py build --out DIR       # rubi_ja16/14/12.rfnt, rubi_latin.rfnt, FONTS-LICENCES.txt
python3 tools/make_font.py builtin --out ui/font_builtin.c   # the built-in 6 x 8 font (committed: code)
python3 tools/make_font.py dump DIR/rubi_ja16.rfnt 16 U+6F22  # a glyph as text
```

The build is deterministic: two builds give the same bytes [measured: SHA-256 of two builds, 2026-11-04]. The cache
moves with `RUBI_FONT_CACHE` (or `RUBI_TOOLS`). A source whose SHA-256 differs from its pin is refused.

## Sizes chosen, and why

| Use | Size | Source | Why |
|---|---|---|---|
| Japanese text, headwords, kanji lines | 16 px (`font_px_ja = 16`, the default) | Shinonome 16 Gothic | design §6.3: 3.2 mm on a PSP-3000, Rubi on a Vita draws 3.1 mm [estimate, review-rubi-psp-ux §3]; 29 characters a row; the sample at 2× was easy to read |
| options | 14 px, 12 px | Shinonome 14 / 12 | `[psp] font_px_ja`; smaller rows and more of the definition at once |
| readings over the text | 8 px | Misaki Gothic 2nd (8 × 8) | half the base, as furigana is set; Misaki's kana sit in 7 × 7 so neighbours never touch; the "2nd" variant's kana use the full 7 px width, which read better than Misaki Gothic's at this size |
| English, the status line, the footer | 12 px, 6 px wide | misc-fixed 6x12 | 77 characters a line in 464 px; covers Latin-1, Latin Extended-A (romaji macrons), Greek, Cyrillic, punctuation, arrows, mathematical symbols |
| the footer's button symbols (○ × □ △ ← → ↑ ↓ √) | 12 px, 12 wide | Shinonome 12 | at 6 px wide ○ × □ △ could not be told apart in the sample; ▲ ▼ stay narrow, as the scroll marks sit in the 8 px margin |
| messages without the font files | 6 × 8 | misc-fixed 5x8, in `ui/font_builtin.c` | 760 B of glyphs [computed: 95 × 8]; always present (ADR-0012) |

A definition's character that the 12 px set lacks (the Japanese of a monolingual definition, a VNDB name's kanji) is
drawn at the Japanese size and its line takes that height, as the kanji lines mix 16 px kanji with 12 px English. The
other way round, a character at the Japanese size that only the 12 px set has (♥, ★: the build leaves them to it) is
drawn with its 12 px glyph on the same baseline. A 12 px span is looked up in the English set first, so at
`font_px_ja = 12` English text keeps misc-fixed's glyphs. A character no font has is drawn as a box and recorded once
for the log (`RubiFonts.missing`). With only one of the two files loaded the overlay uses the built-in font, as with
none (the caller shows the font message then).

## The files

| File | Strikes | Glyphs | Bytes |
|---|---|---:|---:|
| `rubi_ja16.rfnt` | 16 × 16 (kanji, kana, symbols), 8 × 16 (ASCII, half-width katakana, Latin-1) | 8,228 + 391 | 304,124 |
| `rubi_ja14.rfnt` | 14 × 14, 7 × 14 | 8,678 + 429 | 285,514 |
| `rubi_ja12.rfnt` | 12 × 12, 6 × 12 | 8,679 + 428 | 249,956 |
| `rubi_latin.rfnt` | 12 × 12 symbols, 6 × 12 English, 8 × 8 and 4 × 8 readings | 9 + 1,207 + 192 + 95 | 23,168 |

[measured: `make_font.py build`, 2026-11-04.] The overlay reads one Japanese file and `rubi_latin.rfnt`:
`rubi_ja16.rfnt` and `rubi_latin.rfnt` take 327,424 B of `RUBI_BUDGET_XB_FONT`'s 327,680 B, each rounded to 256 B as
the ledger counts them [measured: the same build]. The build fails if they do not fit.

Each Japanese file holds, in this order:

1. every code point Rubi for Vita's CP932 decoder can produce: its 7,724 double-byte cells (7,326 distinct code points;
   NEC row 13 and the IBM extensions included), ASCII and half-width katakana, 7,484 code points in all [measured:
   `make_font.py`, the mapping checked against `core/hook_cp932.inc`'s SHA-256]. CP932 decodes 0x8160 as U+FF5E, so
   ～ is under U+FF5E;
2. Latin-1, General Punctuation (U+2000-2064), the symbols Rubi's strings use (· ▲ ▼ → … √ and ○ × □ △ ← ↑ ↓), and
   JIS X 0208's own code points for the six cells CP932 decodes elsewhere (〜 ‖ − ¢ £ ¬ beside ～ ∥ － ￠ ￡ ￢), with
   Shinonome's glyph of the cell, because dictionary and UTF-8 hook text use them;
3. as many of [`tools/fonts/extra_ja.txt`](../tools/fonts/extra_ja.txt) as fit: the dictionary bundle's other code
   points, most frequent first (〘 〙 搔 囊 剝 頰 …), less those the 12 px set draws. 958 of its 1,565 fit at
   16 px, 1,446 at 14 and 12 px [measured: the same build]. The list is generated from the bundle with
   `make_font.py extra --dict plaintext.vjdict --dict vndb-names.vjdict` (code points and counts only; the
   dictionaries are never committed).

Where two sources have a glyph, the first in this order wins: Shinonome (JIS X 0208, Latin-1, JIS X 0201), then GNU
Unifont JP at 16 px (NEC row 13, the IBM extensions, the extra kanji; plane-2 kanji from `unifont_all`), or efont
at 14 and 12 px, then at 14 and 12 px Unifont JP's 16 px glyphs scaled down by area (235 and 226 glyphs: those efont
lacks). Blank glyphs stand for Unicode's spaces where no source has one. The 16 px file takes 7,127 glyphs from
Shinonome, 1,483 from Unifont JP and 9 from `unifont_all`; the 14 px file 7,127, 1,745 from efont and 235 scaled; the
12 px file 7,128, 1,753 and 226 [measured: the same build]. In the 8 px readings, ゔ (not in JIS X 0208)
is drawn with Misaki's ヴ.

## Sources and licences

| Source | Pinned file (SHA-256) | Licence | Supplies |
|---|---|---|---|
| Shinonome 0.9.11p1 | [`shinonome-0.9.11p1.tar.bz2`](http://openlab.ring.gr.jp/efont/dist/shinonome/shinonome-0.9.11p1.tar.bz2) (`95663c95…838f`) | public domain: the authors declare they do not exercise their rights (`LICENSE`) | the Japanese files' JIS X 0208, Latin-1 and JIS X 0201 glyphs at 16, 14, 12 px; the 12 px button symbols |
| Misaki 2021-05-05 | [`misaki_bdf_2021-05-05.zip`](https://littlelimit.net/arc/misaki/misaki_bdf_2021-05-05.zip) (`a275f173…e217`) | free: "Unlimited permission is granted to use, copy, and distribute it, with or without modification, either commercially and noncommercially" (`misaki.txt`) | the 8 px readings (Misaki Gothic 2nd) |
| misc-fixed (X.Org font-misc-misc 1.1.3) | [`font-misc-misc-1.1.3.tar.xz`](https://www.x.org/releases/individual/font/font-misc-misc-1.1.3.tar.xz) (`79abe361…8fed`) | public domain ("Public domain font. Share and enjoy.", `COPYING`) | the 12 px English set (6x12); the built-in font (5x8) |
| GNU Unifont JP 17.0.05 | [`unifont_jp-17.0.05.bdf.gz`](https://ftp.gnu.org/gnu/unifont/unifont-17.0.05/unifont_jp-17.0.05.bdf.gz) (`d3a4c98e…3976`), [`unifont_all-17.0.05.hex.gz`](https://ftp.gnu.org/gnu/unifont/unifont-17.0.05/unifont_all-17.0.05.hex.gz) (`7b182454…e574`) | SIL OFL 1.1, or GNU GPL 2 or later with the GNU Font Embedding Exception; used under the GPL | 16 px: NEC row 13, the IBM extensions, the bundle's other kanji (1,484 + 9 glyphs); 14, 12 px: the few glyphs efont lacks, scaled |
| efont Unicode BDF 0.4.2 | [`efont-unicode-bdf-0.4.2.tar.bz2`](http://openlab.ring.gr.jp/efont/dist/unicode-bdf/efont-unicode-bdf-0.4.2.tar.bz2) (`7d3ed2b1…9b73`) | BSD 3-clause (`COPYRIGHT`); its 12 and 14 px fonts hold glyphs of Baekmuk Gulim and Dotum (© Hwan Design Inc.), redistributable with their notice kept and Hwan Design's trademarks acknowledged (`README.baekmuk`), and of public-domain fonts (`README`'s parts list) | 14 and 12 px: NEC row 13, the IBM extensions, the bundle's other kanji |

The full digests are in `tools/make_font.py` (`SOURCES`). Shinonome and efont are served over http only (their
host has no https); the SHA-256 pins make that safe. `make_font.py build` writes `FONTS-LICENCES.txt` beside the files
with every source's pin and its licence in its own words: Shinonome's `LICENSE` and `AUTHORS` (the authors who do not
exercise their rights), Misaki's copyright line and licence, misc-fixed's `COPYING`, Unifont's notice, and efont's
`COPYRIGHT`, its `README`'s parts list and `README.baekmuk` (the Baekmuk notice, kept with the 14 and 12 px files);
the release ships it with the fonts, among the attributions ADR-0010 lists. Under GPL-3.0-only, the release's licence, the Unifont glyphs are used under the GPL
choice of their dual licence; the other sources are public domain, a permissive grant, or BSD.

Considered and not used: M+ bitmap fonts 2.2.4 (free licence; its 12 px kanji are 12 × 13 and Shinonome 12 covers the
same set; [Debian's pinned `xfonts-mplus_2.2.4.orig.tar.xz`](https://deb.debian.org/debian/pool/main/x/xfonts-mplus/)
works if wanted), JF Dot (TrueType repackagings of the same bitmap fonts: reading the BDFs directly needs no
rasteriser), misc-fixed's `k14.bdf`, `12x13ja.bdf`, `18x18ja.bdf` (they cover 0, 6 and 25 of the 97 code points the
14 px set needed beyond Shinonome).

## Coverage

`make_font.py coverage` reads the dictionary bundle and the hook farm's lines locally and prints counts only; its
inputs are private and never committed. [measured: 2026-11-04, `plaintext.vjdict` sha256 `7d8618db…3f9` (the released
file with its key filter) and `vndb-names.vjdict` sha256 `46e1ec9a…405`; the farm's `lines.jsonl.zst` of 19 PSP titles]

| Text | Drawn with | Distinct code points covered | Characters covered |
|---|---|---:|---:|
| headwords and their readings | `rubi_ja16.rfnt`, else the 12 px set | 7,226 of 7,612 (94.93 %) | 99.9913 % of 4,831,008 |
| definitions | 12 px, else the Japanese size | 5,804 of 5,956 (97.45 %) | 99.9997 % of 64,862,926 |
| kanji lines | 16 px kanji, 12 px meanings | 6,718 of 6,927 (96.98 %) | 99.9989 % of 18,805,882 |
| the headwords' kana as 8 px readings | `rubi_latin.rfnt` | 175 of 177 | 99.9995 % (゠ ゟ missing) |
| the hook farm's lines, 18 titles with text | `rubi_ja16.rfnt`, else the 12 px set | 2,513 of 2,513 | 100 % of 546,239 |

At 14 and 12 px, where more of the extra list fits, the headwords' coverage is 7,575 of 7,612 distinct (99.9984 % of
characters), the definitions' 99.9999 % and the kanji lines' 99.9998 % [measured: the same inputs]. What is missing
at 16 px is rare kanji (the most frequent: 𦬇 U+26B07, 鰘, 螈, 迱) that no budget-sized file can hold with the CP932
set; each is drawn as a box and logged once.
