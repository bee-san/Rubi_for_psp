# 0002: Stop the game at its next display call; draw on the shown buffer through the uncached mirror

**Context.** The overlay must not race the game: the game must not draw over it, advance its text or read the buttons
meant for it, and the game's state must be intact when it resumes. Suspending game threads
(`sceKernelSuspendThread`) can stop one inside a kernel call or a Memory Stick read while it holds a lock, and stops
the audio thread too.

**Decision.**
- After the UI module is loaded (ADR-0001), the next `sceDisplaySetFrameBuf`, `sceDisplayWaitVblank(Start)(CB)` or
  `…Multi(CB)` call from a game thread in thread context (never from an interrupt handler) runs the original and then
  waits on the overlay's event flag, with a non-CB wait. From then on every display call from a game thread blocks
  before it calls the original, and one from an interrupt handler returns 0 without calling it.
- The UI waits one vblank (a buffer set with NEXTFRAME is then the shown one), then polls the GE with
  `sceGeDrawSync(1)` for up to 100 ms; a busy GE aborts the open. No display call within 500 ms cancels it.
- The UI module validates the shown buffer, copies it to a backup and draws on it with the CPU through the uncached
  mirror (`(address & 0x1FFFFFFF) | 0x40000000`), and copies the backup back at close.
- A watchdog in RubiMain, raised above the UI thread (0x2F against 0x30) from the arm to the release, releases the
  game when the UI thread stops or misses its heartbeat (2 s, or longer for a step it announced), first dropping the UI
  thread to 0x77 so a looping UI cannot starve the game; after a release the UI never touches the frame again.

**Consequences.** The game stops between frames, outside its own I/O and GE lists; its other threads keep running. The
backup costs 522,240 B. HOME and suspend must close the overlay first, because the frozen thread's callbacks do not run
during the wait (design §6.6).

**Alternatives.** Thread suspension (above). Our own framebuffer in the `extra` pool shown with the kernel's
`sceDisplaySetFrameBuf` (same memory, never writes game memory, one pixel format): kept as a later option once a
hardware run shows the display can scan out of P9 (design §17 item 9). GE drawing (contends with the game's lists).
