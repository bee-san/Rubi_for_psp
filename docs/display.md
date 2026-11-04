# The display part: hooks, the freeze, input and the UI module

This part is the machinery every overlay feature runs on (design §3.1-3.4, §4, §6, §7, §12, §14; ADR-0001, 0002, 0008,
0011, 0012). Until the overlay part lands, the UI module draws a test pattern. Nothing here has run on a PSP yet; every
PPSSPP figure below is an emulator figure.

## What runs where

| Code | Module | Thread | Does |
|---|---|---|---|
| `plugin/hooks.c` | `rubi.prx` (P1) | the game's threads | the display and controller hooks: bounded work, no allocation, no file I/O |
| `plugin/overlay.c` | `rubi.prx` | RubiMain | the preflight, the UI module's load, the arm, the watchdog, the unload, the leak check; the `RubiHost` callbacks |
| `plugin/sysevent.c` | `rubi.prx` | the power service | closes the overlay before a suspend |
| `plugin/main.c` | `rubi.prx` | module_start, RubiMain, LoadExec's reboot thread | the start, RubiMain's loop, `module_reboot_phase` |
| `core/freeze.c`, `core/input.c`, `core/preflight.c`, `core/session.c`, `core/selftest.c`, `core/frame.c` | both | any | the platform-neutral decisions, host-tested |
| `ui/main.c` | `rubi_ui.prx` (extra partition) | RubiUi | the freeze handshake, the frame checks, the backup, drawing, the close rule |
| `ui/mem.c` | `rubi_ui.prx` | RubiUi | the `extra` pool's ledger: one item per budget row, the tier's bytes as the pool's limit |

## The hooks

- **On a CFW** `sctrlHENFindFunction` finds each user export of `sceDisplay_Service` and `sceController_Service`, and
  `sctrlHENPatchSyscall` points its syscall-table entries at the hook [cited: ARK-4 `common/include/systemctrl.h:400`,
  `:499`; `core/systemctrl/src/sctrl_hen.c:113-134`]. Every user-mode call of the game comes through; kernel callers
  (RubiUi, the firmware) go straight to the driver. The hook calls the original with the game's `$k1`, so the driver
  checks the game's pointers as before, and sets `$k1 = 0` only around its own kernel calls on its own stack. The
  firmware fills a library's syscall entries when the library registers, at boot, as "not linked" user-form
  addresses, and turns an entry into its kernel form only when a module imports it and only if it is not already a
  kernel address [cited: uOFW `src/kd/loadcore/loadcore.c:1583-1642`, `:2105-2107`]. Our hook's kernel address
  therefore stays in place whether the game linked before or after `module_start` patched the entry.
- **Under PPSSPP** (no SystemControl) the game module's import stubs are rewritten to `j hook`, and the stub's two
  words become the trampoline that calls the original. This jumps from user code into kernel memory, which only
  PPSSPP allows, so it runs only when the start detected PPSSPP (`core/probe.c`). It patches the game's main module only.
- **Hooked:** `sceDisplaySetFrameBuf`, `sceDisplayWaitVblankStart(CB)`, `sceDisplayWaitVblank(CB)`,
  `sceDisplayWaitVblankStartMulti(CB)`; the ten controller reads (`Peek/ReadBufferPositive/Negative`, their `…2`
  variants, `Peek/ReadLatch`); under PPSSPP also `sceKernelExitGame` and `sceKernelExitGameWithStatus`, which write
  `ok` there (PPSSPP runs no reboot phase).
- **What took.** On a CFW the log says `hooks: N in the syscall table` (17 when all took) and, for an entry the
  query did not find, `hook … : no syscall entry`: no game module imports that function, or another plugin owns the
  entry. Calls through such an entry bypass the hook: no freeze there, and the buttons are not hidden there. The
  overlay stays on as long as one display and one controller function took, or the CFW cannot say.
- **Frames.** `tools/check_psp.py --hooks` holds every `hook_*` function and everything it calls to 256 B frames; the
  largest is `ctrl_filter`'s 72 B and the deepest hook chain 136 B [measured: the gate's psp lane]. The PPSSPP exit
  hooks are not `hook_*`: they write `boot.txt` as the game ends, the one write a game thread makes (AGENTS.md rule 6).

