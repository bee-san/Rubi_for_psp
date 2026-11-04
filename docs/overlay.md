# The overlay: rendering, layout, input and screens

What `rubi_ui.prx` draws over the frozen game and how its buttons work (design §6.2-6.4, §7, §12, ADR-0005,
ADR-0012). The code is five platform-neutral libraries in `ui/`: no allocation, no PSP call, every buffer the
caller's, host-tested with gcc and clang under ASan and UBSan, and built with psp-gcc `-Os` into the UI module
(`ui/overlay.mk`). Fonts are in [fonts.md](fonts.md).

| Library | What |
|---|---|
| `ui/render.c` | fills, dimming (a blend toward black), blends, outlines, 1-bpp glyphs, restoring from the frame backup; the four pixel formats, any stride; damage rectangles |
| `ui/font.c`, `ui/font_builtin.c` | the `.rfnt` reader (bounds-checked, fuzzed) and the built-in 6 × 8 ASCII font |
| `ui/layout.c` | the text area with readings, the entry panel from Rubi's styled entry, single lines (status, footer, messages) |
| `ui/nav.c` | Rubi for Vita's cursor model over the layout's rows, the d-pad and nub rules, the buttons |
| `ui/boxdraw.c` | the box drawer without touch (□'s region, Cancel's box), written here from design §7 |
| `ui/screens.c` | the states (reading, a message, the box drawer), draw order, redrawing only what changed, §12's messages, the message-only band |

Rubi for Vita's code is compiled from the submodule, unchanged: `core/text_rows.c` (the cursor), `core/linebreak.c`
(line breaks), `core/stick_cursor.h` (the nub), `core/utf.c`; the entry is `core/styled.c`'s `vjo_styled_entry`
output, which the dictionary part builds. `ui/nav.c`'s frame ports Rubi's `shell/overlay.cpp` (`frame_body`,
`input_overlay`: the repeat, the stick's step, the history requests), which is C++ over paf and cannot be compiled
here. The box drawer is not Rubi's `core/region_select.c` (the Vita's 960 × 544 selector with touch): it is written
for the PSP from design §7's rules, with its own speed curves.

## The screen at 480 × 272

With the default 16 px Japanese (`[psp] font_px_ja = 16`):

| Area | Rows (y) | What |
|---|---|---|
| text | 0 to 106 at most | up to 4 rows of 26 px: an 8 px readings row, a 16 px Japanese row, 2 px; 464 px wide between 8 px margins (29 full-width characters); ▲ / ▼ in the right margin when there is more text above / below. The area fits a shorter text (1 to 4 rows), as Rubi's header does, and the panel moves up |
| separator | the text's bottom + 1 | 1 px, x 8 to 472, Rubi's separator grey (white at 0.3 over black) |
| entry panel | separator + 3 to 240 | Rubi's styled entry, notes above it and `config.ini` warnings after it in red; 12 px lines take 13 px, 16 px lines 17, a blank line 6; ▲ / ▼ in the right margin; L / R scroll it a line |
| status line | 243 | 12 px, on an opaque band (y 241 to 272, Rubi's band colour); a status with Japanese (drawn at the Japanese size) is lowered to stay in the band's rows above the footer |
| footer | 258 | 12 px |

At 14 px the text rows are 24 px, at 12 px 22 px (`rubi_geometry`). Under four rows of text the panel holds ten
12 px lines, the design's "about nine" [computed: (240 − 110) / 13].

The game behind the overlay is the frame backup dimmed to 26/256 of its brightness, Rubi for Vita's panel (black at
0.9); behind the box drawer to 166/256 (Rubi's region layer, black at 0.35). Text uses Rubi's colours
(`core/styled.h`): the text white, the word at the cursor `VJO_RGB_HIGHLIGHT`, readings `VJO_RGB_READING`, the
entry's spans their own, the earlier-line neighbours and the footer `VJO_RGB_RANK`, the status `VJO_RGB_DIM` (errors
`VJO_RGB_ERROR`).

