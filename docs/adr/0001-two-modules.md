# 0001: Two modules: a small resident one in P1, the overlay in extra RAM only while open

**Context.** A PSP game, the CFW and our plugin share one CPU and one address space. The game's user partition (P2,
24 MiB) is the game's. The kernel partition (P1, 3 MiB in game mode) is shared with the firmware and every other
plugin, and its free size during a game is unmeasured. The 64 MB models' extra partitions P8, P9 and P11 accept kernel
modules (attribute 12); P9 is 24 MiB, P11 4 MiB, and ARK-4 shrinks P8 to 1 MiB. The overlay needs at most 2,410,827 B
(design §3.3).

**Decision.**
- `rubi.prx` stays in P1 with only what must run during play (identification, boot guard, text capture, display and
  controller hooks, the ring, the hotkey), within an 80 KiB pool with its stacks. It draws nothing (ADR-0012).
- `rubi_ui.prx` is loaded with `sceKernelLoadModule` (`mpidtext`/`mpiddata`) into P9, else P11, else P8 (each only
  after `sceKernelQueryMemoryPartitionInfo` shows it exists, has attribute 12 and lies outside P2; under PPSSPP, P1),
  when the hotkey is pressed and **before** the game is frozen, takes all its buffers there from the low end, and is
  unloaded after the game resumes. No module-manager call is made while a game thread is held.
- The overlay's buffers are taken in phases: a base, then either an OCR job or the reading jobs (readings, a card,
  earlier lines), never both; the runtime ledger checks the pool's limit on every take.
- The modules share one table (`include/rubi_api.h`), passed in `argp`, with an API version.

**Consequences.** P1 holds at most 70 KiB [budget] instead of about 300 KiB. Each open loads the module and the fonts
while the game still runs (0.16-0.66 s [estimate]), then the model if OCR runs. Whether a kernel PRX loads into P9 is
unmeasured on hardware (design §17 item 2); if it does not, the UI module loads into P1 when §17 shows room there,
otherwise the overlay cannot open on that system and text capture still works.

**Alternatives.** One module in P1 (simplest; about 300 KiB of P1 for the whole game). One module in P1 with its data
in extra RAM (the code still costs P1). A user-mode module (it would be loaded into the game's partition).