## An open, step by step

1. **The chord** (a controller hook on a game thread): Rubi for Vita's `kernel/triggers.c` fires; the pad goes to
   *pending* and hides every game button from the game; `RubiFreeze` goes `IDLE → LOADING`; RubiMain is woken.
2. **The preflight** (RubiMain, game running): the candidates and their free sizes are logged; the best tier wins.
3. **The load**: `sceKernelLoadModule("rubi_ui.prx")` with `mpidtext = mpiddata =` the partition and `position =
   PSP_SMEM_Low`, then `sceKernelStartModule` with `argp` = a pointer to the `RubiHost`. The UI module's start thread is
   declared at 0x77 with a 4 KiB stack; it checks the API version and starts RubiUi at 0x30 with a 32 KiB stack in the
   same partition (`stackMpid`). RubiUi takes its base buffers (the frame backup, 522,240 B [computed: budget
   header]) and says it is ready. A missing `rubi_ui.prx` turns the overlay off for the session (`note=ui`); any other
   load error fails this open only (`note=mem`).
4. **The arm**: once 300 ms have passed since the chord (Rubi's chord window, so that ARK-4's exit chords can still
   cancel the open), RubiMain rises to 0x2F (above RubiUi) and arms. From here to the release it runs the watchdog
   every 100 ms and makes no file call: a write there could wait behind RubiUi's own Memory Stick call, and the
   watchdog is what releases the game.
5. **The freeze**: the next display call from a game thread in thread context (`sceKernelIsIntrContext() == 0`; PPSSPP
   lacks the call and skips the test) runs the original, then waits (not CB) on the event flag in 100 ms slices. A
   refused wait passes the call through and re-arms. While frozen, a display call from a game thread waits before its
   original; one from an interrupt handler returns 0. The freezing call also applies the driver's intercept (below).
6. **The frame**: RubiUi waits one vblank (a buffer set with `PSP_DISPLAY_SETBUF_NEXTFRAME` is then the shown one), polls
   `sceGeDrawSync(1)` for up to 100 ms, reads the shown buffer, checks it (`core/frame.c`), writes its cached range back
   once, copies it to the backup through the uncached mirror `(addr & 0x1FFFFFFF) | 0x40000000`, writes `open=1` and
   draws. Every framebuffer write checks the abort flag first.
7. **The close** (L + R pressed from released within 300 ms, HOME, a suspend): the frame is restored, `open=0` and the
   first time `ok` are written in one write while the game is still frozen (not for a suspend), the log is flushed, the
   event flag releases the game, the pad drains, RubiMain returns to 0x77.
8. **The unload** (RubiMain, after the release, once RubiUi has exited): `sceKernelStopModule` and
   `sceKernelUnloadModule`; the log line gives the `extra` pool's bytes and the partition's total free size before the
   load and after the unload. Blocks RubiUi left behind are freed then and logged as a leak. No module-manager call
   is made while a game thread is held.

If no display call comes within 500 ms of the arm, the open is cancelled (`note=busy`); a busy GE, a refused frame or
a refused buffer ends the open with the game released and the frame untouched.

## The watchdog

RubiUi ticks a heartbeat around its blocking calls and announces long steps (`RubiHost.busy`). When RubiUi's thread has
ended, or 2 s passed since the heartbeat and past the step it announced, RubiMain (at 0x2F):

