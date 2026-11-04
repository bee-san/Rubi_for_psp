# 0011: Rubi's boot guard per game start, with `ok` at a clean exit or the first close, and a session mark

**Context.** A PSP plugin is loaded again at every game start, and a plugin that crashes a game would crash it every
time. Rubi for Vita's boot guard turns the boot after an incomplete one into a safe boot (`vjo_boot_decide`). On a PSP,
exiting a game reboots the kernel, so `module_stop` cannot mark a clean end, and writes during play can stall a game
that streams from the Memory Stick.

**Decision.**
- `boot.txt` keeps Rubi's `vjoboot1` record, padded to a fixed 160 B and overwritten in place.
- Stages, in Rubi's numbering: 1 started (first thing in `module_start`), 2 hooks installed (at start), 4 `ok` at a
  clean exit or at the first overlay close (while the game is frozen). The clean exit is marked from `rubi.prx`'s
  `module_reboot_phase` at phase 3, which every exit path reaches through LoadExec, on its 32 KiB reboot thread: one
  in-place write, no module-manager call. No timer write during play.
- A previous session that reached stage 2 with the overlay closed keeps `failures` unchanged before the decision, so
  power-offs and flat batteries cannot make safe mode sticky; only crashes before stage 2 or with the overlay open can.
- Rubi's decision table chooses the next start. A safe start installs nothing, writes itself complete (`inert = 1`)
  and unloads itself.
- `open=1` after the freeze and `open=0` before the release, both while frozen; an open left behind disables the
  overlay (not text capture) at the next start.
- Holding L + R at start resets the record; the next working open says why a start was safe (ADR-0012).

**Consequences.** A quit from the game, the HOME menu or a CFW exit chord is a clean start; a crash or a power cut
costs one safe start; a build that crashes at start costs at most two crashes. A hook bug that crashes during play
alternates normal and safe starts instead of sticking (the owner may prefer sticking: one line to change). In sticky
safe mode L + R does nothing, so `INSTALL.md` says how to reset.

**Alternatives.** `ok` after a timer (a write during play, and quits within the timer count as failures). A per-title
record (a broken build would crash every title once). An exception handler (complex on a PSP; later, debug only).
