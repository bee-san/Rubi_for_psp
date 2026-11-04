# 0003: Hooks first (static buffers, then code hooks), OCR second

**Context.** Hook text is exact and costs almost nothing during play; OCR costs about 1-3 s a box on a PSP
[estimate] and up to 1.1 MB. Four titles have stable text buffers with sites and signatures from the PPSSPP hook farm
(a fifth, Hayarigami, has a buffer but no signature yet); Luna's PSP table has 415 code-hook entries found in PPSSPP
and unverified on hardware.

**Decision.**
- A catalogue (`hooks.bin`, generated from `hooks/profiles.json` and Luna's table) gives each title its profile.
- **Static-buffer profiles** (read the title's buffer after checking its signature, relocated where the executable is
  relocatable; no patch, no memory) are what the first build relies on.
- **Code hooks** (two-word MIPS patch, trampolines and mailbox in one 4 KiB page of P2) for Luna's tiers A1 and A2 are
  built and host-tested in phase 1, and off by default (`code_hooks = off`) until a hardware run confirms the patch
  path.
- OCR of the dialogue region for every other game and on request. A trusted stream's newest line is shown at every
  open without OCR, as in Rubi for Vita; OCR reuses each line whose pixels are unchanged since the last open. An
  unverified hook is checked against OCR once per session; on disagreement OCR's text is shown and the hook's stays one
  △ press away.

**Consequences.** The first build reads four titles exactly without touching game code. Code hooks, when turned on,
patch game code and take one page of the game's memory, with the MIPS checks and the boot guard as safety.

**Alternatives.** OCR only (slow, 1.1 MB, less accurate). Scanning RAM for the OCR text (design c of
reports/hooks-psp.md; a diagnostic later). Hooking `sceFont` (per character; later, for titles that draw that way).
