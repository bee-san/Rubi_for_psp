# Building and testing

The merge gate is `bash tools/gate.sh` (AGENTS.md). Its lanes, and how to run each one alone:

| Lane | What | Alone |
|---|---|---|
| `submodules` | `third_party/*` checked out at their pinned commits and unmodified | `git submodule status` |
| `host` | `host/` and `tools/tests/` through ctest, with gcc and clang, ASan and UBSan | `cmake -S . -B build/host-gcc -G Ninja -DCMAKE_C_COMPILER=gcc && cmake --build build/host-gcc -j8 && ctest --test-dir build/host-gcc` |
| `psp` | `plugin/` (release and `RUBI_SELFTEST=1`) and `fakevn/` with pspdev; `tools/check_psp.py`: imports allowed per module, the stack chain from every thread entry the code declares (`module_start`, `module_stop`, each `rubi_thread_create` entry) within its stack, the syslib exports present (`module_start`, `module_stop`, `module_info`, `module_start_thread_parameter`; a `--gc-sections` link drops them), no newlib, no stack frame over its limit, no dynamic frame | `make -C plugin RUBI_SELFTEST=1 && make -C fakevn` |
| `ledger` | `tools/check_ledger.py`: each pool's worst case derived from the budget header's naming rule and within its limit, every `RUBI_CHECK_*` ≥ 0, the wrappers' item tables naming one budget row each, no allocation outside `plugin/mem.c`/`ui/mem.c` (in the sources, in every object of the module, and in every object and archive member the link map lists, checked right after each build), each built module's load peak (the larger of its PRX file and `_end`, rounded to 256 B) within its declared size | `python3 tools/check_ledger.py --module resident=plugin/rubi.elf --objects resident=plugin --map resident=plugin/rubi.map` |
| `ppsspp` | `tests/ppsspp/run.py`: PPSSPPHeadless boots `fakevn/disc` (a disc image as a folder, ID `FAKE00001`) with each build of the PRX in `PSP/PLUGINS/rubi/` (the self-test build runs every test, the release build those that need no self-test feature) and checks the files the plugin wrote and module_start's return code | `python3 tests/ppsspp/run.py --ppsspp $PPSSPP --prx plugin/rubi.prx --disc fakevn/disc --build selftest --keep /tmp/out` |

`tools/env.sh` finds the pinned pspdev and PPSSPPHeadless (or fetches and builds them into
`~/.cache/rubi-psp-tools` with vita-vn-ocr's scripts) and cmake.

## PPSSPP as a test bench

PPSSPPHeadless 1.20.4 loads the plugin from `ms0:/PSP/PLUGINS/rubi/plugin.ini` after the game's module is loaded
and before it runs, passes no path to `module_start`, and has no SystemControl. Its kernel partition (P1) is the
only kernel memory it models; P9 and P11 do not exist there. A test shows behaviour (what the plugin decides,
writes and draws), never a PSP's memory or timing: PPSSPP figures are emulator figures.

The self-test build (`RUBI_SELFTEST=1`) is never released. It logs more (the probe again after 10 s, RubiMain's free
stack) and reads `selftest.ini`: `start_buttons = l+r` (or `l`) stands in for the buttons held at start, so the tests
can reset `boot.txt` and skip Rubi; as the overlay arrives, a scripted button sequence (design §14).

## The memory probe

The memory probe (`core/probe.c`) reads a partition's free sizes only after `sceKernelQueryMemoryPartitionInfo` shows it
exists: on a PSP the free-size calls crash for a missing partition. PPSSPP has no such query, so there (detected as no
`argp` and the query failing for P1) the free-size calls are used directly; they return error codes there. Host tests
run both paths against a fake firmware with missing partitions.

## fakevn

`fakevn/` is a stand-in VN: it shows the pages of `fakevn/pages.txt` (CP932, as PSP VNs keep their text), keeps the
shown page in the static buffer `fakevn_shown` (after an 8-byte magic, `FAKEVN01`) and passes each page to
`show_page()` in `a0`, then exits. Its disc folder (`make -C fakevn` → `fakevn/disc/`) has `UMD_DATA.BIN` and
`PARAM.SFO` with the ID `FAKE00001`. The same program as a homebrew `EBOOT.PBP` (`fakevn/EBOOT.PBP`, booted from
`ms0:/PSP/GAME/FAKEVN/`) has no disc, and the plugin must stay inert there.
