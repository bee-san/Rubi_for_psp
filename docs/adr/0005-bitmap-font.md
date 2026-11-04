# 0005: A compact 1-bit bitmap font file on the Memory Stick

**Context.** The PSP has no UI toolkit a plugin can draw with. The firmware's PGF fonts need libfont, a
user-mode library that would take game memory, or a PGF decoder of our own. At 480 × 272, 12-16 px pixel
fonts read well.

**Decision.** `rubi.rfnt`: a header, a sorted UTF-16 index, fixed-size 1-bpp glyphs for a 12 px body (16 px
optional) and an 8 px ruby set (kana, ASCII). `tools/make_font.py` builds it from pinned, freely
redistributable pixel fonts with JIS X 0208 coverage (the font helper checks the licences and the coverage).
It is a release asset, not committed. The UI module loads the whole file at open (≤ 256 KiB).

**Consequences.** No firmware dependency and no game memory; one read at open; deterministic rendering for
golden tests. Characters outside the font are drawn as boxes and logged once.

**Alternatives.** The firmware's `jpn0.pgf` through our own decoder (better looking, no asset to ship; more
code, and PPSSPP ships its own replacement fonts, so tests would not see the console's glyphs). A glyph
cache read per character from the Memory Stick (less RAM, many small reads at each open).
