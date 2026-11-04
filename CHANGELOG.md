# Changelog

## Unreleased

- The overlay's machinery (docs/display.md): the game's display and controller calls hooked (the syscall table on a
  CFW, the game's import stubs under PPSSPP); L + R with Rubi for Vita's 300 ms chord window, every button hidden from
  the game from the chord until all are released after the close, ARK-4's exit chords still working with L + R
  pressed first; the game frozen at its next display call while `rubi_ui.prx` (loaded into extra RAM beforehand)
  draws a test pattern over the dimmed frame, with a watchdog that gives the game back after 2 s without an answer;
  the preflight (P9, P11, P8, their reserves and tiers); HOME and a suspend close the overlay first; `boot.txt` gets
  `ok` at the first close or the exit (the firmware's reboot phase) and a second line with the session mark
  (`open=0/1`) and a note; a power-off after the hooks went in, with the overlay closed, costs one safe start but
  counts no failure. The normal zip has the overlay; the `-debug` zip stays the memory probe build (docs/display.md).
  Not run on a PSP yet.
- Dictionary lookups and sentence readings, for the overlay (`ui/dict.c`, `ui/readings.c`): Rubi for Vita's lookup and
  readings code, unchanged, on Rubi's `.vjdict` files in the data directory's `dict/` (`plaintext.vjdict` and
  `vndb-names.vjdict` by default, with `names_first`), read with the PSP's kernel file calls; Rubi's popup entry
  (headword, reading, rank, conjugation line, definitions, kanji lines, the other dictionaries' entries); readings
  over the page's kanji computed sentence by sentence, the current range stopped by a cursor move and computed again.
  In PPSSPP (an emulator) a lookup made a median of 10 file reads and a page of readings about 250 (docs/dictionary.md).
  The overlay that shows them comes with the overlay and display parts. Not run on a PSP yet.
- The memory probe build: the `-debug` zip's `rubi.prx` (`RUBI_DEBUG=1`, `plugin/debug/dprobe.c`) logs every existing
  partition at start and every 10 s, loads a 320 KiB test module (`rubi_probe.prx`) and a thread with a 32 KiB stack
  into P9, P11 and P8, logs P1's free size around each, times the dictionary's reads, samples the nub at rest, and
  shows a test picture from VRAM and then from P9 at game start. It writes to the Memory Stick during play (the
  release build never does), and skips a step that did not finish in an earlier run (`probe.txt`). The owner's steps:
  `docs/test-requests/release-probe.md`. Not run on a PSP yet.
- Packaging: `tools/package.py` builds `Rubi-PSP-<version>.zip` and `-debug.zip` (the pinned model and dictionaries,
  the licences, `INSTALL.md`, `MANIFEST.json`, `SHA256SUMS`), reproducibly; `tools/e2e_package.py` checks a zip file
  by file against the checkout and the gate's builds; the gate's `package` lane runs both with stand-ins and boots each
  zip in PPSSPP. `INSTALL.md` (also `docs/install.md`): ARK-4, PRO-C, ME/LME and PPSSPP, uninstall, troubleshooting,
  recovery.
- PPSSPP: RubiMain no longer spins under PPSSPPHeadless (its `sceKernelSleepThread` is missing there), and the PSP
  code no longer trusts the kernel `memset`'s return value (PPSSPP's returns 0).
- The overlay's libraries for `rubi_ui.prx` (docs/overlay.md): the renderer (the display's four pixel formats, any
  stride, restoring from the frame backup, redrawing only what changed), the bitmap fonts and `tools/make_font.py`
  (16 px Japanese by default with every character Rubi for Vita's CP932 decoder produces, 14 and 12 px as options, a
  12 px English set and 8 px readings, from pinned public-domain and freely licensed pixel fonts: docs/fonts.md), the
  built-in 6 × 8 font for messages without the font files, the layout (the text with readings over its words, Rubi's
  dictionary entry, the status line, the footer), navigation (Rubi's cursor model, the d-pad and nub rules, L / R
  scroll, the close chord, △ and □ on release or held, the box drawer without touch) and every message of design §12,
  with the message-only band. Host-tested; not run on a PSP yet.
- The resident module's skeleton: the boot guard (Rubi for Vita's decision, `boot.txt` as a fixed 160 B record
  overwritten in place), the log (renamed to `log.old.txt` past 64 KiB), the memory probe's lines (each existing
  partition's free and largest block at start; never a free-size call for a missing partition), the platform
  (PPSSPP or a PSP), inert starts (no disc ID, L held), the memory ledger and its gate, `fakevn` and the
  PPSSPP-headless tests. Not run on a PSP yet.
