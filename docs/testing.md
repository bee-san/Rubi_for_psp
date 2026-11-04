# Building and testing

The merge gate is `bash tools/gate.sh` (AGENTS.md); `bash tools/gate.sh --assets` packages the real pinned assets
in its package lane instead of small stand-ins. Its lanes, and how to run each one alone:

| Lane | What | Alone |
|---|---|---|
| `submodules` | `third_party/*` checked out at their pinned commits and unmodified | `git submodule status` |
| `host` | `host/` and `tools/tests/` through ctest, with gcc and clang, ASan and UBSan | `cmake -S . -B build/host-gcc -G Ninja -DCMAKE_C_COMPILER=gcc && cmake --build build/host-gcc -j8 && ctest --test-dir build/host-gcc` |
| `psp` | `plugin/` (release, `RUBI_SELFTEST=1` and `RUBI_DEBUG=1`), the debug build's test module `probe/` (`rubi_probe.prx`), the dictionary's self-test module `ui/dicttest/` (`rubi_dicttest.prx`, never released), the overlay's libraries alone `ui/libcheck/` (`rubi_ui_libs.prx`, as `rubi_ui.prx` links them; never installed: its chain from `module_start` within RubiUi's stack) and `fakevn/` with pspdev; `tools/check_psp.py`: imports allowed per module, the stack chain from every thread entry the code declares (`module_start`, `module_stop`, each `rubi_thread_create` entry) within its stack, the syslib exports present (`module_start`, `module_stop`, `module_info`, `module_start_thread_parameter`; a `--gc-sections` link drops them), no newlib, no stack frame over its limit, no dynamic frame | `make -C plugin RUBI_DEBUG=1 && make -C probe && make -C fakevn` |
| `ledger` | `tools/check_ledger.py`: each pool's worst case derived from the budget header's naming rule and within its limit, every `RUBI_CHECK_*` ≥ 0, the wrappers' item tables naming one budget row each, no allocation outside `plugin/mem.c`/`ui/mem.c` (in the sources, in every object of the module, and in every object and archive member the link map lists, checked right after each build), each built module's load peak (the larger of its PRX file and `_end`, rounded to 256 B) within its declared size (the resident module's three builds and the test module); the dictionary module's objects and link map are scanned for allocations too | `python3 tools/check_ledger.py --module resident=plugin/rubi.elf --objects resident=plugin --map resident=plugin/rubi.map` |
| `ppsspp` | `tests/ppsspp/run.py`: PPSSPPHeadless boots `fakevn/disc` (a disc image as a folder, ID `FAKE00001`) with each build of the PRX in `PSP/PLUGINS/rubi/` (the self-test build runs every test, the release build those that need no self-test feature, the debug build those and its probe's, with `rubi_probe.prx` beside it) and checks the files the plugin wrote and module_start's return code; `tests/ppsspp/dict.py`: the self-test build with `rubi_dicttest.prx` beside it, whose lookups and readings must equal the host's (docs/dictionary.md) | `python3 tests/ppsspp/run.py --ppsspp $PPSSPP --prx plugin/rubi.prx --disc fakevn/disc --build debug --probe-prx probe/rubi_probe.prx --keep /tmp/out` |
| `package` | `tools/package.py`: both release zips (design §15) from the gate's builds, with small stand-in assets (`--assets`: the pinned model and dictionaries); `tools/e2e_package.py` on each: every file, size and checksum against the zip's `MANIFEST.json` and `SHA256SUMS` and against the checkout (the PRX files the gate built, the assets' pins, the licences); then each zip extracted into a fresh PPSSPP memory stick, as a user installs it, boots fakevn (`run.py --zip`) | `python3 tools/package.py --standin && python3 tools/e2e_package.py build/package/Rubi-PSP-0.0.1-debug-standin.zip --allow-standin` |

`tools/env.sh` finds the pinned pspdev and PPSSPPHeadless (or fetches and builds them into
`~/.cache/rubi-psp-tools` with vita-vn-ocr's scripts) and cmake.

## PPSSPP as a test bench

PPSSPPHeadless 1.20.4 loads the plugin from `ms0:/PSP/PLUGINS/rubi/plugin.ini` after the game's module is loaded
and before it runs, passes no path to `module_start`, and has no SystemControl. Its kernel partition (P1) is the
only kernel memory it models; P9 and P11 do not exist there. A test shows behaviour (what the plugin decides,
writes and draws), never a PSP's memory or timing: PPSSPP figures are emulator figures.

Under PPSSPP 1.20.4, ThreadManForKernel's `sceKernelSleepThread` is missing and returns at once, so RubiMain waits
with `sceKernelDelayThread` there (it spun before: fakevn ran at a quarter of real time, 615 frames in 42 s, and
a 48 s run now takes 0.1 s [measured: PPSSPPHeadless, 2026-11-04]); and its kernel `memset`
returns 0, not its destination, so the PSP code is built with `-fno-builtin-memset` [measured: PPSSPPHeadless's log;
cited: PPSSPP v1.20.4 `Core/HLE/sceKernelInterrupt.cpp:893-899`].

The self-test build (`RUBI_SELFTEST=1`) is never released. It logs more (the probe again after 10 s, RubiMain's free
stack) and reads `selftest.ini`: `start_buttons = l+r` (or `l`) stands in for the buttons held at start, so the tests
can reset `boot.txt` and skip Rubi; as the overlay arrives, a scripted button sequence (design §14).

## The memory probe

The memory probe (`core/probe.c`) reads a partition's free sizes only after `sceKernelQueryMemoryPartitionInfo` shows it
exists: on a PSP the free-size calls crash for a missing partition. PPSSPP has no such query, so there (detected as no
`argp` and the query failing for P1) the free-size calls are used directly; they return error codes there. Host tests
run both paths against a fake firmware with missing partitions.

## The debug build and its probe

The debug build (`RUBI_DEBUG=1`, the `-debug` zip, `plugin/debug/dprobe.c`) is the release build plus the memory
probe the first hardware test runs (design §17 items 1-3, 9, 10; the owner's steps: `docs/test-requests/release-probe.md`).
At start, on a normal start only: its record (`probe.txt`), the frame test (VRAM, then a 565 framebuffer in the first
extra partition) and the dictionary read test. In RubiMain: the nub for 3 s, then a line with every partition every
10 s (written every 30 s), and at 10 s the test module `rubi_probe.prx` loaded into each extra partition with
`mpidtext`/`mpiddata`, started, stopped and unloaded, and a thread with a `stackMpid` there, with P1's free size around
each. Its blocks, threads and loads go through `plugin/mem.c`'s wrappers and the budget's `RUBI_BUDGET_XP_*` rows.
`probe.txt` records each step before it runs; a step left unfinished (a crash, a hang, a power-off) is skipped from the
next run on. Under PPSSPP P1 is the bench partition (it ignores `mpidtext` and `stackMpid`), so the tests check the
calls and the lines, not where things land on a PSP.

## The release zips

`tools/package.py` writes `Rubi-PSP-<version>.zip` and `Rubi-PSP-<version>-debug.zip` (`tools/release_layout.py` has
the layout: the zip is a memory stick's root, `SEPLUGINS/rubi/` the data directory, `PSP/PLUGINS/rubi/plugin.ini`
for PPSSPP) and `SHA256SUMS` beside them. The model and its attributions come from vita-vn-ocr's releases, the
dictionaries from Rubi for Vita's release zip (`tools/release_assets.json`), each checked against the submodule's pins
and cached in `RUBI_ASSETS` (default `~/.cache/rubi-psp-assets`), never in the repository. The same inputs give the
same zips byte for byte. A stand-in zip (the gate's) ends in `-standin`, and `tools/e2e_package.py` refuses it without
`--allow-standin`.

## fakevn

`fakevn/` is a stand-in VN: it shows the pages of `fakevn/pages.txt` (CP932, as PSP VNs keep their text), keeps the
shown page in the static buffer `fakevn_shown` (after an 8-byte magic, `FAKEVN01`) and passes each page to
`show_page()` in `a0`, then exits (about 16 s; with `ms0:/fakevn.ini` saying `seconds = N` it shows the pages again
until N seconds have passed, as the debug build's 10 s lines need). Its disc folder (`make -C fakevn` → `fakevn/disc/`) has `UMD_DATA.BIN` and
`PARAM.SFO` with the ID `FAKE00001`. The same program as a homebrew `EBOOT.PBP` (`fakevn/EBOOT.PBP`, booted from
`ms0:/PSP/GAME/FAKEVN/`) has no disc, and the plugin must stay inert there.

## The dictionary's tests

`host/tests/test_dict.c`, `test_readings.c` and `test_compat_libc.c` run the dictionary's code (Rubi for Vita's
`core/local_dict.c` and `core/sentence_reading.c` with `ui/dict.c`, `ui/dict_io.c` and `ui/readings.c`) over the
PSP's kernel file calls faked on POSIX files (`host/tests/fake_sceio.c`), on test dictionaries that
`tools/make_dict_fixture.py` builds at test time with Rubi's own converter. `tests/dict/cases.tsv` holds the cases and
their expected results, which the host test and the PPSSPP test both check. The measurements with the real
dictionaries are by hand (`host/dict_tool.c`, `tests/ppsspp/dict.py --dicts`): docs/dictionary.md.