**Readings** (the owner's request; Rubi for Vita has none over its text): one `VjoRuby` per word or kanji run, as
`vjo_sentence_rubies` gives them, centred over its base. A reading wider than its base by at most one reading
character (8 px) overhangs: split between the two sides where both allow, each side onto a kana of no base by at most
half its width, or onto the margin at a row's start or end. Otherwise the base is spaced out to the reading's width,
the space spread 1:2:1 around its characters (うけたまわ over 承). So a reading never covers another one, never leaves
the screen, and stays within one reading character of its base (host-tested on 3,000 random texts). A base that spans
a line break carries its reading over the part before the break. Rows break by Rubi's `core/linebreak.c` rules,
never inside a base; with no allowed place in a row, at the width.

**The entry panel** draws `vjo_styled_entry`'s UTF-16 text with each span's colour and size: the headword, its reading
and the rank badge, the conjugation line, the definition, the kanji lines, the other dictionaries' entries and
`More entries omitted. Look up a specific reading.`, as Rubi builds them (and clips: a long definition ends with `…`,
its kanji lines kept). Spans at 16 px come from the Japanese file; spans at 12 px from the English set, and a
character it lacks at the Japanese size, its line then as tall (a VNDB entry's `Haizawa Kazuki (灰沢 一樹)`, a
monolingual definition). English lines break after spaces, Japanese by Rubi's rules.

**The status line** shows the newest of its slots: `Looking up words…`, a status (the text's source, OCR progress, a
§12 status), the queue line (with mining on) and the card's status, as Rubi's body orders them; `config.ini`'s
warnings go after the entry in red instead, scrolled with L / R. **The footer** names the system's buttons:
`←→ word ↑↓ row ○ card × box □ region △ source  L+R close` on a console whose confirm button is ○ (× and ○ swap
elsewhere; `card` only with mining on; `char` in Character mode; the toggle by the name the caller gives, `SELECT
close` for `toggle_button = select`).

## Buttons

| Button | In the text | In the box drawer |
|---|---|---|
| Left / Right | a word (Whole word: past the matched word) or a character (Character), in reading order across rows; a one-row text goes round its ends on a fresh press; held: after 0.35 s, every 100 ms | 1 px; held: after 0.25 s on its own from 15 px/s, gaining 400 px/s each second, up to 400 px/s |
| Up / Down | a row, keeping the column; Up on the top row asks for this game's earlier line, Down on an earlier line's last row for the line after (the d-pad's only, as Rubi's); held: after 0.35 s, every 150 ms (Rubi's overlay) | 1 px, as Left / Right |
| the nub | a character a step in both modes (13 steps in the first second held, then 20 a second, Rubi's `stick_cursor.h`); the word is looked up once the cursor rests `stick_lookup_ms`; nothing within `stick_dead_zone` | beyond the dead zone 20 px/s, rising to 120 px/s at half the push and 480 px/s at a full push |
| L or R alone | scrolls the definition a line up or down; held, as Left / Right | |
| the toggle (L + R) | closes, only when all its buttons are pressed from released within 300 ms of each other | closes |
| Enter (○ or × by the system's setting) | saves the shown word as a card (mining on) | the first corner, then the box |
| Cancel | opens the box drawer for a box read once | takes the corner back; with none, leaves |
| △ | released within 1 s: the text's source, then the next; held 1 s: reads the whole screen once | |
| □ | released within 1 s: the box drawer for the dialogue region; held 1 s: the full screen is the region | held 1 s: the full screen is the region |

Buttons held as the overlay opens (the chord that opened it) count only once let go; a nub pushed then moves nothing
until it rests. In the drawer the cursor starts in the screen's middle; each axis takes one arrow, and an arrow held
from before the drawer opened moves nothing until pressed again; Enter and Cancel act before the frame's movement. A
box under 16 × 16 px (design §7: Rubi's 32 × 32 of 960 × 544) is refused, its size shown in red until it changes,
and the drawer stays. The hint line at the top says what Enter and Cancel do (`Use this box? 120 x 40 · ←→↑↓ corner
· ○ use · × undo`; Cancel's box asks `Read this box?`). Crossing the 480 px screen takes 1.92 s with a held d-pad
(design §7's target: about 2 s) and 1.00 s with the nub fully pushed [measured: the host model at 60 Hz frames,
`ui/boxdraw.c`; 1.93 s and 1.00 s at 30 Hz; not on a console].

## States, order and redraws

A screen is reading (the text, the panel, the status line, the footer), a message (centred lines over the dimmed
frame, with `L+R close` when the overlay stays open), or the box drawer. Each setter marks what it changes; a draw
restores only those rectangles from the frame backup and redraws everything inside them: a moved highlight redraws
its rows, a new entry the panel, a status the status line, the readings as they arrive the text rows, a moved box
its four edges, the cursor and the hint. A text whose row count differs moves the panel, so everything is drawn
again. The open's first draw is the dimmed frame and the status line, before any text arrives; then the text, the
entry, and the readings as they arrive (design §6.2). Host tests check that the pixels outside a redraw are untouched
and that every sequence of partial redraws gives exactly a full redraw's picture.

## Messages (design §12)

| Message | Where |
|---|---|
| `OCR off: not enough memory (P9: 2,900 KiB free, 3,379 KiB needed)` | the status line |
| `Rubi: not enough memory to open (P9: 1,800 KiB free, 2,754 KiB needed)` | the message-only band, 2 s |
| `Last L + R: not enough memory (log.txt)`, `Rubi's start record was reset`, `Last L + R: the game did not reach a frame within 0.5 s (loading?)`, `Last time the overlay stopped responding and was closed (log.txt)`, `Rubi was off last time: the game before it did not end through Quit (the PSP was turned off, or the game stopped). It is on again.`, `The overlay was off last time: the PSP stopped while it was open (log.txt)` | a note at the top of the panel, in red, at the open that reports it (as Rubi shows its notice) |
| `config.ini: unknown setting 'hotkey'` (the settings part's words) | after the entry, in red |
| `Font file missing: SEPLUGINS/rubi/rubi_ja16.rfnt`, `Font file damaged: …` | the message screen, the built-in font |
| `No dictionary: copy plaintext.vjdict to dict/` | the panel, in place of an entry |
| `OCR off: models/VOCR6.2_S_w8.vocr is missing or damaged`, `Hooks off: hooks.bin is missing`, `OCR: this title's hook does not match this version (log.txt)` (△'s source line), `Card not saved: …` (Rubi's status) | the status line |
| `Reinstall Rubi: rubi.prx and rubi_ui.prx are from different builds` | the message screen |
| `Memory Stick removed: the overlay was closed` | the message screen, 2 s, then the close |

`rubi_message_text` writes each (`RubiMsgArgs` carries the partition, the KiB figures with their thousands
separators, a path, the detail); `rubi_message_place` and `rubi_message_hold_ms` say where and how long. The design
gave no words for the `open=1` note and has one row for a missing or damaged font file; the words of the `open=1`
note and of `Font file damaged: …` are this part's. Every message is ASCII or one of the built-in
font's stand-ins (`…` as `...`), so it draws without the font files. The 2 s waits are the caller's (`busy_until`,
design §6.6).

**The message-only band** (`rubi_band_show`, `rubi_band_restore`): the top 16 rows of the frozen frame are saved into
the tier's 32 KiB band buffer (30,720 B at 480 px and 8888, 15,360 B at the 16-bit formats [computed]), an opaque band
with the line in the built-in font is drawn over them, and after the 2 s the rows are put back exactly. A buffer too
small draws nothing, and `rubi_band_restore` takes the buffer's size too.

## Using the libraries in `rubi_ui.prx`

At an open, after the freeze: read the two font files into the `RUBI_BUDGET_XB_FONT` block and `rubi_font_load` each
(on an error, show `RUBI_MSG_FONT_MISSING` / `_DAMAGED` with the built-in font: with one file alone the libraries draw
with the built-in font as with none); `rubi_screen_init`, `rubi_screen_footer` (with the toggle's name),
the status, `rubi_screen_draw` (the dimmed frame and the status line); `rubi_screen_text`, draw; the entry
(`rubi_screen_entry` with the dictionary part's `VjoStyled`, `rubi_screen_highlight`), draw; the readings as each range
arrives (`rubi_screen_rubies`), draw. `rubi_nav_begin` with the buttons held then; each frame `rubi_nav_frame` with the
kernel buffer's buttons, the nub and the clock, the layout's rows (`rubi_screen_rows`) and the matched word's end, then
act on its `RUBI_ACT_*` bits (a lookup at the cursor, a scroll, an earlier line, a card, the source, the box drawer
through `rubi_screen_box`, the close) and draw. Draws go to the shown buffer through its uncached mirror, the
background from the backup (ADR-0002).

The state lives where the caller puts it [measured: psp-gcc 15.2 `-Os`, `sizeof`]: `RubiScreen` 20,744 B (its text
layout 14,652 B, up to 1,024 characters and 64 rows; its panel 2,012 B, up to 256 lines), `RubiNav` 416 B (with the
box drawer), a `RubiFont` 196 B. The texts, readings and entry passed in are the caller's and must stay in place
until replaced.

**Size in the UI module** [measured: psp-gcc 15.2 `-Os`, `ui/libcheck`, 2026-11-04]: 36,343 B of code (render 6,180,
font 2,033, the built-in font 980, layout 9,553, navigation 2,792, the box drawer 1,360, screens 9,296, Rubi's
`text_rows.c` and `linebreak.c` 4,149), no data, plus `core/fmt.c` and Rubi's `utf.c` (2,932 B, shared with other
parts). With the state above in bss that is about 59 KiB [computed: 36,343 + 2,932 + 20,744 + 416 + 196 B] of
`RUBI_BUDGET_XB_UI_MODULE`'s 320 KiB, inside the design's 40-80 KiB [estimate] for the renderer, layout, navigation,
the built-in font and glue. The deepest stack chain from a draw and a navigation frame is 1,952 B of ours (the
biggest frame `rubi_screen_draw`'s 888 B) [measured: `tools/check_psp.py` on `ui/libcheck`], within RubiUi's 32 KiB.
The gate's psp lane builds `ui/libcheck` (the libraries alone, as `rubi_ui.prx` links them) and checks its imports
(the kernel's libc only), frames, chains and link map; it is never installed.

## Tests

`host/tests/test_render.c` (golden checksums per format with an odd stride, clipping at every edge, the stride's
padding untouched, dimming, blending, restoring, bad framebuffers, damage merging), `test_font.c` (lookups, the
built-in font, 28 crafted rejections, 8,000 mutation rounds whose survivors are looked up and drawn),
`test_layout.c` (rows and Rubi's break rules, mixed scripts, the readings rule on fixed cases at 16 and 12 px and on
3,000 random texts at each of 16, 14 and 12 px, readings left out, more than four rows, the earlier-line neighbours, a
VNDB entry's golden, a definition longer than the panel, single lines, the 12 px fallbacks both ways, the
missing-glyph box), `test_nav.c` (Rubi's documented cursor behaviour, the repeat's timing, the nub and its d-pad-only
history rule, scroll, the close rule, release and hold, the box drawer's speeds, minimum and buttons),
`test_screens.c` (every message, the newest status slot, a Japanese status inside its band, the first draw, partial
redraws equal to full ones, the box drawer's hint words, a refused size in red, moved box edges, the toggle's name,
the message state, the band), `tools/tests/test_make_font.py` (the writer, the BDF reader, the CP932 set and the JIS
alternates, the test fonts), and `overlay_sample`, which writes the sample overlay's states as PPM files into the
build directory (`build/host-gcc/overlay_sample_*.ppm`; with the release fonts: `overlay_sample build/fonts /tmp/x`).
The tests use synthetic fonts (16 and 12 px) that `make_font.py test` writes into the build directory.

Nothing here has run on a PSP. The libraries draw the same pixels there as on the host; what a console shows that the
host cannot (the uncached mirror, the display's scan-out, the real nub's resting values for `stick_dead_zone`, how the
d-pad and nub speeds feel) comes with the display part's integration build and its hardware test.
