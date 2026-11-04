# 0005: Bitmap fonts in one file on the Memory Stick, indexed by code point, and a built-in ASCII font

**Context.** The PSP has no UI toolkit a plugin can draw with. The firmware's PGF fonts need libfont, a user-mode
library that would take game memory, or a PGF decoder of our own. Rubi for Vita draws Japanese at 3.1 mm; at 480 × 272,
16 px is 3.2 mm on a PSP-3000, 12 px only 2.4 mm. Game text decoded from CP932 includes NEC and IBM extensions beyond
JIS X 0208, and CP932's 0x8160 becomes U+FF5E.

**Decision.** `rubi.rfnt`: 1-bit glyphs indexed by code point (32-bit), in three sets: 16 px Japanese by default (12
and 14 px as options; every code point Rubi's CP932 decoder can produce, Latin-1, General Punctuation, Rubi's UI
symbols, and as many of the dictionary's other kanji as the budget allows), 12 px English, 8 px readings (kana and
ASCII). `tools/make_font.py` builds it from pinned, freely redistributable pixel fonts and reports their coverage. It is
a release asset, not committed, read whole at open (≤ 320 KiB). A 95-glyph 6 × 8 ASCII font is compiled into
`rubi_ui.prx` for messages when the file is missing.

**Consequences.** No firmware dependency and no game memory; one read at open; deterministic rendering for golden
tests. Characters outside the font are drawn as boxes and logged once.

**Alternatives.** The firmware's `jpn0.pgf` through our own decoder (better looking, no asset; more code, and PPSSPP
ships replacement fonts, so tests would not see the console's glyphs). Reading glyphs one at a time from the Memory
Stick (less RAM, many small reads at each open).
