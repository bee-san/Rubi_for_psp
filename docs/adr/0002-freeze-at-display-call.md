# 0002: Stop the game at its next display call; draw on the shown buffer

**Context.** The overlay must not race the game: the game must not draw over it, advance text or read the
buttons meant for it, and the game's state must be intact when it resumes. Suspending game threads
(`sceKernelSuspendThread`) can stop one inside a kernel call or a Memory Stick read while it holds a lock,
and stops the audio thread too.

**Decision.** When the hotkey is seen, the next game call to `sceDisplaySetFrameBuf`,
`sceDisplayWaitVblankStart(CB)` or `sceDisplayWaitVblank(CB)` runs the original and then waits on the
overlay's event flag until the overlay closes, in 100 ms slices that check the UI thread's heartbeat (2 s
without one releases the game). After one vblank and `sceGeDrawSync`, the UI module copies the shown
buffer to a backup, draws on the shown buffer with the CPU, and copies the backup back at close. If no game
thread reaches a display call within 500 ms, the overlay does not open.

**Consequences.** The game stops between frames, outside its own I/O and GE lists; audio threads keep
running. The backup costs up to 522,240 B of the `extra` pool. A game that draws its next frame from
another thread without a display call would draw over the overlay; none is known, and the 500 ms rule
covers games that never call these functions.

**Alternatives.** Thread suspension (above). Our own framebuffer in RAM via `sceDisplaySetFrameBuf` (whether
the PSP's display can scan out main RAM for every format is unverified). GE drawing (contends with the
game's display lists).
