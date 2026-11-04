# 0011: Rubi's boot guard per game start, plus a session mark around each overlay open

**Context.** A PSP plugin is loaded again at every game start, and a plugin that crashes a game would crash it
every time. Rubi for Vita's boot guard turns the boot after an incomplete one into a safe boot
(`vjo_boot_decide`). On a PSP, exiting a game reboots the kernel, so `module_stop` cannot mark a clean end.

**Decision.** `boot.txt` keeps Rubi's record with PSP stages: 1 started (first thing in `module_start`), 2 hooks
installed, 3 `ok` after 600 frames or the first overlay close. Rubi's decision table chooses the next start
(safe after an incomplete one; safe until reset after two). A safe start installs nothing and unloads itself.
`open=1` before a freeze and `open=0` after the resume mark a session: an open left behind disables the
overlay (not text capture) at the next start. Hold L at start to skip Rubi; hold L + R + START to reset the
record.

**Consequences.** A crash in a game costs one safe start; a broken build costs at most two crashes. Quitting a
game in its first 10 s also counts as incomplete and gives one safe start (logged as such).

**Alternatives.** A per-title record (a broken build would then crash every title once). An exception handler
(complex on the PSP; later, debug only).