1. drops RubiUi to 0x77 (`sceKernelChangeThreadPriority`), so a looping UI gets idle time only;
2. sets the abort flag and the event flag: the game resumes, and RubiUi never touches the frame again;
3. drains the pad (the hooks give the buttons back once all are released, on the game's threads);
4. goes to 0x76 for the rest of the session (design §6.1, review F25): one step above the dropped UI, below every game
   thread up to 0x75.

A RubiUi that ends before the freeze has the same effect. The overlay is then off for the session (L and R pass
straight through), and `note=wd` stays in RAM with the log line
until the exit's write: a write now could hang behind a UI stuck in a Memory Stick call. The module is unloaded only
after RubiUi exits. A suspend's gap is not counted (`rubi_fz_gap`).

## Input

`core/input.c` keeps the pad in one of five modes:

| Mode | When | The game sees |
|---|---|---|
| idle | the overlay is closed | Rubi's chord window (`trig_filter`): a lone L or R arrives up to 300 ms late, a short tap replayed for at least 34 ms; the chord never; off for the session: everything straight through |
| pending | from the chord to the freeze | no game button (hidden by the hooks); the driver's view is untouched |
| masked | frozen | no game button (the hooks, and on a CFW the driver's intercept) |
| drain | after the close | no game button until every one is released; then the intercept's modes are given back |
| pass | ARK-4's exit chord cancelled a pending open | everything, until L and R are released |

- **The chord** fires as Rubi's `trig_edge` decides (in any order, whenever it becomes complete), except while START or
  SELECT is held besides it (ARK-4's exit chords are L + R + START/SELECT + DOWN [cited: ARK-4
  `core/systemctrl/src/exitgame.c:31-32`]). The PSP's trigger table has no subtitle trigger.
- **ARK-4's exit chords with L + R pressed first** (review round 4, ux 35). ARK-4 hijacks the driver's
  `sceCtrlPeek/ReadBufferPositive/Negative` themselves and checks `pad_data[0].Buttons` after the original ran, on
  the data the game's call gets [cited: ARK-4 `exitgame.c:162-186`, `:297-310`]. Our syscall hook calls that hijacked
  function and filters its output afterwards, so ARK-4 sees what the driver gives user mode. The driver's intercept,
  which would hide the buttons there, is applied only at the freeze; while the open is pending the hooks hide the
  buttons from the game themselves, after ARK-4 has looked. So a player who holds L + R and then presses START + DOWN
  fires Rubi's chord, ARK-4's hook still sees L + R + START + DOWN and starts its exit, and the pad cancels the open
  (L, R and START or SELECT held while pending) and lets everything through. Host-tested in that order. The arm also
  waits until 300 ms have passed since the chord, so a START within the chord window always finds the open pending.
  ARK-4's hijack also runs on Rubi's own kernel-mode reads of the pad (the hooks' raw reads while an open is pending
  or the buttons drain, and RubiUi's input), which see every button, so its exit chords probably work while the
  overlay is open too [inference from ARK-4's code; the hardware test's step 5 checks the pending case].
- **The intercept** (CFW only; PPSSPP lacks it): `sceCtrlSetButtonIntercept(0xFFFF, IGNORE)` at the freeze, in the
  same critical section as the freeze decision (and given back in the drain's or the pass's), so no release can come
  between them; each of
  the 16 bits' previous mode saved with `sceCtrlGetButtonIntercept` and restored bit by bit after the drain, never a
  blanket NO_MASK [cited: uOFW `ctrl.c:1115-1160`]. RubiUi reads the kernel buffer, which the intercept does not touch.
- **The latch**: for the bits the pad changes, `sceCtrlPeek/ReadLatch` get a latch made from the game's view (make and
  break against the previous read); other bits pass unchanged. A replayed tap makes once and breaks once.
- **The nub** is centred while the buttons are hidden, as ARK-4's `noanalog` does.
- **In the open overlay** (`ui/chord.c`) L + R closes only when both are pressed from released within 300 ms; buttons
  held when the overlay opened count only after they are released. HOME closes at once (the kernel buffer's HOME bit),
  then the system's menu acts.

## The UI module and `RubiHost`

`include/rubi_api.h` is the whole interface. The resident module passes `&host` in `argp`; the UI module writes its own
`RUBI_API_VERSION` into `ui_api` first and refuses a host of another version or size, and RubiMain then logs
`Reinstall Rubi: rubi.prx and rubi_ui.prx are from different builds`. The table carries the data directory, the disc
ID, the platform, P2's range, the partition, tier, limit and free sizes, the note to say once, `alloc`/`free` (blocks
from the partition's low end), the frozen `RubiFb`, the text ring's read call (NULL until the hooks part), input, the
log, `io_begin`/`io_end` around file writes, and the freeze's calls (`state`, `ready`, `may_draw`, `heartbeat`, `busy`,
`opened`, `close_request`, `end`). `RubiUi` holds RubiUi's thread for the watchdog. The resident module never calls into
the UI module: a call into a module the watchdog gave up on, or that RubiMain is about to unload, is not safe, so
RubiUi polls `close_request`.

`ui/mem.c` has one ledger item per row of the `extra` pool (`RUBI_BUDGET_XB_*`, `_XO_*`, `_XR_*`), with the tier's bytes
as the pool's limit, so a take past the tier is refused and the caller degrades. The message-only tier's 32 KiB band
buffer is taken under the frame backup's row (`RUBI_CHECK_BAND_IN_BACKUP`).

The test pattern (`ui/testpat.c`, `ui/font8.c`): the frame dimmed (each channel halved, alpha kept, in all four
formats), a white box at (24, 64) of 432 × 144 with a 2 px border, the disc ID at twice the size, the partition and
tier, the largest free block, the clock line and the note, in an 8 × 8 font whose glyphs `tools/gen_font8.py` draws
(no outside font).

## The preflight

`core/preflight.c` (design §3.4): P9, P11, P8 on a PSP, each only if `sceKernelQueryMemoryPartitionInfo` returns 0 with a
size above 0, attribute 12 and a range outside P2 (physical addresses); free sizes are read only for a candidate that
passed, as signed values. PPSSPP: P1 only, without a query. Reserves: P9 1 MiB, P11 and P8 512 KiB, PPSSPP's P1 256 KiB
[estimates, budget header]. Tiers against the largest block minus the reserve: full (2,410,827 B), no OCR (1,771,520 B),
message only (397,312 B) [computed: budget header], else log only. The best tier wins, then the order. Host-tested: ARK-4 normal, with the ISO
cache, high memory with the ISO cache, a partition inside P2, a wrong attribute, the tier edges, an error code as a
free size, a PSP-1000 (no free-size call at all), PPSSPP.

## The CPU clock

At each open RubiUi asks for 333/166 MHz when the game runs slower (`ocr_clock = 333`, the default until the settings
part reads the key), reads it back, restores the game's clock at once and logs the three (`ui/clock.c`, host-tested).
OCR is not in this part; the OCR part keeps the raised clock for its job. ARK-4's clock settings make the change a no-op
[cited: ARK-4 `core/systemctrl/src/cpuclock.c:40-60`], which the line then shows.

## System events

- **HOME / PS** closes the overlay first (above).
- **Suspend**: the sysevent handler (suspend query, 0x100) asks RubiUi to close and waits up to 300 ms; that close
  writes nothing (the Memory Stick goes down with the suspend), so `open=0` goes with the next write (the next open or
  the exit). A resume (0x400000) tells RubiMain, whose next step shifts the watchdog's clocks by the gap.
- **ARK-4's exit chords** cancel a pending open (above); the exit itself ends in the reboot phase.

## `boot.txt`: stages and the session line

`boot.txt` is now 224 B, written in place, both lines in one write:

```
vjoboot1 seq=1 mode=0 stage=4 inert=0 fault=0 failures=0 api=1 prev=0/0/0/0      (160 B: spaces, then '\n')
rubisess1 open=0 note=-                                                          (64 B: spaces, then '\n')
```

- Stage 1 at the start (first in `module_start`, the skeleton's), **stage 2** once the display and controller hooks are
  in, **stage 4 (`ok`)** at the first close (while frozen) or at the exit: `module_reboot_phase` (exported) at phase 3 on
  a CFW, `sceKernelExitGame` under PPSSPP. At phase 3 no new file or module call is started by Rubi's threads, a write
  in flight may finish (at most 1 s), then `ok`, `open=0`, the note and the log ring are written. No module-manager call.
- **A power-off is not a crash** (design §12): after Rubi's decision, a previous normal start that reached stage 2
  with `open=0` and did not complete keeps its failure count (`core/bootrec.c`, host-tested: power-off then
  power-off is never sticky; power-off then a crash at start counts one failure). It still costs one safe start. The
  log says `boot.txt: hooks in, overlay closed, no exit (a power-off?): no failure counted`.
- **The session line** (`core/session.c`): `open=1` after the freeze and `open=0` before the release, both while frozen;
  a start that finds `open=1` keeps the overlay off for that session (L and R straight through) and leaves
  `note=open`. Notes: `wd` (the watchdog released the game), `busy` (no frame within 0.5 s), `mem` (not enough memory),
  `open`, `ui` (`rubi_ui.prx` missing or from another build). The next open that works says it once (`core/notes.c`
  has the wording) and clears it. Rubi for Vita's parser reads the first line only. The settings part owns the notes'
  wording and adds codes here.

## The self-test input

Self-test builds only (`RUBI_SELFTEST=1`, never released) read `selftest.ini`:

```ini
frame=300 buttons=L|R      ; from frame 300 on, the pad is L + R
frame=306 buttons=         ; released
hang_ui = block            ; RubiUi stops, for the watchdog tests: after the open (block: waits; loop: spins;
                           ; stuck: waits and never exits), inside the drawing (draw) or at the close (close)
```

A frame is a vblank since the resident module started (`sceDisplayGetVcount`). From the first step on, the script
stands in for the pad: the hooks give its buttons to the game while the overlay is closed, and `RubiHost.input` gives
them to the overlay. Button names: L, R, START, SELECT, UP, DOWN, LEFT, RIGHT, CROSS, CIRCLE, SQUARE, TRIANGLE, HOME,
NOTE, any case. The self-test UI module also writes `selftest_backup.raw`, `selftest_open.raw`,
`selftest_closed.raw` and, after a watchdog release, `selftest_after.raw` (the game's buffer then); a 16 B header,
then the pixels. The PPSSPP tests read them, and nothing made from them is committed. These writes, and the self-test
build's lines about thread priorities and the release, are self-test only (the build is never released).

## The debug build

The `-debug` zip's `rubi.prx` (`RUBI_DEBUG=1`) stays part 1's memory probe build: it has no overlay (no hooks, no
RubiUi), and its start writes `ok` at once, as before this part. The zip still carries `rubi_ui.prx`, which it does not
load. The reason is the module's row: the release build needs 45,568 B and the self-test build 49,152 B [measured:
check_ledger.py], and the debug build with the overlay needed about 61,184 B [measured], over every row the kernel
pool's 80 KiB limit allows (59.5 KiB at most). This part raises the row from 48 to 52 KiB: the PRX file sets the load
peak, and its relocations (9,488 B of the release build [measured: psp-readelf]) were not in the design's estimate.
The hooks part's 8 KiB ring and code will not fit in what is left (7,680 B under the pool's limit): the lead decides
the pool's limit, or a slimmer probe, before the debug build gets the overlay.

## What PPSSPP cannot show

PPSSPP 1.20.4 runs the PPSSPP paths only. These need the owner's PSP:

- the CFW hooks (`sctrlHENFindFunction`, `sctrlHENPatchSyscall`), ARK-4's controller hooks and exit chords, the
  driver's intercept and `sceKernelIsIntrContext` (PPSSPP lacks both [measured: review round 2, `ctxprobe`]);
- **the P9 path**: `sceKernelQueryMemoryPartitionInfo`, the preflight's choice of P9, P11 or P8, the module in P9
  through `mpidtext`/`mpiddata` and RubiUi's stack there through `stackMpid` (PPSSPP has no P9 and ignores both
  [measured: `ldprobe`]);
