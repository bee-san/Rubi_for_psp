# Agent instructions

`bee-san/Rubi_for_psp` is bee-san's personal software: Rubi's reading overlay for PSP games under custom
firmware. It is private for now; the owner decides when it becomes public. The design is
[docs/design.md](docs/design.md); its decisions are [docs/adr/](docs/adr/). Read both before changing code.

## Working agreement (binding)

- **Pull requests from branches.** Never push to `main`, never force-push anyone else's branch, never use
  `--admin`. Force-push your own branch only with `--force-with-lease`. One coherent part per pull request.
  Always pass `-R bee-san/Rubi_for_psp` to `gh`.
- **README.** Never edit `README.md` (the repository root README) unless the owner explicitly asks for that
  change. Describe user-visible changes in `CHANGELOG.md`, release notes or `docs/` instead.
- **Submodules are read-only here.** `third_party/Rubi_for_vita` and `third_party/vita-vn-ocr` are never edited
  in this repository. A change they need is a pull request to that repository (under its own rules), then a
  submodule bump here.
- **No network code** in the plugin. No telemetry. Nothing private in the repository: no screenshots, game
  files, ISOs, dumps, fonts, models or dictionaries (they are release assets, fetched by pinned scripts with
  SHA-256 checks).
- **Cite or mark.** Every memory or time figure in docs and PR bodies is **[measured: where]**,
  **[cited: source]** or **[estimate]**. PPSSPP figures are emulator figures, never hardware figures. Never
  claim a hardware number nobody measured.
- **Hardware tests are the owner's.** Agents never ask the owner to run things except through the one test
  issue (below). A change that needs a console run says so in its PR and in that issue.

## Merge gate (binding)

The gate is one command in your clone, on the exact head you merge, rebased on `main`:

```sh
bash tools/gate.sh            # GATE: PASS or GATE: FAIL, one line per lane; logs in build/gate/
```

Lanes: `host` (ctest, gcc and clang, ASan/UBSan), `psp` (the release, self-test and debug PRX builds and the debug
build's test module, with the page, import and stack gates), `ledger` (`tools/check_ledger.py`), `ppsspp` (the
PPSSPP-headless tests against `fakevn`), `package` (both release zips with stand-in assets, `tools/e2e_package.py`,
each zip booted in PPSSPP; `--assets` packages the real ones). The first run fetches the pinned pspdev and builds PPSSPPHeadless (`tools/fetch_pspdev.sh`,
`tools/build_ppsspp.sh`; `RUBI_TOOLS` moves their cache, default `~/.cache/rubi-psp-tools`). On the fleet box
run it under a gate lock, at most 8 jobs: `flock /local/home/skerraut/herd-vita-ocr/locks/gate-N.lock bash tools/gate.sh`.

- **PASS:** paste the `GATE:` line and the lane lines into the PR body, then
  `gh pr merge -R bee-san/Rubi_for_psp --squash --delete-branch`.
- A pull request that changes only Markdown files needs no gate run (its reviewers' approval is the gate).
- **FAIL: never merge**, above all a failed PSP build or ledger. Fix it, or show with the log why the failure is
  not the change's, and rerun.
- GitHub Actions (`.github/workflows/ci.yml`) run the same lanes when Actions run; on this private repository
  they do not, which is expected and not a blocker.
- Every non-trivial code change gets an independent audit (an agent that did not write it). The PR merges on
  the auditor's `MERGE_OK` plus `GATE: PASS`; the auditor's other findings become follow-up PRs.

## Memory and threads (binding)

1. **The game's memory is the game's.** Never allocate from the user partition (P2) except the one `game`
   item (a code-hook title's trampolines and mailbox, one 4 KiB page). Never load a user-mode module.
2. **The resident module stays small.** `rubi.prx` lives in the kernel partition (P1) from game start to exit,
   shared with the firmware and every other plugin. Its pool limit is in the budget header; it may only
   shrink without a measured reason. It draws nothing (messages are the UI module's, ADR-0012): no renderer,
   dictionary, OCR, font or JPEG code in it.
3. **Heavy work only while the overlay is open**, in `rubi_ui.prx` and its `extra` pool (P9, P11, P8; P1
   under PPSSPP), all of it freed at close. The `extra` pool must read 0 after every close. The UI module is
   loaded before the game is frozen and unloaded after it resumes: no module-manager call while a game thread
   is held.
4. **Preflight, reserve, degrade.** Read a partition's free size only after
   `sceKernelQueryMemoryPartitionInfo` shows it exists (for a missing partition the firmware's free-size calls
   crash). Check the largest free block before allocating; keep the reserve; a failed allocation degrades (no
   OCR, a message only, or a log line), never crashes.
5. **Every allocation goes through the ledger.** Blocks, threads and module loads are made only through the
   wrappers (`plugin/mem.c`, `ui/mem.c`), with their worst case in `include/rubi_ledger_budget.h`;
   `tools/check_ledger.py` fails the gate otherwise, when a pool's worst case exceeds its limit, or when a
   built module needs more memory than its declared size. Raising a budget is a deliberate act the PR must
   justify.
6. **Never block or slow the game.** Code that runs on a game thread (display, controller and text hooks,
   trampolines) does bounded copies with address checks and nothing else: no allocation, no file I/O, no
   locks, no calls into the UI module. Only the display hook waits, only while the overlay is open, with the
   watchdog. No Memory Stick writes during play: only at start, while the game is frozen under the overlay,
   and the exit hook's one in-place write of `boot.txt` as the game ends (the debug build's probe writes are
   the one documented exception).
7. **Boot safety.** `boot_init` stays the first call in `module_start`; the safe path makes no allocation,
   no hook and no thread. A change to start-up or hooks keeps the host tests of the boot decision green.

## Hardware test requests

There is one test issue, "Test build: everything waiting for a hardware test", assigned to bee-san, with one
checklist section per change waiting for a PSP run: the build to install, exact steps, what to look at, and
which files to send (`log.txt`, `boot.txt`, `selftest.txt`). Agents add their section to that issue's body
and never open another test issue. Results are recorded in `docs/hardware-results.md` with the date, the
model, the CFW and the log.
