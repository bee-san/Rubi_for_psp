# 0001: Two modules: a small resident one in P1, the overlay in extra RAM only while open

**Context.** A PSP game, the CFW and our plugin share one CPU and one address space. The game's user
partition (P2, 24 MiB) is the game's; the kernel partition (P1) is shared with the firmware and every other
plugin, and its free size during a game is unmeasured. The 64 MB models have extra RAM partitions (P8-P11)
that kernel modules may be loaded into (uOFW `modulemgr.c`, attribute 12). The overlay needs about 2.6 MiB
at its worst (design §3.3).

**Decision.** `rubi.prx` stays resident in P1 with only what must run during play (identification, boot
guard, the text hook, display and controller hooks, the text ring, the hotkey): a 64 KiB pool limit.
`rubi_ui.prx` is loaded with `sceKernelLoadModule` (`mpidtext`/`mpiddata` = P9, else P8, else P11; P1 under
PPSSPP) when the overlay opens, takes all its buffers from the same partition, and is unloaded at close.
The modules share one function table (`include/rubi_api.h`), passed in `argp`.

**Consequences.** P1 holds about 40-60 KiB [estimate] instead of about 300 KiB. Each open loads the module
and its data from the Memory Stick (an estimated 0.2-0.6 s). Whether a kernel PRX loads into P9 is unmeasured
on hardware (design §17, item 2); if it does not, the UI module loads into P1 when §17 shows room there;
otherwise the overlay cannot open on that system, and text capture still works.

**Alternatives.** One module in P1 (simplest; about 300 KiB of P1 for the whole game). One module in P1 with
its data in extra RAM (the code still costs P1). A user-mode module (it would be loaded into the game's
partition).