- thread priorities: PPSSPP's `ThreadManForKernel` lacks `sceKernelChangeThreadPriority` [cited: PPSSPP 1.20.4
  `Core/HLE/sceKernel.cpp:894-960`; measured: this part's log, 0x8002013A], so the looping-UI release is host-tested
  only; PPSSPP tests the blocked UI;
- `sceGe_driver`, `scePower_driver` and the sysevent library: PPSSPP registers none, so the GE poll, the clock and the
  suspend handler are skipped there and logged;
- caches (the write-back, the uncached mirror's effect), interrupt-context display calls, the reboot phase, HOME,
  suspend and resume, real timings.

## The hardware test (for the lead's test issue)

Install the normal zip (not `-debug`: it has no overlay), so `rubi.prx` and `rubi_ui.prx` are in `SEPLUGINS/rubi/`,
with `game, rubi/rubi.prx, on` in `SEPLUGINS/PLUGINS.TXT` (ARK-4). Delete an old `boot.txt` first.

0. Start a game, wait for a text screen, and quit from the HOME menu without pressing L + R. `boot.txt`'s first line
   must say `stage=4`: the firmware's reboot phase wrote it.

1. Start a game and wait for a text screen. Press **L + R**. You should see the game dimmed, with a white box that
   shows the game's ID, `Rubi for PSP test pattern`, the partition and tier, the free memory and a clock line. The
   game must stop moving. Tell us what its sound does (goes on, stops or repeats).
2. Press **L + R** again: the box goes away and the game goes on from where it was.
3. Press **L + R**, then **HOME**: the box closes first, then the HOME menu appears. Choose **Quit Game**.
4. Look at `SEPLUGINS/rubi/boot.txt`: the first line must say `stage=4`, the second `rubisess1 open=0`.
5. Start the game again, press **L + R**, and within about a third of a second **START**, then **DOWN**: ARK-4
   must exit to its launcher, and the box must not open. (Pressed more slowly, the box opens first; then tell us
   whether ARK-4 still exits.) Start the game again.
6. Tap **L** alone in the game (for example the backlog): it should still work, a little late.
7. With the box open, press **×** and **○** a few times, then close the box: the game must not have reacted to them.
   Open the box again, suspend the PSP (power switch down) and resume: the box must be gone and the game running.
8. Hold **L** while starting a game: Rubi stays off (`log.txt`: `L held at start`).

Send `log.txt` and `boot.txt`. `log.txt` must show: `hooks: 17 in the syscall table`; the `preflight p9/p11/p8` lines
(free sizes, reserve, tier); `rubi_ui.prx loaded into pN`; `armed … ms`, `frozen: in sceDisplay…`, `drawn … ms
after the freeze`; the clock line; `extra pool after the close: 0 B, 0 blocks; pN free X B before, X B after` (the
same X twice); after step 0 `exit: boot.txt ok, open=0, note=-; the overlay was closed`; after step 5
`last end: exit chord` or `the overlay was opening`; after step 7 `ui: closing for a suspend`.

## Where this part follows a different road than the design text

- **The driver's intercept starts at the freeze, not at the chord.** Until the freeze the hooks hide the buttons
  themselves, after ARK-4's hooks have looked, so ARK-4's exit chords work with L + R pressed first (review round 4,
  ux 35; the part's prompt allows it).
- **After a watchdog release RubiMain stays at 0x76**, as design §6.1 says after F25 (the part's prompt still says it
  returns to 0x77).
- **No `RubiUi` callbacks**: the resident module never calls into the UI module (see above); RubiUi polls
  `close_request`.
- **The UI module's `module_start` makes no host call**: it runs on a 4 KiB stack, and `check_psp.py` charges 2,048 B
  of frames plus the firmware allowance to every call into the host (`--host` checks the bound on `rubi.prx`).
- **The clock** is raised, read back and restored at each open, without OCR to run at it yet.
- **`boot.txt` is 224 B** with the session line (design §12's "second fixed-size line").
- **The exit also appends the log ring** (the watchdog's line among it), as design §6.1 keeps it "for the reboot
  phase's write".
- **The arm waits 300 ms after the chord**, so that ARK-4's exit chords cancel a pending open.
- **The debug build has no overlay**, and the module's row is 52 KiB (see "The debug build").
- **The power-off rule** of design §12 is here, not in the settings part: this part moves `ok` to the exit, which
  makes the rule necessary.
- **Later**: the clock is restored with the PLL set to the CPU clock (`scePowerSetClockFrequency(cpu, cpu, bus)`); a
  game that ran its CPU below its PLL gets its PLL changed. The OCR part, which keeps the clock up for its job,
  reads the PLL too (pspsdk's `scePower_driver` stubs lack the PLL query).
