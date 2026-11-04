# Installing Rubi for PSP

Rubi for PSP is a plugin for custom firmware (CFW). It loads with each game and, from a later build on, opens a
reading overlay over the game with L + R.

**This build is a test build.** It has no overlay yet, so L + R does nothing. Its `-debug` zip measures how much
memory a PSP has free during a game, for the design of the overlay (`docs/test-requests/release-probe.md` in the
source repository).

## What you need

- A PSP-2000, PSP-3000 or PSP Go. The PSP-1000 is not supported.
- Custom firmware that loads plugins: ARK-4, PRO-C, or ME/LME.
- About 169 MB free on the Memory Stick (or on a PSP Go's internal storage), plus about 30 KB for each Anki card you
  save later [computed: the zip's files are 168.6 MB (`MANIFEST.json`); a card's estimate is design §15's].

## Which zip

- `Rubi-PSP-<version>.zip`: the normal build.
- `Rubi-PSP-<version>-debug.zip`: the same files, plus a memory probe and its test module (`rubi_probe.prx`). It
  writes to the Memory Stick while you play (its `log.txt` every 30 s), which the normal build never does. Use it when
  you are asked for a test run.

Install one of them, not both: they use the same folder.

## ARK-4

1. Copy the zip's `SEPLUGINS` folder to the root of the Memory Stick. On a PSP Go, copy it to the root of the storage
   you start games from (the internal storage or the Memory Stick Micro). If a `SEPLUGINS` folder is already there,
   merge the two and keep your `PLUGINS.TXT`.
2. Open `SEPLUGINS/PLUGINS.TXT` in a text editor (create it if it is missing) and add this line:

   ```
   game, rubi/rubi.prx, on
   ```

   ARK-4 reads a path without a device name as a path inside the `SEPLUGINS` folder that holds this `PLUGINS.TXT`, so
   the same line works on a Memory Stick and on a PSP Go's internal storage.
3. To load Rubi in one game only, write the game's ID instead of `game`, for example
   `ULJM05467, rubi/rubi.prx, on`. `game` also matches homebrew; Rubi stays off there by itself.
4. To turn Rubi off, change `on` to `off`.

## PRO-C, ME or LME

1. Copy the zip's `SEPLUGINS` folder to the root of the Memory Stick, as for ARK-4.
2. Add this line to `SEPLUGINS/game.txt` (create it if it is missing):

   ```
   ms0:/SEPLUGINS/rubi/rubi.prx 1
   ```

   On a PSP Go that starts games from its internal storage, use `ef0:/SEPLUGINS/game.txt` and this line instead:

   ```
   ef0:/SEPLUGINS/rubi/rubi.prx 1
   ```

   These CFWs need the whole path, with its device name: unlike ARK-4, they do not read a path as relative to the
   `SEPLUGINS` folder.
3. To turn Rubi off, change the `1` at the end of the line to `0`.

## PPSSPP

1. Extract the whole zip into PPSSPP's memory stick folder: the folder that holds PPSSPP's `PSP` folder. You get
   `SEPLUGINS/rubi/` and `PSP/PLUGINS/rubi/plugin.ini` there.
2. PPSSPP reads `PSP/PLUGINS/rubi/plugin.ini`, which loads `SEPLUGINS/rubi/rubi.prx`, so Rubi uses the same files as
   on a PSP. PPSSPP loads plugins by default (its "Enable plugins" setting).
3. Do not add a `memory =` line to `plugin.ini`: it would change the game's own memory.

PPSSPP is a test bench: the memory figures in its `log.txt` are the emulator's, not a PSP's.

## Where Rubi keeps its files

Everything is in `SEPLUGINS/rubi/` (on a PSP Go, on the storage where you copied it):

| File | What it is |
|---|---|
| `log.txt` | What Rubi did at each game start (the `-debug` build also logs every 10 s). Past 64 KB it becomes `log.old.txt` at the next start. |
| `boot.txt` | Rubi's start record: one line. |
| `probe.txt` | The `-debug` build's record of its measurements. |
| `config.ini` | The settings. |
| `dict/`, `models/` | The dictionaries and the OCR model, with their licences. |
| `licences/` | The licences and sources of the programs and the data (`licences/README.md`). |

## Uninstall

1. Delete the line with `rubi/rubi.prx` from `SEPLUGINS/PLUGINS.TXT` (ARK-4) or `SEPLUGINS/game.txt` (PRO-C, ME,
   LME).
2. Delete the `SEPLUGINS/rubi` folder. Later builds keep your Anki cards in `SEPLUGINS/rubi/anki_queue/`: copy that
   folder first if you want to keep them.
3. In PPSSPP, also delete `PSP/PLUGINS/rubi`.

## Troubleshooting

**L + R does nothing.** Hold L + R while the game starts, from the moment you start it until its first screen: this
resets Rubi's start record. Then look at `log.txt` and `boot.txt`. (In this test build L + R does nothing at all:
there is no overlay yet.)

**A game crashes or freezes with Rubi.**

- Hold L while the game starts: Rubi stays off for that game session.
- On ARK-4, hold START while the game starts: ARK-4 then loads no plugin at all.
- Turn the line off in `PLUGINS.TXT` or `game.txt` (see above).

Rubi also protects itself. After a start that did not finish, the next start is a safe one, without Rubi. After two
such starts in a row, Rubi stays off until you reset its record: hold L + R while a game starts, or delete
`SEPLUGINS/rubi/boot.txt`.

**Quit games from the HOME menu.** If you turn the PSP off during a game, Rubi cannot tell that from a crash, and the
next game starts once without Rubi.

**The `-debug` build.** If the PSP crashes or freezes during one of its measurements, that measurement is skipped from
then on (`probe.txt` records it). Delete `probe.txt` to run every measurement again.

## Sending `log.txt` and `boot.txt`

1. Connect the PSP to a computer (Settings → USB Connection), or put its Memory Stick in a card reader.
2. Copy `SEPLUGINS/rubi/log.txt` and `SEPLUGINS/rubi/boot.txt`, and `SEPLUGINS/rubi/probe.txt` from the `-debug`
   build.
3. Attach them to your report, with your PSP's model, the CFW and its version, the game and its ID, whether it was a
   UMD, an ISO or a PSN game, and whether other plugins were on.

## Where these steps come from

- ARK-4 (7c03c37): relative paths in `PLUGINS.TXT` (`core/systemctrl/src/plugin.c:355-366`), its `game` runlevel also
  matching homebrew (`plugin.c:179-221`), `SEPLUGINS` read on `ms0:` and `ef0:` (`plugin.c:559-584`,
  `common/include/ark.h:89-94`), START held at boot (`core/systemctrl/src/exitgame.c:283-293`).
- PRO-C (procfw ebc1108): `ms0:/seplugins/game.txt`, or `ef0:` on a PSP Go started from its internal storage; each line
  `path 1`, the path passed to the module loader as it is (`SystemControl/plugins.c`). ME/LME are closed source: the
  same full-path form is the one their guides give.
- PPSSPP (1.20.4): `plugin.ini`'s `filename` is read inside `PSP/PLUGINS/<folder>/` (`Core/HLE/Plugins.cpp:60`), plugins
  are on by default (`Core/Config.cpp:249`, `EnablePlugins`); the zip extracted this way boots a game with Rubi
  [measured: `tests/ppsspp/run.py --zip`].
- Rubi's start record, safe starts and the L + R reset: `docs/design.md` §12, ADR-0011.
