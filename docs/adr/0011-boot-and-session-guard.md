# 0011: Rubi's boot guard per game start, with `ok` at a clean exit or the first close, and a session mark

**Context.** A PSP plugin is loaded again at every game start, and a plugin that crashes a game would crash it every
time. Rubi for Vita's boot guard turns the boot after an incomplete one into a safe boot (`vjo_boot_decide`). On a PSP,
exiting a game reboots the kernel, so `module_stop` cannot mark a clean end, and writes during play can stall a game
that streams from the Memory Stick.

**Decision.**
- `boot.txt` keeps Rubi's `vjoboot1` record, padded to a fixed 160 B and overwritten in place.
- Stages, in Rubi's numbering: 1 started (first thing in `module_start`), 2 hooks installed (at start), 4 `ok` at a
  clean exit (the exit hooks: `sceKernelExitGame`, and SystemControl's `LoadExec`/`ExitVSH` paths on CFW: one in-place
  write while the game ends) or at the first overlay close (while the game is frozen). No timer write during play.
- Rubi's decision table chooses the next start. A safe start installs nothing, writes itself complete (`inert = 1`)
  and unloads itself.
- `open=1` after the freeze and `open=0` before the release, both while frozen; an open left behind disables the
  overlay (not text capture) at the next start.
- Holding L + R at start resets the record; the next working open says why a start was safe (ADR-0012).

**Consequences.** A quit from the game or the HOME menu is a clean start; a crash or a power cut costs one safe start;
a broken build costs at most two crashes. The exit hook's write is the one Memory Stick write on a game thread, and
it happens as the game ends.

**Alternatives.** `ok` after a timer (a write during play, and quits within the timer count as failures). A per-title
record (a broken build would crash every title once). An exception handler (complex on a PSP; later, debug only).
