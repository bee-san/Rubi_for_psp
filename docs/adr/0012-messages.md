# 0012: Every message is the UI module's; the resident module draws nothing

**Context.** Several failures happen before or without the overlay: too little extra memory, a game that does not
reach a frame, a watchdog release, a safe start, a missing font. A banner drawn by the resident module would put a
renderer and a font in it (AGENTS.md rule 2) and would vanish at the game's next frame or stay on a VN screen that is
not redrawn.

**Decision.**
- `rubi.prx` never draws; it logs.
- `rubi_ui.prx` draws every message, with the font files or, when they are missing, its built-in 6 × 8 ASCII font.
- When the full and no-OCR tiers do not fit, a **message-only** open (the UI module, its stacks and a 32 KiB band
  buffer, 397,312 B) draws one opaque line over the frozen frame for 2 s, with the band's rows saved and restored.
- A failure that leaves nothing to draw with is noted in `boot.txt` and said once at the next open that works.
- Config problems, memory figures and missing files are shown in the status line, as Rubi for Vita shows them (the
  full list is in design §12).

**Consequences.** The user always learns why the overlay did not open, at the latest at the next open. The resident
module stays small.

**Alternatives.** A tiny font in the resident module (under 1 KiB, but a renderer for four pixel formats and a backup
of the banner's rows too). Log only (the user would never know).
