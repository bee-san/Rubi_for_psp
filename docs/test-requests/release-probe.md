# Hardware test: the memory probe build (release part 1)

For the one test issue, "Test build: everything waiting for a hardware test". This build has no overlay: L + R does
nothing. It measures what the design needs before the overlay is built (design §17 items 1-3, 9 and 10): how much
memory each partition has free during real games, whether a kernel module and a thread stack load into the extra
memory (P9, P11, P8), how fast the Memory Stick reads the dictionary, whether the display can show a picture kept in
the extra memory, and where the analog nub rests.

## Install

1. Use `Rubi-PSP-0.0.1-debug.zip` (the `-debug` one).
2. Copy its `SEPLUGINS` folder to the root of the Memory Stick (merge it with yours; keep your `PLUGINS.TXT`).
3. ARK-4: add `game, rubi/rubi.prx, on` to `SEPLUGINS/PLUGINS.TXT`. PRO-C, ME or LME: add
   `ms0:/SEPLUGINS/rubi/rubi.prx 1` to `SEPLUGINS/game.txt` (`ef0:/...` on a PSP Go started from its internal storage).
   `INSTALL.md` in the zip has the details.

The debug build writes to the Memory Stick while a game runs (its `log.txt` every 30 s, `probe.txt` around each
measurement). An ISO game read from the same Memory Stick may stutter for a moment around 10 s after its start, when
most of the measurements run.

## Each run

1. Start the game from the XMB.
2. **Watch the screen while the game starts.** Before the game's first picture you should see colour bars standing
   side by side (white, yellow, cyan, green, magenta, red, blue, black) for about 1.5 s, then the same colours lying
   in stripes, one above the other, for about 1.5 s. Note which of the two you saw: both, only the first, or neither.
   The game starts a few seconds later than without Rubi: the probe runs before it (about 3 s of patterns and the
   dictionary's reads [estimate]).
3. **Do not touch the analog stick** from the moment you start the game until its first screen (Rubi samples where
   it rests).
4. Let the game run for at least 2 minutes: play, or leave it on its title screen.
5. Quit from the HOME menu (HOME, then Quit Game). Do not turn the PSP off in the game.
6. Copy `SEPLUGINS/rubi/log.txt`, `boot.txt` and `probe.txt` to the computer (rename them with the run's number, or
   copy them after every run), and note the run's details (below).

If a game crashes or freezes, turn the PSP off and on, then start the same game twice. The first start after a crash
is a safe one: Rubi installs nothing (`boot.txt`, design §12). The second runs the probe again and skips the
measurement that was running when it crashed (`probe.txt` records it). Copy the files before the safe start and after
the second one. After two crashes in a row Rubi stays off until its record is reset: hold L + R while a game starts.
To start a game without Rubi: hold L while it starts (ARK-4: hold START for no plugins at all).

## The runs

| Run | Game | CFW settings | Other plugins |
|---|---|---|---|
| 1 | an ISO or UMD game | ARK-4, as you use it | none: only Rubi's line on |
| 2 | the same ISO game | ARK-4's Inferno Cache on (or off, if run 1 had it on) | none |
| 3 | a PSN game | ARK-4, as you use it | none |
| 4 | the PSN game of run 3 | ARK-4, as you use it | your usual plugins on |
| 5 (if you can) | either game | PRO-C or ME/LME instead of ARK-4 | none |
| 6 (if you like) | the ISO game | ARK-4's "Use Extra Memory" set to Forced | none |

## What to send

For each run: `log.txt`, `boot.txt` and `probe.txt` (and `log.old.txt` if it appeared: `log.txt` is renamed past
64 KB), and one line:

- the PSP's model (PSP-2000, PSP-3000 or PSP Go), the CFW and its version;
- the game, its ID if you know it, and whether it was a UMD, an ISO or a PSN game;
- ARK-4's Inferno Cache, Memory Stick Speedup and Use Extra Memory settings;
- the other plugins that were on;
- what the screen showed at start: both colour patterns, only the first, or neither.

## What the log answers

The lines start with `memprobe` or `probe`:

- `memprobe start` and `memprobe 10s`, `20s`, ...: every partition's free and largest block at start and every 10 s
  (design §17 item 1).
- `probe frame`: whether the display accepted a picture in VRAM and then one in P9 (item 9). Your note on what you saw
  is the answer: the log shows only that the calls returned.
- `probe read`: the dictionary read at start: 1 MiB in 64 KiB reads, and 64 random 4 KiB reads (the speed of the
  overlay's loads and lookups).
- `probe nub at rest`: the analog nub's values at rest for 3 s (item 10: the dead zone).
- `probe load p9`, `p11`, `p8`: whether the test module (320 KiB, the overlay module's size) loads there with its own
  partition, where its code, data and threads' stacks landed, and P1's free size before, during and after (items 2
  and 3).
- `probe thread p9`, ...: whether a thread's 32 KiB stack goes there (item 2).
- `probe stack`: how much of each stack was left (item 3).

The results go into `docs/hardware-results.md` (date, model, CFW, log).
