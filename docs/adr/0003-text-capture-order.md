# 0003: Hook catalogue first (static buffers, then code hooks), OCR second

**Context.** Hook text is exact and costs almost nothing during play; OCR costs about 1-2 s a box on a PSP
[estimate] and up to 1.1 MiB. Five titles have stable text buffers found and checked in PPSSPP by the hook
farm; Luna's PSP table has 415 code-hook entries found in PPSSPP and unverified on hardware.

**Decision.** A catalogue file (`hooks.bin`, generated from `hooks/profiles.json` and Luna's table) gives
each title its profile. Static-buffer profiles (read the title's buffer, no patch, no memory) are used
first; code hooks (two-word MIPS patch, trampoline and mailbox in one 4 KiB P2 page) for Luna tiers A1 and
A2 next; OCR of the dialogue region for everything else and on request. Code-hook text is marked
"unverified" until a hardware test or an OCR comparison confirms it.

**Consequences.** The first build reads five titles exactly without touching game code. Code hooks patch
game code and take one page of the game's memory, so they come with the MIPS checks and the boot guard.

**Alternatives.** OCR only (slow, 1.1 MiB, less accurate). Scanning RAM for the OCR text (a search over up to
24 MiB per page, design c of reports/hooks-psp.md; useful later as a diagnostic). Hooking `sceFont` (per
character; later, for titles that draw that way).
