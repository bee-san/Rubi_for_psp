# 0008: L + R with Rubi's 300 ms chord window; the game's input hidden by the driver's intercept

**Context.** Rubi for Vita opens with L + R, hiding a lone trigger for 300 ms and replaying a short tap
(`kernel/triggers.c`, platform-free and host-tested). On a PSP the system buttons (HOME, NOTE, SCREEN, volume) already
do things, VNs use L or R alone (backlog, skip), and the controller driver can hide buttons from user mode
(`sceCtrlSetButtonIntercept`).

**Decision.**
- L + R by default (`toggle_button`), with Rubi's `kernel/triggers.c` compiled from the submodule, unchanged, in the
  game (300 ms window, replay, the chord in any order); not while START or SELECT is held (ARK-4's exit chords). In the
  open overlay, L + R closes only when both are pressed from released within 300 ms, so a held trigger scrolls.
- From the chord to the close, and after the close until every button is released, `sceCtrlSetButtonIntercept(…,
  IGNORE)` hides the game's buttons (0xFFFF), each bit's previous mode restored after; the overlay reads the kernel
  buffer. PPSSPP lacks the intercept, so its path masks in the stub hooks.
- The controller hooks exist only for the chord window, over all ten user read functions (Negative variants report a
  hidden press as a set bit).
- HOME closes the overlay first. Holding L at game start skips Rubi; holding L + R resets the boot record (START and
  SELECT are ARK-4's at boot).

**Consequences.** Parity with Rubi for Vita. A lone L or R reaches the game up to 300 ms late, replayed for at least
34 ms; a held R starts skipping up to 300 ms late.

**Alternatives.** A 50 ms window (leaks the first trigger to the game when the second comes later; review-rubi-psp-ux
§4). NOTE or SCREEN (the system also acts on them). SELECT + R (a VN may use SELECT). A long press (slower to open).
