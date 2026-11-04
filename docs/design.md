# Rubi for PSP: design

Status: proposed, revision 3 (2026-11-04), after two rounds of the memory/platform review
(`reports/review-rubi-psp-mem.md`) and the UX/parity review (`reports/review-rubi-psp-ux.md`). Owner's request
(2026-11-03): Rubi for the PSP, "assume the psp we use has 64mb of ram". The decision records are in
[docs/adr/](adr/). Every number below is marked **[measured: where]**, **[cited: source]** or **[estimate]**; a
**[target]** is a goal to measure against. PPSSPP figures are emulator figures, not hardware figures. Nothing
here has run on a PSP yet.

## In plain words

- **What it is.** A CFW plugin (`rubi.prx`) that reads a PSP game's Japanese text and shows Rubi's overlay on
  top of the game: the text with readings over its kanji, Rubi's dictionary popup for the word under the
  cursor, d-pad and analog navigation, and Enter to save an Anki card to the same offline queue Rubi for Vita
  uses.
- **Memory first.** The game keeps its 24 MiB: Rubi takes nothing from it, except one 4 KiB page for a game
  whose hook patches its code. The permanent part of Rubi is a small kernel module, at most 80 KiB of the kernel
  partition with its stacks [budget]. Everything heavy (the overlay's code, the fonts, the dictionary and OCR
  buffers) is a second module and its buffers, at most 2,410,827 B [budget, from measured and cited parts],
  taken from the 64 MB models' extra RAM only while the overlay is open, and given back when it closes.
- **Never slow the game.** While the overlay is closed, Rubi copies hooked text lines into a small ring and
  watches the buttons; nothing else. It writes to the Memory Stick only when the game starts, while the game is
  frozen under the overlay, and once when the game exits. Heavy work happens only while the game is frozen at a
  frame boundary; the one exception is loading the overlay's code (320 KiB) just before the freeze, which an ISO game
  streaming from the same Memory Stick may feel as a short hitch [estimate].
- **Text: hooks first, OCR second.** Text comes from the game's memory for the titles whose text buffers the
  PPSSPP hook farm found (Memories Off 6, Memories Off ~Sorekara~, CHAOS;HEAD NOAH and Sharin no Kuni; Hayarigami
  once it has a signature), later also from code hooks ported from LunaTranslator's PSP table (415 entries, 354
  title IDs [cited: reports/hooks-psp.md]). Any other game is read with OCR: vita-vn-ocr's VOCR6.2 Small model
  (819,792 B [measured: file]) on the frozen frame.
- **Same files as Rubi for Vita.** The dictionaries are Rubi's `.vjdict` files read straight from the Memory
  Stick through Rubi's own lookup code (an on-disk hash index; nothing loaded into RAM), with the VNDB names
  dictionary beside Bee's Ultimate Dictionary as in Rubi. Cards are Rubi's queue records (version 4), marked
  `"platform": "psp"`, which Rubi's exporter already accepts.
- **Testing.** Host tests, the PSP build with memory, import and stack gates, and PPSSPP-headless runs of the
  plugin against a small fake VN (`fakevn`) form the merge gate. Hardware numbers come only from test requests
  the owner runs; §17 lists what they must answer.

## 1. Goal, targets and non-goals

**Target.** PSP-2000, PSP-3000 and PSP Go (N1000): 64 MiB of RAM, Allegrex MIPS32 at up to 333 MHz with FPU and
VFPU [cited: vita-vn-ocr `psp/README.md`], 480 × 272 screen. Custom firmware with kernel plugin loading: ARK-4
first (`SEPLUGINS/PLUGINS.TXT`), then PRO-C and ME/LME (`seplugins/game.txt`; their memory layouts are
unverified).

**Parity with Rubi for Vita, where the hardware allows.**

| Rubi for Vita | Rubi for PSP v1 | Later / never |
|---|---|---|
| L + R opens and closes the overlay; 300 ms chord window with replay (`kernel/triggers.c`) | the same code | |
| text from hooks, else OCR of the dialogue region; a trusted hook's line without OCR | the same rules (§5.7); the hooks are the farm titles' static buffers (§5.3) | Luna's code hooks: built in phase 1, off by default until a hardware run (§5.4) |
| reads in the background ("Automatically") | reads at open only (Rubi's "Only when I press L + R"): nothing heavy runs while the game plays | never |
| the selected word's reading in the popup header | the same | |
| no readings over the text | **new on the PSP** (the owner's request): readings over the text's kanji with Rubi's `vjo_sentence_rubies`, unchanged, range by range (§8) | |
| Rubi's popup (`vjo_styled_entry`): headword, reading, rank, conjugation line, definition, kanji lines, the other dictionaries' entries | the same output, drawn by the PSP renderer (§6.4) | |
| Bee's Ultimate Dictionary + VNDB names, `names_first` | the same files and setting | |
| d-pad word/character navigation, Up/Down rows, left stick | the same rules; the analog nub follows Rubi's left-stick rules | |
| right stick scrolls a long definition | L or R pressed alone scrolls it (no right stick) | |
| Enter saves a card (queue record + JPEG) | the same record, checks and statuses (§9) | |
| □ draws the dialogue region, hold □ restores the full screen | the same, with the d-pad and the nub (§7) | Rubi's suggested box (`core/region_suggest.c`): later |
| Cancel, then draw: read a box once | the same (OCR) | |
| rear-touch double tap: read the whole screen once | hold △: the same function (no touch screen) | |
| △: the line's source, then reading statistics | the source, then cycling the hook streams and OCR (§5.7) | statistics from `history.csv`: later |
| Up past the top row: earlier lines from `history.csv` | the same file and reader (`core/history_lines.c`, §5.8) | |
| OCR: beam + LM decoding, text spotter, confidence cascade, model sizes | greedy decoding with VOCR6.2 Small | later, if memory and speed allow (§5.6) |
| config warnings in red in the overlay | the same | |
| the Rubi app (settings, install, Anki export, Look up page) | `config.ini`; export with the Rubi app on a Vita or `rubi_export` on a PC (§9) | an in-overlay settings page: later; Look up page: never (it needs a keyboard; the PSP's on-screen keyboard is a user-mode utility that takes game memory) |
| colour schemes, reading streak, vertical text | not in v1 | later |
| per-game ON/OFF | `games_off =` in `config.ini`, or the CFW's per-title line (§10, §15) | |
| app and plugins from one build | the two modules check each other's API version (§12) | |
| subtitle strip (Select + R) | not in v1: it would draw over a running game every frame | maybe |
| touch lookups | none (no touch screen) | never |

**Non-goals for v1.** The PSP-1000 (32 MiB, no extra RAM: Rubi stays inert and logs it); PSP games on a Vita
(Rubi for Vita covers them; Rubi for PSP stays inert where it detects a Vita, §12); homebrew (inert without a
disc ID); PS1 games; network of any kind.

## 2. Platform facts this design rests on

| Fact | Source |
|---|---|
| Partition IDs: 1 kernel, 2 user, 3 and 4 other kernel (3 aliases 1 in game mode), 5 VSH (volatile), 6 SC user (aliases 2), 7 ME user, 8 extScKernel, 9 extSc2Kernel, 10 extMeKernel, 11 extVshell, 12 ext kernel (aliases 8, or 1) | [cited: uOFW `src/kd/sysmem/partition.c:21-66`, `sysmem.c:216-320`] |
| On a 64 MB PSP, P7 and P10 have size 0 and do not exist; on a PSP-1000, P8, P9 and P11 do not exist either | [cited: uOFW `sysmem.c:663`, `:692`, `:672-697`] |
| `sceKernelPartitionMaxFreeMemSize` and `…TotalFreeMemSize` dereference the partition without a NULL check, with interrupts suspended: **for a missing partition they crash the firmware**. `sceKernelQueryMemoryPartitionInfo` and `sceKernelAllocPartitionMemory` check | [cited: uOFW `partition.c:250-254`, `:323-326`, `:186-190`, `:529-535`; review-rubi-psp-mem F1] |
| P8-P11 have attribute 12, the only one for which the module manager accepts a kernel module's `mpidtext`; text, data and bss all go into `mpidtext`'s partition | [cited: uOFW `sysmem.c:248-320`, `modulemgr/modulemgr.c:849-861`, `:1622-1640`] |
| P1 in game mode is 3 MiB on a 64 MB PSP | [cited: uOFW `sysmem.c:625`] |
| P9 is 24 MiB at 0x0A000000-0x0B800000. ARK-4 moves P8 to 1 MiB at 0x0BB00000 and P11 (4 MiB) to 0x0BC00000 at every game start; stock P8 is 4 MiB | [cited: uOFW `sysmem.c:672-676`; ARK-4 7c03c37 `core/compat/psp/high_mem.c:103-129`, `syspatch.c:246-247`] |
| ARK-4's high-memory mode grows P2 up to 51 MiB with P11 kept (55 MiB without it) and shrinks P9 to 0; never on a PSP-1000 nor for a physical UMD | [cited: ARK-4 `high_mem.c:131-174`, `:147-148`; `common/include/ark.h` `MAX_HIGH_MEMSIZE 55`; `core/systemctrl/src/plugin.c:461-464`] |
| ARK-4's ISO cache (Inferno) is opt-in (`infernocache`); when on, it takes 8 MiB (128 × 64 KiB) from the top of P9 after the plugins load, or from P2 when P2 is larger than 24 MiB | [cited: ARK-4 `core/systemctrl/src/sctrl_se.c:61`, `plugin.c:480`, `syspatch.c:230-237`, `core/compat/psp/syspatch.c:233-238`, `core/inferno/isocache.c:449`] |
| ARK-4 loads each `PLUGINS.TXT` line whose runlevel matches (`all`/`always`, `game` (which also matches homebrew), `umd`, `homebrew`, `pops`, `vsh`, or a game ID) and starts it with its path as `argp`. Holding START at boot disables every plugin; SELECT disables ARK's settings | [cited: ARK-4 `core/systemctrl/src/plugin.c:94-210`, `exitgame.c:283-293`, `loadercore.c:262-286`] |
| CFW plugins hook a game's syscalls with `sctrlHENFindFunction` + `sctrlHENPatchSyscall` and patch game code from SystemControl's start-module handler. Old kernel NIDs are mapped to 6.60's by ARK-4's NID resolver (`SysMemForKernel` `0xE6581468` → `0x13F4A0DE`, for example) | [cited: ARK-4 `common/include/systemctrl.h:400-500`, `core/systemctrl/src/nid_660_data.c:22-34`] |
| The display reads framebuffers in VRAM or RAM (16-byte aligned, stride a multiple of 64); the CPU's data cache is not seen by the display or the GE | [cited: PPSSPP `Core/HLE/sceDisplay.cpp:869-879`; review-rubi-psp-mem F5] |
| `sceCtrlSetButtonIntercept(buttons, IGNORE)` hides buttons from the user-mode buffers and latch; the kernel buffer keeps them | [cited: uOFW `src/kd/ctrl/ctrl.c:1129-1160`, `:1989-2029`, `:1881`] |
| PPSSPP 1.20.4 loads plugins from `ms0:/PSP/PLUGINS/<dir>/plugin.ini` after the game's module is loaded and before it runs, with no `argp`; it has no SystemControl | [measured: the skeleton's PPSSPP tests; cited: PPSSPP `Core/HLE/Plugins.cpp:202`] |
| PPSSPP knows partitions 1-6, 8 and 10 (8 and 10 are **the game's user memory** there); the free-size calls return error codes for the others; `sceKernelQueryMemoryPartitionInfo` is not implemented (0x8002013A); `mpidtext`/`mpiddata` and `stackMpid` are ignored; a plugin's start thread gets 256 KiB | [measured: `smoke/memprobe`, the reviewer's `ldprobe`; cited: PPSSPP `sceKernelMemory.cpp:392-414`, `sceKernelModule.cpp:1988`, `:2047`] |
| Luna's PPSSPP addresses are guest addresses in the game's main module, which PPSSPP loads where a PSP does; a native site is `text_addr + (luna_addr − 0x08804000)` | [cited: reports/hooks-psp.md §3] |

Error codes: 0x800200D2 is `SCE_KERNEL_ERROR_ILLEGAL_ARGUMENT`, 0x800200D6 `…_ILLEGAL_PARTITION` [cited: PPSSPP
`Core/HLE/ErrorCodes.h`].

**Free memory under PPSSPP** [measured: a kernel PRX in `PSP/PLUGINS/rubi/`, the fakevn EBOOT, at the plugin's
`module_start`, PPSSPPHeadless 1.20.4, 2026-11-04; **bench only**: PPSSPP's P1 is larger than a 64 MB PSP's whole
game-mode P1]:

| Partition | free (default) | free (`memory = 64` in `plugin.ini`) | 4 KiB test allocation |
|---|---:|---:|---|
| 1, 3, 4 (one 4 MiB region) | 3,784,704 B | 3,784,704 B | P1: 64 KiB at 0x08021e00 |
| 2, 6, 8, 10 (the game's user memory) | 24,732,672 B | 58,287,104 B | P2 High: 0x09fbf000 |
| 5 | 4,194,304 B | 4,194,304 B | 0x08400000 |
| 7, 9, 11, 12 | error 0x800200d2 | error 0x800200d2 | P9: error 0x800200d6 |

None of this says what a PSP has free during a game; the first hardware test measures it (§17).

## 3. Process and memory model

### 3.1 Two modules (ADR-0001)

Everything runs on the one Allegrex core the game uses, in its address space. There is no second process to put
heavy work in, as Rubi for Vita does with its game worker, so Rubi for PSP splits by time:

1. **`rubi.prx`, resident.** A kernel module loaded by the CFW at game start into P1. It identifies the game, runs
   the boot guard, installs the title's text capture, hooks the display and controller calls, keeps the text
   ring, watches for the hotkey, and loads, freezes for and unloads the overlay. It draws nothing: no renderer,
   font, dictionary, OCR or JPEG code (ADR-0012).
2. **`rubi_ui.prx`, the overlay.** A kernel module the resident module loads when the hotkey is pressed, into extra
   RAM (P9, else P11, else P8; P1 under PPSSPP) with `sceKernelLoadModule`'s `mpidtext`/`mpiddata`, and unloads
   after the game resumes. It holds the renderer, the fonts, layout and navigation, the dictionary lookups,
   readings, OCR and the card writer, and takes all its buffers from the same partition.

The modules share one table, `include/rubi_api.h`. The resident module passes its `RubiHost` (API version, data
directory, disc ID, the frozen frame, the text ring's read call, input state, log, heartbeat, the partition and its
limit, `alloc`/`free`) in `argp`, and the UI module fills in its `RubiUi` callbacks. A version mismatch is refused
with a message (§12). There are no NID exports between them.

### 3.2 Pools

| Pool | Partition | Held | What |
|---|---|---|---|
| `kernel` | P1 | game start to exit | the resident module's pages (with its rings), its thread stacks, firmware objects for us |
| `game` | P2 | game start to exit, code-hook titles only | one block for trampolines and the mailbox |
| `extra` | P9, else P11, else P8 (P1 under PPSSPP) | from the hotkey until shortly after the game resumes | the UI module's pages and stacks, every overlay buffer |

### 3.3 Budget table

Each row is a ledger item in `include/rubi_ledger_budget.h`. The gate fails when a pool's worst case exceeds its
limit or a built module needs more than its declared size. Every allocation is rounded up to 256 B before it is
counted, as the firmware rounds it [cited: uOFW `partition.c:562`]. A module's size is its load peak: the larger of
its file and its text + data + bss, rounded to 256 B [cited: uOFW `modulemgr.c:571`, `:1072`].

**Pool `kernel` (P1).**

| Item | Budget | Basis |
|---|---:|---|
| `rubi.prx` (text + data + bss) | 49,152 B | the skeleton is 16,384 B [measured: `_end` page-rounded, psp-gcc 15.2 `-Os`]; the full resident module is about 28 KiB of code [estimate] plus, in its bss: the 8 KiB text ring, the 2 KiB log ring, the last open's text (≤ 4,096 B, §5.7), its line hashes and texts (8 × 16 B + texts inside the 4,096 B), the page's finished readings (≤ 4 KiB; a reading is a 16 B `VjoRuby` plus its kana [cited: Rubi `core/furigana.h:15-19`]; what does not fit is recomputed), the watchdog's note, and `core/psp_config.c`'s line buffer (256 B): about 19 KiB of bss [estimate] |
| RubiMain stack | 8,192 B | Memory Stick I/O and module loads run on it, and firmware frames are on our stack on a PSP [cited: review F9]; painted on hardware in the debug build |
| `module_start` thread stack (at start only) | 8,192 B | declared with `module_start_thread_parameter`; the firmware's default is 4 KiB [cited: uOFW `modulemgr.c:1716-1725`, `:1470`] |
| module manager's temporary block per load (during a load only) | 512 B | `SceModmgrLMTmp` [cited: uOFW `modulemgr.c:423`] |
| firmware objects for us (UIDs, the module, threads, event flags, open files) | 4,096 B | [estimate]; a `SceModule` alone is 228 B [cited: uOFW `include/loadcore.h:814`]; measured on hardware from P1's free size around an open (§17) |
| **worst case** | **70,144 B** | every row at once [computed] |
| **limit** | **81,920 B** | a deliberate cap (80 KiB, 2.6 % of P1) |

**Pool `game` (P2), code-hook titles only.**

| Item | Budget | Basis |
|---|---:|---|
| hook block | 4,096 B | at most 6 sites a title (Luna's maximum [cited: Rubi `core/hook_luna_psp.inc`]): 6 × (128 B trampoline + 528 B slot) + 64 B header = 4,000 B [computed] |
| **limit** | **4,096 B** | one page; zero for static-buffer titles and OCR-only games |

**Pool `extra`, phase by phase.** The overlay's buffers are taken in phases, and the jobs never overlap: an OCR job
ends (and frees its rows) before readings, a card or earlier lines start, because they need its text, and OCR
cannot start while they run (one UI thread, §4). The runtime ledger checks the pool's limit on every take as well as
each item's budget, so a sequencing bug fails an allocation (and degrades) instead of overrunning.

| Phase | Item | Budget | Basis |
|---|---|---:|---|
| base | `rubi_ui.prx` (load peak) | 327,680 B | [estimate]: the Rubi core it needs, psp-gcc `-Os`: local_dict 28,518, sentence_reading 17,482, styled 4,491, furigana 2,632, text_rows 2,652, textnorm 2,636, utf 1,884, linebreak 1,521, anki 5,726, anki_queue 4,884, json 4,586, jpegsw 4,706, hook_text 14,034, hook_re 5,862, history_lines 3,670, arena 1,068 B [measured]; VOCR `vocr.o` 33,823, `vocr_lines.o` 19,084, `vocr_lines_refine.o` 7,904 B [measured: vita-vn-ocr d408fe3 `psp/`]; renderer, layout, navigation, the built-in ASCII font and glue 40-80 KiB [estimate] |
| base | the UI module's start thread stack | 4,096 B | [cited: uOFW `modulemgr.c:1725`, `:1743`] |
| base | RubiUi stack | 32,768 B | [estimate]; VOCR used 3,080 B of 4,096 [measured: PPSSPP]; painted on hardware |
| base | frame backup | 522,240 B | 480 × 272 × 4 [computed] |
| base | fonts (the chosen Japanese size's file + `rubi_latin.rfnt`) | 327,680 B | [estimate] 16 px glyphs of every character Rubi's CP932 decoder produces (7,724 double-byte cells [cited: Rubi `core/hook_cp932.inc:3`]) and §6.3's extras at 32 B each, about 254 KB; a code-point index of about 32 KB; the 12 px Latin and 8 px reading sets about 8 KB; one Japanese size is read, never all three |
| base | text and layout (the page in UTF-8, its readings, spans) and the configuration (`config.ini` read whole, capped at 16 KiB, and Rubi's 1,364 B `VjoConfig` [measured: review round 2]) | 32,768 B | [estimate]; a page is at most 4,095 B, as in Rubi [cited: `docs/local-dictionaries.md`]; a larger `config.ini` is refused with a message |
| base | dictionary lookup arena | 65,536 B | Rubi's one lookup arena, with its session; 53,584 B used at most over 25 Daijirin cases [cited: Rubi `docs/local-dictionaries.md:144`] |
| OCR job | model `VOCR6.2_S_w8.vocr` | 819,792 B | [measured: file, sha256 864bbd19…] |
| OCR job | recognizer arena (w8f, tile 4, ≤ 1,024 px) | 118,432 B | [measured: PPSSPP, `fl10_profile.py`] |
| OCR job | model + context structs | 3,920 B | [measured: PPSSPP] |
| OCR job | grey crop (the whole screen) | 130,560 B | 480 × 272 [computed] |
| OCR job | line finder arena (the whole screen) | 25,355 B | [cited: vita-vn-ocr `psp/README.md`] |
| reading jobs | readings scratch | 196,608 B | `VJO_READINGS_SCRATCH` [cited: Rubi `core/sentence_reading.h:44`] |
| reading jobs | card arena | 90,112 B | `ANKI_FULLEST` 87,013 B on the host [cited: Rubi `docs/memory-ledger.md`] |
| reading jobs | the card's JPEG | 131,072 B | [estimate] output and encoder state; a native frame is about 24 KB at quality 70 [cited: Rubi `docs/anki.md:743`] |
| reading jobs | earlier lines (a visit's table + the last 24 KiB of `history.csv`) | 40,960 B | Rubi's 16,384 B visit and 24,512 B read [cited: Rubi `docs/line-history.md:101-108`] |
| **worst case** | base 1,312,768 + max(OCR job 1,098,059, reading jobs 458,752) | **2,410,827 B** | [computed] |
| **limit** | | **2,621,440 B** | 2.5 MiB: 210,613 B over the worst case |

### 3.4 Preflight, reserve, degrade

When the hotkey is pressed, the resident module picks the overlay's partition:

1. **Candidates.** On hardware: P9, P11, P8, each only if `sceKernelQueryMemoryPartitionInfo` returns 0 with a size
   above 0 (ARK-4's high-memory mode leaves P9 in place with size 0 [cited: ARK-4 `high_mem.c:76-95`]), attribute 12,
   and a range outside P2's, compared as physical addresses (`& 0x1FFFFFFF`: sysmem keeps P8-P11's start in the kernel
   segment and P2's without it [cited: uOFW `sysmem.c:646-695`]). Under PPSSPP: P1 only. Free sizes
   are read only for a partition that passed (§2: a missing partition crashes the firmware), and as signed values.
2. **Reserve** left free beside us: P9 1 MiB (its other users: the firmware's UMD cache on physical UMDs, the ISO
   cache, the PSP Go's Pause Game [inference, review F8], other plugins); P11 and P8 512 KiB (P8 also gives every
   LoadExec or ExitVSH its 32 KiB stack in a game [cited: uOFW `loadexec.c:1012-1025`], also when the watchdog leaves the
   UI module loaded there); PPSSPP's P1 256 KiB [estimates; revised after §17].
3. **Tiers**, against the largest free block, first that fits:
   - **full**: worst case + reserve (3,459,403 B in P9);
   - **no OCR**: base + reading jobs (1,771,520 B) + reserve: hooks, lookups, readings and cards;
   - **message only**: the UI module, its stacks and a 32 KiB band buffer (397,312 B) + reserve: a one-line message
     about the free memory on an opaque band whose rows are saved and restored (§12);
   - **log only**: nothing opens; `log.txt` gets every candidate's free sizes, and the next open that works says
     why (§12).
4. Blocks come from the low end of the partition (`PSP_SMEM_Low`): the ISO cache takes P9's top.

A failed allocation after a passed check is normal and degrades to the next tier; it never crashes. Every allocation
is freed at close, in reverse order. The `extra` pool must read 0 after close; the debug build also compares the
partition's total free size before the open and after the close.

**Load times** [estimate: Memory Stick PRO Duo sequential reads of 1-4 MB/s]: the UI module (320 KiB) takes 0.08-0.33 s
before the freeze, the fonts (320 KiB) as much after it, and the model (820 KB) 0.2-0.8 s more when OCR runs. Keeping them loaded across
opens is a later option, only if §17 shows the extra partition stays free.

### 3.5 The memory ledger (adapted from Rubi for Vita)

- `include/rubi_ledger_budget.h`: one `#define` per item, pool limit and phase sum, with its source, in plain integer
  arithmetic both C and the checker read. Items follow a naming rule (`RUBI_BUDGET_K_*` kernel, `_G_*` game, `_XB_*`,
  `_XO_*`, `_XR_*` the extra pool's base, OCR job and reading jobs), from which the checker derives each pool's worst
  case and fails when the header's sum differs; `RUBI_CHECK_*` defines state inequalities (for example that the OCR
  job is the largest job) and must evaluate to 0 or more.
- `core/ledger.c`: current and peak bytes per item and pool; a take over its item's budget or its pool's limit is
  refused and not counted.
- The wrappers (`plugin/mem.c`, `ui/mem.c`) are the only callers of the kernel's allocators, thread creation and
  module loads; they suspend interrupts around each ledger call, so RubiMain and RubiUi can share it. An OCR job starts
  only when no reading job is held (a readings range paused for the cursor is stopped first), so the jobs never
  overlap.
- `tools/check_ledger.py` fails the gate on such a call elsewhere (in the sources, and in what every object linked
  into a module references, so macros and the submodules' code are covered), a pool over its limit, a failed check,
  or a built PRX whose load peak exceeds its declared size, and prints the table.
- At run time the ledger's table goes to `log.txt` at each open and close.

## 4. Threads and priorities

PSP priorities: a lower number runs first; user threads use 0x08-0x77 [cited: PPSSPP `sceKernelThread.cpp`].

| Thread | Module | Priority | Stack | Life | Does |
|---|---|---:|---:|---|---|
| `RubiMain` | resident | 0x77; 0x2F from the arm to the release | 8 KiB in P1 | game start to exit | every 100 ms: drains the mailbox or reads the static buffer into the ring; on the hotkey: the preflight, loading and starting the UI module, arming the freeze; while frozen: the watchdog (§6.1); after a close: stopping and unloading the UI module |
| `RubiUi` | UI | 0x30 | 32 KiB in `extra` (`stackMpid`) | overlay open | input, drawing, lookups, readings, OCR, cards |

- RubiMain runs only when the game's threads at 0x77 and above sleep, which VN main loops do while they wait for
  vblank [estimate]. It may block in file and module calls; the game never waits on it. While the overlay is open it
  runs at 0x2F, above RubiUi, but sleeps 100 ms between its checks.
- RubiUi runs while the game's frozen thread waits. Between OCR lines and between the readings' lookups it sleeps
  1 ms (`sceKernelDelayThread(1000)`; a 0 µs delay may not yield [cited: PPSSPP `sceKernelThread.cpp`]), so the
  game's other threads (audio, streaming) keep running.
- **The CPU clock.** While OCR runs, the UI module asks for 333/166 MHz (`ocr_clock = 333`, the default), reads the
  clock back (ARK-4's clock settings make the call a no-op that returns 0 [cited: ARK-4
  `core/systemctrl/src/cpuclock.c:40-60`]), logs the clock OCR ran at, and restores the game's clock before the game
  resumes.
- Hooks run on game threads (display, controller, text trampolines): bounded copies and checks, no allocation, no
  file I/O, no locks, no calls into the UI module. Only the display hook waits (§6.1). The one exception is the exit
  hook's in-place write of `boot.txt` (§12): the game is ending.

## 5. Text capture

### 5.1 Which game is running

At `module_start` the resident module reads the disc ID from `PARAM.SFO`'s `DISC_ID`, else `disc0:/UMD_DATA.BIN`
[measured: both under PPSSPP, with fakevn's disc folder]; which ID a PSN package's `disc0:` gives, and what
`sceKernelGetGameInfo` says, is checked on a PSP (§17 item 6). PSN and UMD versions of a VN have different IDs
(`NPJH50382`, `ULJM05467`); the catalogue lists both where they share an executable. Without a disc ID (homebrew,
the CFW's own menu) the module stays inert and logs one line.

### 5.2 The catalogue (`hooks.bin`)

`tools/gen_catalogue.py` writes a binary file (a sorted ID index, then one record per title) from:

1. `hooks/profiles.json` (committed): one row per title: site, signature words (exact, or masked where the loader
   relocates them), buffer address and how it is relocated, encoding, longest line, filter, verification status.

   | Title (IDs) | Executable | Site / buffer | Filter | Status |
   |---|---|---|---|---|
   | Memories Off 6 (NPJH50382, ULJM05467) | ET_EXEC | site 0x08898920, buffer 0x089DA830, CP932, ≤ 156 B | 5pb | PPSSPP: 1,963 of 1,965 pages [cited: Rubi PR #318 `core/psp_text.c`] |
   | Sharin no Kuni (NPJH50621, ULJM06022) | relocatable | site 0x088749D4 (relocated fields masked); buffer from the relocated `lui s5,0x9cb; addiu s5,s5,-25256` pair (`3C1509CB 26B59D58` at 0x08874870/74 in RAM) → 0x09CA9D58; CP932, ≤ 182 B | 5pb with the `%X` codes | PPSSPP [cited: rubi-psp-hooks notes] |
   | CHAOS;HEAD NOAH (NPJH50551, ULJM05692) | ET_EXEC | site 0x08898F1C, buffer 0x08A4185C, CP932, ≤ 512 B until the farm data gives its longest line | CHAOS;HEAD | PPSSPP [cited: same] |
   | Memories Off ~Sorekara~ (NPJH50132, ULJM05350) | ET_EXEC | site 0x08942070, buffer 0x08BA8100, CP932 | KID: `%N`, `%Cxxxx`, `%LC`, `%FS`, `%FE`, `⑳` [cited: PR #318 `VJO_RF_KID`] | PPSSPP: 1,848 of 1,851 pages [cited: PR #318] |
   | Hayarigami (NPJH50001, ULJS00035) | relocatable | buffer 0x089170DC; no site or signature yet | unknown | **unverified**: not used until it has a signature |
   | fakevn (FAKE00001) | relocatable | `fakevn_shown` after its magic; `show_page` (`a0`) | none | the PPSSPP tests |

2. LunaTranslator's PSP table (`ppsspp_1.cpp`, vendored in Rubi for Vita, GPL-3.0): tiers A1 (49 entries, no
   filter) and A2 (166, string-replacement filters) as code hooks; B1 (161, regex filters), B2 (12, one character
   a hit) and C (27, custom functions) later [cited: reports/hooks-psp.md §3].

The resident module reads only the running title's record (the index, then one seek) into a 512 B buffer on
RubiMain's stack. The catalogue is not held in memory.

### 5.3 Static-buffer profiles (the first build relies on these)

The game keeps the shown page as one string at a known address. At start, the resident module checks the
signature words at the site (relocated by `text_addr − 0x08804000` for a relocatable executable, masked where the
profile says so) and rebases the buffer the same way; another version or executable fails here and the profile is
skipped with a log line. Every 100 ms RubiMain then reads the buffer: a bounded, NUL-terminated read of at most the
profile's longest line, inside P2's range (queried at start). A line enters the ring only when it is the same over
two polls, differs from the last line, and decodes in the profile's encoding. No game code is patched and no game
memory is taken. A partial line from a typewriter effect cannot pass two equal polls while it is still growing.

### 5.4 Code hooks (Luna's tier A; off by default in the first pre-release)

They are built and host-tested in phase 1, and used only with `code_hooks = on` until a hardware run confirms the
patch path. At the game module's start (from SystemControl's start-module handler; under PPSSPP from
`module_start`, where the game module is already loaded) the resident module:

1. computes the site, `text_addr + (luna_addr − 0x08804000)`, and refuses it outside the module's text;
2. accepts only a function entry (`addiu sp, sp, -N` at the site) or a return point (`jal`/`jalr` two words
   before) [cited: reports/hooks-psp.md §3]; refuses a site whose two words include a branch, jump, `syscall`,
   `eret` or `ll`/`sc`, or whose previous word is a branch (a delay slot); scans the module's text once for
   branches and jumps to site + 4 and refuses such a site;
3. allocates the `game` block once, from the top of P2 (`PSP_SMEM_High`), and writes a trampoline per site: save the
   registers it uses; check that the whole copy range (and, for `DATA_INDIRECT`, the extra dereference) lies inside
   P2's range; claim the slot with `ll`/`sc` on its sequence number and drop the hit if it is odd (another thread is
   copying); copy at most 512 B, stopping at the encoding's NUL; release the sequence number; restore the registers;
   run the two original words; jump back to site + 8. Stores and the reader's loads are both cached: one core, so
   they are coherent;
4. writes `j trampoline; nop` over the site, then writes back and invalidates the data cache and invalidates the
   instruction cache over the whole block and the two words (`sceKernelDcacheWritebackInvalidateRange`,
   `sceKernelIcacheInvalidateRange`).

RubiMain copies a slot only when its sequence number was even and unchanged across the copy. A slot that changes
more than 20 times a second is a per-character renderer and is dropped for the session. Luna's addresses were found
in PPSSPP and are unverified on hardware [cited: reports/hooks-psp.md §3]; their text is marked "hook (unverified)"
until §5.7's check or a hardware test confirms a title.

### 5.5 Decoding and filters

Bytes are decoded with Rubi's `core/hook_text.c` (CP932, UTF-8, UTF-16LE). Filters are C, host-tested: 5pb (`%K`
`%P` `%p` removed, `%N` → newline, `∬` removed, `{base}[reading]` → base, `%X<2 hex>` and `%XE` removed), CHAOS;HEAD
(`%T\d+ %t\d+ %O\d+ %L[A-Z] %C[0-9A-F]{4} %F[SE] %B\d[SE]` removed) [cited: rubi-psp-hooks notes], KID (ported with
its tests from PR #318), and Luna's A2 string replacements, generated with the catalogue. B1's regex filters can use
Rubi's `core/hook_re.c` (5,862 B [measured]) later. The ring holds raw bytes; the UI module decodes them at open.

### 5.6 OCR fallback

When §5.7 calls for it, the UI module reads the frozen frame with vita-vn-ocr's runtime:

1. convert the dialogue region of the frame backup to 8-bit grey (any of the four pixel formats);
2. find its lines with `vocr_lines` (25,355 B arena for the whole screen [cited]);
3. recognize each line with VOCR6.2 Small, w8f weights, greedy CTC decoding, scalar kernels by default (ADR-0004),
   drawing each line as soon as it is read, with `Reading the text… line 2 of 3` on the status line.

Rubi for Vita's beam search with its language model, its text spotter and its confidence cascade are not in v1.
The Normal model is limited by speed as well as memory: vita-vn-ocr found no PSP recognizer that matched VOCR5-S's
accuracy within an estimated 1 s a box [cited: vita-vn-ocr `docs/vocr6-psp.md:8-24`].

**Speed** [measured: PPSSPP 1.20.4 JIT, 333 MHz, `fl10_profile.py` on generated lines, 2026-11-03; emulator figures,
no accuracy claim]: scalar w8f 12.32 ms a CTC frame, VFPU w8f 8.37 ms (tile 4), VFPU tile 16 7.47 ms with a 353,536 B
arena, scalar w8i 15.90 ms. vita-vn-ocr's calibration puts a console at 1.05-1.45 × the emulated time for scalar w8f
and 0.98-1.55 × for the VFPU [cited: `psp/README.md`]. Real PSP text boxes are 75 CTC frames at the median and 166
at the 90th percentile [cited: vita-vn-ocr `docs/vocr6-psp.md:46`], so recognition alone takes 0.97-1.34 s at the
median and 2.15-2.97 s at the 90th percentile, scalar [estimate], after the model's load (§3.4). The VFPU kernels are
bit-exact in PPSSPP; they stay opt-in (`ocr_vfpu = on`) until a console run's built-in host check passes, because
the real VFPU flushes denormals [cited: vita-vn-ocr `psp/README.md`].

**Dialogue region.** As in Rubi for Vita: □ draws it, hold □ restores the full screen, and it is saved per title in
`region.ini`. Without one, the first open reads the whole screen.

### 5.7 Which text the overlay shows

As in Rubi for Vita, a trusted hook's line is shown without OCR, and OCR runs only when no trusted hook has text
[cited: Rubi `docs/guide.md:368-374`]. At each open:

1. a **trusted** stream with a line (a profile of `profiles.json` whose signature matched, or a code hook confirmed
   this session): its newest line, whether or not it is newer than the last open. A screen the hook does not copy (a
   choice menu, the backlog) therefore shows the hook's last line, Rubi's stated price; △'s "OCR of the region" and
   hold △ read what is on screen;
2. else an **unverified** hook line newer than the last open: checked once per stream and session against OCR of the
   region (`hook_check = on`, the default). On agreement (≥ 80 % of characters [estimate of a useful threshold; the
   hooks helper tunes it on PPSSPP lines]) the stream becomes trusted for the session; on disagreement the overlay
   shows OCR's text, keeps the hook's line one △ press away, and logs both;
3. else OCR of the region, **reusing unchanged lines**: the line finder runs (about 25 ms for a 480 × 90 region
   [cited, emulated: vita-vn-ocr `psp/README.md:307-309`]), and each found line whose pixels hash as a line of the last
   open did keeps that line's text, as Rubi's jobs reuse unchanged lines [cited: Rubi `docs/guide.md:891-892`]. A
   blinking "next" icon then re-reads one line, and an unchanged page loads no model. The hashes and texts of the last
   open's lines (at most 8) live in the resident module's bss with the last open's text (≤ 4,095 B).

△ shows the source line first, for example `Hook: Memories Off 6 (signature matched)`,
`Hook (unverified): ULJM05889 site 1`, `OCR: VOCR6.2 Small, 3 lines (2 reused), 0.6 s`, or
`OCR: this title's hook does not match this version (log.txt)`. Each further press cycles through the hook streams
(a code-hook title can have up to six sites: a name plate, a choice) and "OCR of the region". Holding △ for 1 s reads
the whole screen once with OCR, as Rubi's rear-touch double tap does. Short presses of △ and □ act on release, so a
hold does not first cycle the source or start a region.

### 5.8 Earlier lines

RubiMain stamps each line it puts in the ring with its capture time. When the overlay opens (the game is frozen), after
the first draw, the lines that reached the ring since the last open are appended to `history.csv` in Rubi for Vita's
format, keyed `psp-<disc ID>` [cited: Rubi `docs/line-history.md:44-48`]; a ring that overflowed between two opens is
marked as a gap. An OCR title, whose ring stays empty, appends each open's text when it differs from the last appended
line (`line_source` ocr, with its model). Up past the text's top row reads the last 24 KiB of `history.csv` with Rubi's
`core/history_lines.c` and shows this game's earlier lines (up to 32), as Rubi does; a card from an earlier line has
that line as its sentence and no screenshot, with Rubi's status `Saved for Anki (an earlier line: no screenshot)`
[cited: same, 73-81]. The lines survive restarts. Reading statistics can later be counted from them without any write
during play. A hold-△ whole-screen read and a read-a-box-once text are not appended, as in Rubi [cited: Rubi
`docs/guide.md:289-290`, `304-305`]; an earlier line gets readings over its kanji, computed as for the page and not
kept.

## 6. The overlay

### 6.1 Opening: load first, then stop the game at a frame boundary (ADR-0002)

The open is a state machine in shared code (`core/freeze.c`, host-tested), driven by the display hooks on hardware
and under PPSSPP alike:

1. **Hotkey** (§7): the controller hook sets `want_open`, and every button is hidden from the game at once
   (`sceCtrlSetButtonIntercept`; the PPSSPP path masks in its stub hooks), so the presses that follow the chord never
   reach the game; they are released again if the open is cancelled.
2. **Load** (game running): RubiMain runs the preflight (§3.4), loads and starts `rubi_ui.prx` in the chosen partition
   (its start thread declared at priority 0x77), and RubiUi takes its base buffers, then waits for `frozen`. No
   module-manager call is ever made while a game thread is held: the module manager has one lock, and a frozen game
   thread may hold it [cited: uOFW `modulemgr.c:1376-1405`]. The fonts are read after the freeze, so the load while the
   game runs is the module alone (320 KiB, 0.08-0.33 s [estimate]); an ISO game that streams from the Memory Stick may
   still hitch for that time [estimate].
3. **Arm**: the next call of `sceDisplaySetFrameBuf`, `sceDisplayWaitVblankStart(CB)`, `sceDisplayWaitVblank(CB)` or
   `sceDisplayWaitVblankStartMulti(CB)` from a game thread in thread context runs the original and then waits (a
   non-CB wait: the frozen thread's callbacks do not run; HOME and suspend close the overlay first, §6.6) on the
   overlay's event flag in 100 ms slices. Thread context is checked with `sceKernelIsIntrContext() == 0` on hardware;
   PPSSPP lacks that call [measured: review round 2, `ctxprobe`] and its own waits refuse in an interrupt, so the PPSSPP
   path skips the check. If the wait itself returns `SCE_KERNEL_ERROR_CAN_NOT_WAIT` or `…_ILLEGAL_CONTEXT`
   (0x800201A7, 0x80020064), the call is treated as not frozen and passes through.
4. **Frozen**: from then on, any display call from a game thread blocks before it calls the original, and a display
   call from an interrupt handler (which cannot block) returns 0 without calling the original, logged once, so nothing
   can flip the display under the overlay. RubiUi waits one vblank (its own kernel call is not hooked), so a buffer the
   game set with `PSP_DISPLAY_SETBUF_NEXTFRAME` is the shown one; polls `sceGeDrawSync(1)` for up to 100 ms
   (`DrawSync(0)` can wait for ever on a stalled list [cited: uOFW `ge.c:2415-2463`]); if the GE is still busy, the open
   is aborted and the game released. It then reads the shown buffer (`sceDisplayGetFrameBuf`), validates it (address
   not 0, 16-byte aligned, stride a multiple of 64, a known format, the whole extent inside VRAM or P2), writes back
   and invalidates the shown buffer's cached range once (a frame the game drew with the CPU can hold dirty lines),
   copies it into the frame backup, writes `open=1` (§12), reads the fonts, and draws.
5. **Busy game**: if no game thread reaches a display call within 500 ms of the arm, the open is cancelled: the
   buttons are released, the UI module is stopped and unloaded, and the next open says `Last L + R: the game did not
   reach a frame within 0.5 s (loading?)` (§12).

**The watchdog runs in RubiMain**, which is idle while the overlay is open. From the arm to the release RubiMain runs
at 0x2F, above RubiUi (0x30), and checks every 100 ms: RubiUi ticks a heartbeat around every blocking call and
announces how long a long step may take (`busy_until`; an OCR line: 10 s at the lowest clock [estimate]; the
message-only tier's 2 s). When RubiUi's thread is no longer running, or the time passes both `heartbeat + 2 s` and
`busy_until`, RubiMain first drops RubiUi to 0x77 (`sceKernelChangeThreadPriority`), then sets the abort flag and the
event flag (the game resumes), then goes to 0x76 for the rest of the session: one step above the dropped UI (the
scheduler switches only to a strictly better priority, so at an equal 0x77 a looping UI would keep it from the CPU
[cited: PPSSPP `sceKernelThread.cpp:1589-1596`]), and still below every game thread up to 0x75. A looping RubiUi then
takes only idle time; it checks the
abort flag before every framebuffer write and between steps, never restores the frame after it (the running game owns
its buffer again), and exits. The module and its pool are unloaded only after RubiUi has exited; if it never does,
they stay at 0x77, the overlay is off for the session, L and R pass straight through, and the watchdog's log line and
`note=` are kept in RAM and written with the reboot phase's write (§12): a write at the release could hang behind a UI
stuck in a Memory Stick call. The
display hook's 100 ms slices only notice the release. Time comes from `sceKernelGetSystemTimeWide`, and a gap across a
suspend is ignored.

No thread is suspended: a thread stopped by `sceKernelSuspendThread` can hold a kernel lock or be inside a Memory
Stick read, and the game's audio thread must keep running. The freeze blocks display calls only: another game thread
could still draw into the shown buffer with the GE while the overlay is open; none is known to, and §17 item 7 watches
for it.

### 6.2 Drawing

RubiUi draws into the shown buffer with the CPU, through its **uncached** mirror (`(address & 0x1FFFFFFF) |
0x40000000`), and reads the backup's source the same way, so neither the display nor the GE ever sees stale or late cache lines [cited:
review-rubi-psp-mem F5]. A navigation step redraws only the rectangles that changed, from the backup. At close it
copies the backup back, so the frame is exactly the game's when the game resumes. The renderer handles the four PSP
pixel formats (565, 5551, 4444, 8888) and any stride. It does not use the GE.

An alternative stays open for later (ADR-0002): copy the frame into a buffer of ours in the `extra` pool, draw there
in one pixel format, and point the display at it with the kernel's `sceDisplaySetFrameBuf`, restoring the game's
display parameters on resume. It costs the same 522,240 B, never writes game memory and needs one pixel format;
whether the display can scan out of P9 is item 9 of §17.

The open draws in this order: the dimmed frame and a status line first, then the text, the entry, then the readings
as they arrive.

### 6.3 Fonts (ADR-0005)

The PSP has no UI toolkit for a plugin (Rubi for Vita draws with PAF). The fonts are 1-bit glyphs indexed by code point,
one file per Japanese size so the overlay reads only the size it uses:

- `rubi_ja16.rfnt` (the default; `rubi_ja14.rfnt` and `rubi_ja12.rfnt` as options): every code point Rubi's CP932
  decoder can produce (7,724 double-byte cells, NEC row 13 and the IBM extensions included [cited: Rubi
  `core/hook_cp932.inc:3`]; it maps 0x8160 to U+FF5E, so ～ is in the font under U+FF5E), plus Latin-1, General
  Punctuation, the symbols Rubi's strings use (· ▲ ▼ → … √), and the dictionary bundle's kanji outside these (CJK
  compatibility ideographs and characters beyond the BMP, as far as the budget allows);
- `rubi_latin.rfnt`: a 12 px Latin set (English, the status line, the footer) and an 8 px reading set (kana, ASCII).

A definition line is drawn at 12 px; a code point the 12 px set lacks (the Japanese inside a definition, such as a
VNDB entry's `Haizawa Kazuki (灰沢 一樹)` [cited: Rubi `host/tests/test_sentence_reading.c:132-134`]) is drawn from the
Japanese file, and that line takes the Japanese size, as the kanji lines already mix their 16 px kanji with 12 px
English. `tools/make_font.py` builds the files from pinned, freely redistributable pixel fonts (candidates: Shinonome
12/14/16, public domain; JF Dot / M+ bitmap fonts; Misaki 8 × 8 for the readings; the overlay helper checks each
licence) and reports the coverage against the bundle's headwords, definitions and kanji lines and against the farm
titles' hooked lines (checked locally, never committed). The font files are release assets, not committed; the UI
module reads the chosen two at open (≤ 320 KiB together). A character missing from them is drawn as a box and logged
once. A 95-glyph 6 × 8 ASCII font (760 B [computed]) is compiled into `rubi_ui.prx`, so it can always say what is
wrong, even without the font files (§12).

Physical sizes [estimate: from each screen's diagonal and resolution; review-rubi-psp-ux §3]: Rubi on a Vita draws
Japanese at 27 px, 3.1 mm; 16 px on a PSP-3000 is 3.2 mm (12 px would be 2.4 mm, 2.1 mm on a Go). The game's own text
is about 19 px high [cited: vita-vn-ocr `docs/vocr6-psp.md:44`].

### 6.4 Layout at 480 × 272

```
+--------------------------------------------------------------+
|        がっこう                                               |  readings, 8 px
| 今日は ［学校］ へ行って、それから図書館で本を                 |  text, 16 px, about 29 a row
| …                                              (up to 4 rows) |  4 x (8 + 16 + 2) = 104 px
+--------------------------------------------------------------+
| 食べる (たべる) #312                                          |  Rubi's entry: headword 16 px
| Conjugation: polite past                                      |  the conjugation line (blue)
| to eat                                                        |  definitions, 12 px, scrolled
| 食=eat, food                                                  |  kanji lines (16 px kanji)
| [VNDB Names] …                                                |  the other dictionaries' entries
+--------------------------------------------------------------+
| Anki queue: 3 · export on a PC or a Vita                      |  status line, 12 px
| ←→ word ↑↓ row ○ card × box □ region △ source  L+R close      |  footer, 12 px
+--------------------------------------------------------------+
```

- The entry is Rubi's `vjo_styled_entry` output (`core/styled.c`), drawn from its spans with Rubi's colours
  (`VJO_RGB_HIGHLIGHT`, `_READING`, `_RANK`, `_DIM`): `headword (reading) #rank` or `unranked`; the conjugation line
  for an inflected match; the definition; the kanji lines; then each other enabled dictionary's entry for the same
  span, and `More entries omitted. Look up a specific reading.` when they do not fit; a long definition is clipped
  with `…`, keeping its kanji lines [cited: Rubi `core/styled.c:197-284`, `docs/local-dictionaries.md:180-271`].
- **Readings** are word-level, centred over their word. Where a reading is wider than its base, the base is spaced
  out, or the reading overhangs a neighbouring kana by at most one reading character, never over the next word's
  reading. Line breaks come from `core/linebreak.c`, as in Rubi.
- **The status line** shows the newest of `Looking up words…`, the status, the queue line (only with mining on) and the
  card's status; config warnings come after the entry, in red, scrolled with L / R, as Rubi puts them in its scrolled
  body [cited: Rubi `shell/overlay.cpp:523-618`]. `OCR off: not enough memory …` is shown only when the text came from
  OCR or △ asked for it.
- **More than four rows** (a whole-screen read, bases spaced out under wide readings): the text area scrolls with the
  cursor, with a mark for more text above or below, as Rubi's header does. In the earlier-line view each neighbour gets
  one dimmed row inside the four.
- **The footer** names the system's confirm and cancel buttons (○/× swapped by region), the card action only with
  mining on, and Cancel's read-a-box-once.
- Exact metrics are the overlay helper's, laid out on the host with golden images; at 16 px the text has about 29
  characters a row and four rows, and the entry about nine 12 px lines [computed].

### 6.5 Closing

L + R closes: restore the frame (unless aborted), write `open=0` and, the first time, the boot record's `ok` (§12),
restore the game's clock, set the event flag (the game resumes inside its display call), then RubiMain stops and
unloads `rubi_ui.prx` and checks that the `extra` pool reads 0. Every button stays hidden from the game until all of
them are released (§7).

### 6.6 System events while the overlay is open

- **HOME (PS on the Go)** closes the overlay at once through the normal close, then the system's menu acts. So a
  Quit from that menu always finds the overlay closed.
- **Suspend** (the power switch, the battery): a system-event handler in the resident module closes the overlay
  before the suspend is allowed.
- **Pause Game on the Go**: as HOME (it is reached through PS), so our extra RAM is free before it runs [inference;
  §17 item 7].
- **Suspend, then resume**: the close on a suspend writes nothing (the Memory Stick goes down with the suspend);
  `open=0` is written at the next freeze or in the reboot phase, whichever comes first, so no write happens while the
  game runs.
- **ARK-4's exit chords** (L + R + START + DOWN to its launcher, L + R + SELECT + DOWN to the XMB, read in its own
  controller hooks [cited: ARK-4 `core/systemctrl/src/exitgame.c:31-32`, `162-186`]): Rubi's chord does not fire while
  START or SELECT is held, a pending open is cancelled when the exit begins, and the reboot phase writes `open=0` with
  `ok` (§12).
- **Fixed waits** (the message-only tier's 2 s, the Memory Stick message's 2 s) announce themselves with `busy_until`,
  so the watchdog never releases the game with a message still drawn.
- **Memory Stick errors**: a card that cannot be written shows Rubi's status (`Card not saved: cannot write
  …anki_queue (space?)`) and the overlay stays open; a dictionary file error shows Rubi's error in the entry [cited:
  Rubi `docs/anki.md:69`, `docs/local-dictionaries.md:474-475`]. Only a Memory Stick that is gone closes the overlay,
  after drawing the message for 2 s.

## 7. Input (ADR-0008)

- **Hotkey: L + R** (`toggle_button`, as in Rubi), with Rubi for Vita's `kernel/triggers.c` compiled from the
  submodule, unchanged, in the game: a lone part of the chord is hidden from the game for up to 300 ms
  (`COMBO_DELAY_US`), a tap released inside the window is replayed to the game for at least 34 ms
  (`TRIG_REPLAY_MIN_US`), and the chord fires whenever it becomes complete, in any order [cited: Rubi
  `kernel/input.c:239`, `kernel/triggers.c:4-44`, `kernel/triggers.h:31-54`]. It does not fire while START or SELECT is
  held in addition to the trigger's own buttons (ARK-4's exit chords are L + R + START/SELECT + DOWN, §6.6). Rubi's
  other values work too (`select`, `start`, `select+l`, `select+r`); a single-button trigger hides that button from
  the game (Rubi's rule [cited: Rubi `kernel/triggers.h:32`]), so `start` would take the game's pause menu away;
  `rear_double_tap` is "not used on a PSP". What a VN player sees: a lone tap of L or R arrives up to 300 ms late; a held R
  (skip) starts up to 300 ms late; the chord itself never reaches the game. **In the open overlay**, L + R closes only
  when both are pressed from released within 300 ms (`ui/`, host-tested), so a trigger held to scroll the definition
  and then the other does not close it. When the overlay cannot open in a session (the watchdog closed it, `open=1`
  was found), the chord window is off and L and R pass straight through. The debug build logs each chord's L-to-R gap
  (§17).
- **Masking.** From the chord to the close, and after the close until every button is released, the resident module
  hides the game's buttons (mask 0xFFFF) with `sceCtrlSetButtonIntercept(…, IGNORE)`; the controller hook itself, on
  the game's threads, restores each bit's mode once every button is released, on every path (close, cancel, release),
  so the game's input never depends on RubiMain getting the CPU. While the buttons are hidden the hooks also centre the
  analog nub, as ARK-4's `noanalog` setting does [cited: ARK-4 `core/systemctrl/src/exitgame.c:149-158`]. The intercept
  covers every user-mode read path and keeps make and break events consistent; RubiUi reads the kernel buffer, which keeps them [cited: uOFW
  `ctrl.c:1129-1160`, `:1881`, `include/ctrl.h:814-823`]. Each bit's previous mode is saved with
  `sceCtrlGetButtonIntercept` and restored (not set to NO_MASK, which would undo another module's intercept and start
  reporting bits above 0xFFFF to the game [cited: uOFW `ctrl.c:1153-1157`]). PPSSPP lacks the intercept [measured:
  review round 2, `ctxprobe`], so the PPSSPP path masks in its stub hooks. The controller hooks are needed only for the chord window: they cover all ten user
  read functions (`sceCtrlPeek/ReadBufferPositive/Negative`, their `…2` variants, `sceCtrlPeek/ReadLatch`), and the
  Negative variants report a hidden press by setting its bit [cited: uOFW `ctrl/exports.exp:14-25`, `ctrl.c:2148`].
- **Navigation, ported from Rubi for Vita:** Left/Right move a word (Whole word) or a character (Character, set by
  `highlight_mode`), across rows in reading order; Up/Down move a row, and Up past the top row shows earlier lines
  (§5.8); held, they repeat after 0.35 s at 10 steps a second. The analog nub follows Rubi's left-stick rules: one
  character a step in both modes, faster while held up to 20 steps a second, a lookup only after the cursor rests
  `stick_lookup_ms` (200 ms), with a dead zone (`stick_dead_zone`, its default from §17) [cited: Rubi `docs/guide.md`
  controls table, 580-603]. L or R pressed alone scrolls a long definition.
- **Buttons.** Enter (the system's confirm button: ○ on Japanese systems, × elsewhere, from the system's button
  setting, read at each open) saves the card with mining on. Cancel starts read-a-box-once. □ draws the dialogue
  region; holding □ for 1 s restores the full screen. △ cycles the text's source (§5.7); holding △ for 1 s reads the
  whole screen once.
- **Drawing a box without touch** (□'s region and Cancel's box): the d-pad moves a cursor one pixel a press, with an
  accelerating repeat so that crossing 480 px takes about 2 s [target]; the nub moves it faster; Enter sets each
  corner and Cancel takes one back (Cancel with no corner set returns to the overlay); a box under 16 × 16 pixels
  (Rubi's 32 × 32 of 960 × 544) is refused in red [cited: Rubi `docs/guide.md:296-301`, `428-441`].
- **At game start:** hold L to start the game without Rubi (logged); hold L + R to reset `boot.txt` (logged): L + R
  wins over L, and the start after a reset is a normal one, whose first open says the record was reset. START and
  SELECT cannot be used: ARK-4 reads them at boot to disable plugins or its settings [cited: ARK-4
  `exitgame.c:283-293`].

## 8. Dictionary and readings

**Lookups.** Rubi's `.vjdict` files on the Memory Stick (`dict/` in the data directory), read through Rubi's
`core/local_dict.c`: a term hashes to a 4 KiB index bucket in the file, a key filter in the file answers most
deinflection candidates that are not words without an index read, four shared 4 KiB page buffers, one 64 KiB arena a
lookup, scratch ≤ 48 KiB, at most 32 code points and 128 deinflection candidates [cited: Rubi
`docs/local-dictionaries.md` "Memory and lookup behavior"]. No index is loaded into RAM and nothing is unzipped. The
default files are Rubi's: `local_dictionaries = plaintext.vjdict,vndb-names.vjdict`, with `names_first = auto`
[cited: Rubi `docs/config.example.ini:10`]: Bee's Ultimate Dictionary as Rubi ships it (157,298,688 B with its key
filter [cited: `docs/plaintext-dictionaries.json`]) and VNDB Names (30,709 entries for 12,151 characters of 1,202 PSP
and Vita VNs, 10,358,784 B [cited: Rubi `docs/guide.md:914-916`, `docs/vndb-names.json`]), about 168 MB on the Memory
Stick [computed]. Without the names dictionary a kana name looks up as a word.

hoshidicts was considered: its readers memory-map `blobs.bin` and `hash.table` and keep Bloom filters resident, with
a 32 MiB page cache by default [cited: hoshidicts README], which does not fit the `extra` pool. Rubi's format was
made for exactly this budget.

**Lookup speed** is unmeasured on a PSP. A lookup reads 2-20 pages [estimate from Rubi's host counts]; at 1-3 ms a
random 4 KiB Memory Stick read that is 2-60 ms [estimate]. Rubi's console lookups take 35-112 ms a cursor step,
median 56 ms [cited: Rubi `docs/guide.md:584-585`]; the PSP's target is ≤ 150 ms a step [target].

**Readings over the text** (new on the PSP; the owner asked for furigana). Rubi's `vjo_sentence_rubies`
(`core/sentence_reading.c`), unchanged: the readings of `text[from, to)` as byte offsets into the shown text, with
Rubi's rules, in its 196,608 B scratch (§3.3) [cited: Rubi `core/sentence_reading.h:93-100`]. (Not
`vjo_sentence_furigana`, the card field built on it: that one joins the sentence and returns Anki's HTML.) The overlay
calls it one range at a time: a sentence cut at 。！？」 or a row from `core/linebreak.c`, where no word crosses. Each
finished range is kept with the page's remembered text (§5.7), so a reopen draws it at once; a cursor move or Enter
stops only the current range, which is restarted afterwards, as Rubi gives user lookups priority over prepared work
[cited: Rubi `docs/local-dictionaries.md:344-349`]. A host test checks that range-by-range readings equal whole-text
readings on Rubi's 3,000 test lines, or reports how many differ.

Rubi's rules leave out any reading they cannot be sure of: on 3,000 held-out lines, wrong for 1.9 and missing for 174 of
1,000 kanji tokens [cited: Rubi `docs/anki.md:221-224`], so about one kanji word in six has no reading, by design; the
user guide says why. A page of 70-90 characters takes about 40-50 lookups and 250-300 page reads, 0.25-0.9 s of reads
[estimate from Rubi's host counts, `docs/anki.md:229-231`], drawn range by range as they arrive. `furigana = off` turns
them off.

## 9. Anki queue (ADR-0007)

Cards are Rubi for Vita's queue records, version 4, written by Rubi's own `core/anki_queue.c` and `core/anki.c`:
`<id>.json` (≤ 32 KiB) and `<id>.jpg` in `anki_queue/` in the data directory, the JPEG first, each through a temp
file, flush, rename and directory sync [cited: Rubi `docs/anki.md` "The queue on the memory card"].

- **The record** is written as Rubi's `card_facts` writes it: `"platform": "psp"` (as Rubi writes for Adrenaline
  games), `"title_id"` (the disc ID), `"game"` (the `PARAM.SFO` title), `"misc"` = `Game (YYYY-MM-DD HH:MM)` in local
  time with no date on a clock error, `"time"` in UTC seconds cut to the minute, `"sentence_furigana"` equal to the
  sentence (the exporter computes readings only then), and `"ocr_engine": "vocr"` with the model for OCR text, or
  `"hook"` with `"ocr_model": null` for hook text [cited: Rubi `core/anki.c:256-283`, `shell/anki.c:249-264`,
  `settings/anki_export.c:1375-1377`]. Rubi's decoder reads none of `game`, `title_id`, `platform`, `ocr_engine`,
  `ocr_model`, and the exporter reads only `game` (for the tag), so these records are accepted as they are; Rubi's
  Look up page already writes `"hook"` [cited: Rubi `core/anki_queue.c:196-256`, `settings/anki_export.c:207-217`,
  `settings/lookup.c:236-242`]. A card's ID is its record's SHA-256, so each field must be written exactly so.
- **The screenshot** is the frame backup (the game's frame without the overlay), encoded with Rubi's `core/jpegsw.c`
  at 480 × 272.
- **Statuses and checks** are Rubi's: `Saving card…`, `Saved for Anki`, `Already queued`, `Already exported (in an
  .apkg)`, `Card not saved: …`, with both IDs (with and without a picture) and `exported/` checked [cited: Rubi
  `shell/anki.c:471-531`, `docs/anki.md:63-71`, `525`].
- **Mining is on by default** (`anki_mining = on`; Rubi's default is off): the owner asked for mining, and there is no
  app on the PSP to turn it on. The queue line is always shown, so a stray Enter is visible.

**Export**, both producing Rubi's Lapis notes (the device never builds a package: Lapis alone is 62,800 B of code
[measured: psp-gcc `-Os`]):

1. **On a Vita**: copy `anki_queue/` into the Vita's `ux0:data/VitaJPOverlay/anki_queue/`, export in the Rubi app,
   then move the PSP's copies into its own `anki_queue/exported/` (re-imports are harmless: notes keep their GUIDs
   [cited: Rubi `docs/anki.md:240-250`]).
2. **On a PC**: `rubi_export`, Rubi's exporter (`settings/anki_export.c`, `core/apkg.c`, `core/zipw.c`,
   `core/lapis.c`) with a POSIX platform layer. That layer is a Rubi for Vita pull request (ADR-0006): the exporter is
   Vita code today (`sceIoPwrite`, `sceIoSync`, the `ux0:` queue path) [cited: review-rubi-psp-ux §8]. Run on the
   Memory Stick's `anki_queue/` over USB, it moves the exported cards into that same `exported/`, so the PSP's queue
   empties. Its options are the Rubi app's choices with Rubi's defaults (`--card-type word --game-tag on --readings on
   --dict DIR --duplicates tag -o FILE`); it keeps `anki_words.bin` beside the queue. Prebuilt for Linux and Windows
   with each release; macOS from source.

## 10. Settings

`config.ini` in the data directory holds Rubi for Vita's keys, with Rubi's names, meanings and defaults, and a few PSP
keys under a `[psp]` section. The file is split before Rubi's parser sees it: the `[psp]` section goes to
`core/psp_config.c`, the rest to Rubi's `vjo_config_parse` (`core/config.c`, in the UI module), so no PSP key is
flagged as unknown. After `vjo_config_defaults`, `local_dictionary_dir` and `ocr_model_dir` are set from the data
directory, and a `ux0:` path in the file (a Vita `config.ini` copied over) is warned about and replaced. Rubi keys that
mean nothing on a PSP get "not used on a PSP": the list is generated from `core/config.c`'s table at build time, so it
covers every key the PSP ignores (`vocr_tier`, `ocr_lm`, `subtitle_button`, `font_size_ja`, `font_size_en` among them;
the PSP's size key is `[psp] font_px_ja`). A host test checks that the resident module's reader and Rubi's parser
read the same `toggle_button`, `text_source` and `log_file` from the same files (case, spaces, comments, a BOM, CRLF). Unknown keys and bad values fall back to the default and are listed in red after the entry, as in Rubi [cited:
Rubi `docs/guide.md:722-726`].

The resident module reads only its keys (`toggle_button`, `text_source`, `code_hooks`, `games_off`, `log_level`,
`log_file`) with a small reader in `core/psp_config.c` and a bounded line buffer; Rubi's parser (13,762 B of text,
needing `vjo_local_names_valid`, `vjo_line_finder_names` and `vsnprintf`, and a 1,364 B `VjoConfig` [measured: review
round 2, psp-gcc `-Os`]) runs only in the UI module.

```ini
; Rubi for Vita's keys (core/config.c): Rubi's defaults unless noted
toggle_button = l+r
text_source = auto              ; auto (§5.7), hooks, ocr
local_dictionaries = plaintext.vjdict,vndb-names.vjdict
names_first = auto
highlight_mode = word           ; word or character
japanese_only_selection = off
stick_lookup_ms = 200
frequency_badge = on
non_japanese_filter = lines
anki_mining = on                ; PSP default (Rubi: off), §9
anki_screenshot = on            ; off saves about 24 KB of Memory Stick a card
log_file = on

[psp]
font_px_ja = 16                 ; 12, 14 or 16 (pixels, not Rubi's points)
furigana = on
hook_check = on
code_hooks = off                ; Luna's tier A code hooks (§5.4)
ocr_model = VOCR6.2_S_w8.vocr
ocr_vfpu = off
ocr_clock = 333                 ; 333, or game
stick_dead_zone = 32            ; [estimate]; set from §17
games_off =                     ; disc IDs where Rubi stays off
log_level = normal              ; normal or debug
```

`region.ini` keeps each title's dialogue region. Per-game OFF is `games_off`, or the CFW's own per-title line (ARK-4:
an `off` line for the title ID after the `game` line [cited: ARK-4 `plugin.c:78-87`, `355-373`]). An in-overlay
settings page is a later phase.

## 11. Logging

`log.txt` in the data directory. When it is over 64 KiB at start, it is renamed to `log.old.txt` (replacing the older
one): one rename, before the game runs. The resident module keeps its lines in the 2 KiB log ring and appends them only
at start (before the game runs) and while the game is frozen. The UI module writes while open. Lines: the start line
(build, CFW and platform detected, model, title ID, the profile and its checks, every candidate partition's size and
free sizes), each open (source, the partition and tier used, free sizes, the ledger table), each close (timings:
load, freeze, OCR per line, lookups, readings, card save), and errors with their rc. The debug build (`log_level =
debug`) adds the memory probe lines into the ring every 10 s and writes the ring every 30 s: a write during play,
debug only, documented as such.

## 12. Crash safety and messages

**The boot record** (`boot.txt`): Rubi for Vita's `vjoboot1` line and decision (`vjo_boot_decide`), padded to a fixed
160 B and always overwritten in place (no truncation, no growth); Rubi's parser skips the padding and reads only the
first line [cited: Rubi `core/boot_guard.c:148-218`]. A second fixed-size line holds the session mark and a short note
code for the next working open. The PSP's stages, in Rubi's numbering:

| Stage | When | Written |
|---|---|---|
| 1 started | first thing in `module_start`, before any hook, thread or allocation | at start |
| 2 hooks installed | text capture and display/controller hooks in place (from the start-module handler on CFW) | at start |
| 4 ok | the game exits cleanly, or the first overlay close, whichever comes first | in the reboot phase, or while frozen |

**The clean exit is marked in the firmware's reboot phase.** Every exit (the game's `sceKernelExitGame`, the HOME menu,
ARK-4's exit chords, PRO's and ME's own paths) ends in LoadExec, which runs the reboot in its own thread with a 32 KiB
stack and calls every started kernel module's `module_reboot_phase` with phase 3, then 2, before it suspends the user
threads [cited: uOFW `src/kd/loadexec/loadexec.c:1012-1033`, `:1489-1506`; `modulemgr/rebootModule.c:128-152`; ARK-4
`core/systemctrl/src/sctrl.c:46-120`]. `rubi.prx` exports `module_reboot_phase` and, at phase 3, writes `ok`,
`open=0` and any note in place: one write as the game ends, no module-manager call (the module manager's lock is held
there [cited: uOFW `rebootModule.c:26`]). At phase 3 it also stops RubiMain and RubiUi from starting file or module
calls, and lets an in-flight card or `history.csv` write finish (at most 1 s) before returning: Rubi's threads are
kernel threads, which the suspend of user threads that follows presumably does not stop [inference], and phases 2
and 1 shut the drivers down. That PRO's and ME's exits also pass through LoadExec is an inference until §17 item 7
sees it. No syscall or SystemControl hook is needed for it. PPSSPP runs no reboot phases
[inference], so its lane takes `ok` from the first close; the logic is host-tested; §17 item 7 checks the write lands.

**Power-offs are not crashes.** Switching the PSP off in a game, a flat battery while suspended, or a game that hangs on
its own ends a session without `ok`. So that two of those in a row cannot turn Rubi off in every game, a previous
session that reached stage 2 with `open=0` (Rubi's hooks were in and its overlay closed) has its count adjusted after
`vjo_boot_decide` (`next.failures = prev.failures`: Rubi's decision gives an incomplete normal start at least 1 [cited:
Rubi `core/boot_guard.c:42`]): it costs one safe start, and only crashes before stage 2 or with the overlay open can
make safe mode sticky (host-tested: power-off then power-off; power-off then a crash at start). The cost: a hook bug that crashes during play alternates normal and safe starts instead of sticking;
the log says so each time. (This trade-off is the owner's to change.) The resident module also writes `ok` from its
power-event handler when a power-off is requested, if §17 item 7 shows the Memory Stick can still be written then.

The decision, as in Rubi: after a normal start that did not reach `ok`, the next start is **safe**: it installs
nothing, writes its record complete (`inert = 1`) and returns 1, so it is unloaded at once. After a safe start, the
next is normal again unless two counted failures came in a row, which keeps every start safe until the record is
reset: hold L + R while the game starts, or delete `boot.txt` (ARK-4's recovery menu has a file browser). `INSTALL.md` also says: "Quit the game from the HOME
menu before you turn the PSP off; otherwise the next game starts once without Rubi." In sticky
safe mode L + R does nothing at all, so `INSTALL.md`'s troubleshooting starts with "L + R does nothing: hold L + R while
starting the game (this resets Rubi's start record), then see `log.txt` and `boot.txt`", and the first open after a
reset says the record was reset.

**The session mark**: `open=1` is written after the freeze and `open=0` before the release, both while the game is
frozen (and in the reboot phase). A start that finds `open=1` (the console crashed with the overlay open) disables the
overlay for that session; text capture stays on, and L and R pass straight through.

**The watchdog** releases the game when the UI stops (§6.1).

**Inert starts**: homebrew (`sceKernelInitApitype()` is 0x141 or 0x152, the test ARK-4 uses for its `homebrew`
runlevel [cited: ARK-4 `plugin.c:146-153`]; pspsdk's `mksfoex` gives every homebrew a default `DISC_ID`, so the disc ID
alone does not tell; PPSSPP 1.20.4 lacks `sceKernelInitApitype` [cited: review-rubi-psp-ux round 3], so the PPSSPP
path, detected first, decides by the disc folder and `UMD_DATA.BIN` and fakevn is not taken for homebrew), no disc ID, a PSP-1000 (no P9/P11), a Vita (ARK-4's exec mode; Adrenaline's shared struct), a disc
ID in `games_off`, `L` held: Rubi installs nothing and logs one line.

**Messages** (ADR-0012). The resident module never draws. The UI module draws every message, with the font files or, when
that is missing, its built-in ASCII font. A failure that leaves nothing to draw with is noted in `boot.txt` (`note=`)
and said once at the next open that works:

| Cause | What the user sees |
|---|---|
| not enough memory for the full overlay | `OCR off: not enough memory (P9: 2,900 KiB free, 3,379 KiB needed)` in the status line (no-OCR tier) |
| not enough for the no-OCR overlay | the message-only tier: an opaque band over the frozen frame for 2 s, its 16 rows saved first (30,720 B at 8888, in the tier's 32 KiB band buffer) and restored: `Rubi: not enough memory to open (P9: 1,800 KiB free, 2,754 KiB needed)` |
| not enough even for that | nothing now; at the next open that works: `Last L + R: not enough memory (log.txt)` |
| the record was reset (L + R held at start) | first open: `Rubi's start record was reset` |
| the game did not reach a frame in 0.5 s | nothing now; next open: `Last L + R: the game did not reach a frame within 0.5 s (loading?)` |
| the watchdog closed the overlay | the overlay is off for the session; next session's first open: `Last time the overlay stopped responding and was closed (log.txt)` |
| a safe start | no Rubi in that session; next session's first open: `Rubi was off last time: the game before it did not end through Quit (the PSP was turned off, or the game stopped). It is on again.` |
| `open=1` found | the overlay is off this session; next session's first open says why |
| `config.ini` problems | in red after the entry at each open, in Rubi's wording: `config.ini: unknown setting 'hotkey'` (Rubi numbers only lines without `=` [cited: Rubi `core/config.c:655`, `shell/overlay.cpp:616`, `docs/guide.md:725-726`]; the `[psp]` reader uses the same wording) |
| a font file missing or damaged | built-in font: `Font file missing: SEPLUGINS/rubi/rubi_ja16.rfnt` |
| no dictionary | `No dictionary: copy plaintext.vjdict to dict/` (the text still shows) |
| model missing or wrong | `OCR off: models/VOCR6.2_S_w8.vocr is missing or damaged` |
| `hooks.bin` missing | `Hooks off: hooks.bin is missing` (OCR still works) |
| the profile's signature did not match | △'s source line: `OCR: this title's hook does not match this version (log.txt)` |
| `rubi.prx` and `rubi_ui.prx` from different builds | `Reinstall Rubi: rubi.prx and rubi_ui.prx are from different builds` |
| a card that cannot be written | Rubi's status, the overlay stays open: `Card not saved: cannot write …anki_queue (space?)` |
| the Memory Stick removed while open | drawn for 2 s, then the overlay closes: `Memory Stick removed: the overlay was closed` |

**Recovery** if a start still crashes: hold L while the game starts, hold START (ARK-4: no plugins at all), or turn
the line off in `PLUGINS.TXT`.

## 13. What is shared with Rubi for Vita and vita-vn-ocr (ADR-0006)

Both are public repositories of the same owner, added as pinned, shallow git submodules (`third_party/Rubi_for_vita`,
`third_party/vita-vn-ocr`). The PSP build compiles their files from there and never edits them; a change one of them
needs is a pull request there, then a submodule bump here.

| Shared, compiled from the submodule | PSP-specific, in this repo |
|---|---|
| Rubi `core/`: `utf`, `textnorm`, `linebreak`, `text_rows`, `textjoin`, `styled`, `entries`, `word_key`, `pitch`, `furigana`, `sentence_reading`, `local_dict` and its tables, `anki`, `anki_queue`, `json`, `jpegsw`, `arena`, `config`, `boot_guard` (the decision), `hook_text`, `hook_re`, `history_lines`; `kernel/triggers.c` | `plugin/` (resident): start, boot record I/O, catalogue reader, static buffers, MIPS checks and trampolines, mailbox, display/controller hooks, preflight, UI loader, `mem.c` |
| Rubi `third_party/LunaTranslator` (the PSP table), `tools/gen_luna_psp.py`'s parsing | `core/`: ledger, freeze state machine, ring, catalogue, filters, PSP config keys |
| vita-vn-ocr `runtime/` (`vocr.c`, `vocr_lines.c`, `vocr_lines_refine.c`) and `psp/scripts/` (the pinned pspdev and PPSSPP builds) | `ui/`: renderer, font reader, layout, navigation, screens, OCR and card glue, `mem.c` |
| Rubi `settings/anki_export.c`, `core/apkg.c`, `core/zipw.c`, `core/lapis.c` (the host exporter, after the POSIX-layer PR) | `compat/`: the headers Rubi's core expects (`psp2common/types.h`), PSP file I/O for `local_dict` |
| | `tools/`, `fakevn/`, `host/`, `tests/ppsspp/` |

Some of Rubi's core headers include Vita SDK headers through `config.h` → `vjo_api.h` (`psp2common/types.h`)
[measured: psp-gcc fails without a shim]; the dictionary helper decides whether `compat/` or a Rubi PR is cleaner.

## 14. Build, gate, CI and tests (ADR-0009)

- **Toolchain:** pspdev v20261001 (psp-gcc 15.2.0, pspsdk 6f15c15), sha256-pinned, and PPSSPPHeadless 1.20.4, both
  through vita-vn-ocr's scripts (`tools/env.sh`). Kernel modules are built with `USE_KERNEL_LIBC = 1` and
  `USE_KERNEL_LIBS = 1` (no newlib), against pspsdk's kernel stubs, whose old NIDs the CFW's resolver maps (§2).
- **Host tests** (`host/`, CMake + ctest, gcc and clang, ASan/UBSan): ledger, boot decision, config, catalogue, MIPS
  checks and trampoline encoder, mailbox reader, ring, decoders and filters, the freeze state machine (slow UI, dead
  UI, release then a late finish), the preflight (ARK normal, ARK high memory with the ISO cache, PSP-1000 with
  missing partitions, PPSSPP), the chord window, the renderer (golden checksums per pixel format), font reader,
  layout and navigation, the card record (decoded by Rubi's own decoder), the exporter.
- **PSP build gates:** both modules build without warnings; load peaks ≤ the ledger's declared sizes; imports only
  from allowed kernel libraries (no newlib, no user-mode libraries); no stack frame over its limit and no dynamic
  frame; call chains from `-fcallgraph-info=su` (vita-vn-ocr's `psp/stack.py`) within the declared stacks, with a
  firmware allowance of 2 KiB [estimate] for every chain that calls the kernel's file or module functions, and hook
  frames ≤ 256 B.
- **PPSSPP-headless tests** (`tests/ppsspp/`): a temporary `HOME` with `PSP/PLUGINS/rubi/` and fakevn's disc folder;
  the test reads `log.txt`, `boot.txt`, `selftest.txt` and the overlay frames the self-test build writes. The
  self-test build (`RUBI_SELFTEST=1`, never released) reads a script of button states with frame numbers from
  `selftest.ini`, so a test can open the overlay, move the cursor, save a card and close.
- **How the display and controller hooks are installed:** on CFW with `sctrlHENFindFunction` +
  `sctrlHENPatchSyscall`; under PPSSPP, which has no SystemControl, by patching the game module's import stubs, which
  also mask the buttons there (PPSSPP lacks `sceCtrlSetButtonIntercept` and `sceKernelIsIntrContext` [measured: review
  round 2, `ctxprobe`]). The
  PPSSPP path jumps from user code into kernel memory, which works only because PPSSPP has no memory protection; it
  is chosen only when the start detects PPSSPP (no `argp` and `sceKernelQueryMemoryPartitionInfo(1)` failing; on a
  PSP it always succeeds) and never runs on a PSP. Both paths call the same shared state machine.
- **`fakevn`**: a homebrew EBOOT in this repo, a disc folder with the ID `FAKE00001`, that shows Japanese pages:
  it keeps the shown page in a static buffer and passes each line to a text function in `a0`, so the catalogue's
  `FAKE00001` profiles exercise both capture paths. OCR on it checks parity with the host runtime, never accuracy.
- **The gate** (`tools/gate.sh`): submodules, host, psp, ledger, ppsspp and package lanes (the package lane: both
  release zips with small stand-in assets, checked file by file and booted in PPSSPP, `docs/testing.md`);
  `GATE: PASS` or `FAIL`. It is the
  merge gate (GitHub Actions do not run on this private repository [cited: fleet rules 2026-10-13 08:35Z]);
  `.github/workflows/ci.yml` runs the same lanes for when they do.
- **What PPSSPP cannot show** (each has a hardware check in §17): the CFW paths (the start-module handler,
  `sctrlHENPatchSyscall`, the reboot phase), the missing-partition crash and P8/P10 aliasing the game's memory, P9 and
  P11 and module placement (`mpidtext`, `stackMpid` are ignored), `sceKernelQueryMemoryPartitionInfo`, caches (the
  framebuffer's and the trampolines'), display calls in interrupt context and `sceKernelIsIntrContext`, firmware stack
  frames and the 4 KiB start stack (and `sceKernelGetThreadStackFreeSize`), `sceCtrlSetButtonIntercept` and ARK-4's
  controller hooks, boot keys and exit chords, the reboot phase, HOME, suspend and Pause Game, real speed (CPU, Memory
  Stick, VFPU denormals), and real games unless the owner's copies are available locally. Every PPSSPP P1 figure is
  bench only. fakevn sets one of its frames with `PSP_DISPLAY_SETBUF_NEXTFRAME`, which PPSSPP models, so the freeze's
  vblank wait is tested.

## 15. Packaging, install and licences

The release zip holds `SEPLUGINS/rubi/` (`rubi.prx`, `rubi_ui.prx`, `config.ini`, `hooks.bin`, the `.rfnt` files,
`models/VOCR6.2_S_w8.vocr`, `dict/plaintext.vjdict` and `dict/vndb-names.vjdict` from the pinned Rubi for Vita release,
sha256-checked), `PSP/PLUGINS/rubi/plugin.ini` for PPSSPP (without `memory =`, which would change the game's P2),
`INSTALL.md`, the licences and attributions, and `SHA256SUMS`; a `-debug` variant adds the probe lines. It needs about
169 MB of Memory Stick, plus about 30 KB a card [computed; estimate], which `INSTALL.md` says.

- **ARK-4:** copy `SEPLUGINS/` to the Memory Stick root (`ef0:` on a PSP Go) and add `game, rubi/rubi.prx, on` to
  `SEPLUGINS/PLUGINS.TXT`: a path without a device is resolved against the file's own folder, so the same line works
  on `ms0:` and on a Go's `ef0:` [cited: ARK-4 `plugin.c:357-363`] (or a title ID instead of `game`; `game` also matches
  homebrew, where Rubi stays inert).
- **PRO / ME / LME:** add `ms0:/seplugins/rubi/rubi.prx 1` to `seplugins/game.txt` (`ef0:/seplugins/…` on a Go):
  PRO-C passes each line's path to the module loader as it is, so a relative path does not work there [cited: procfw
  ebc1108 `SystemControl/plugins.c`]; ME/LME are closed source and their guides give the same full path.
- **PPSSPP:** extract the whole zip into PPSSPP's memory stick folder: its `PSP/PLUGINS/rubi/plugin.ini` names
  `../../../SEPLUGINS/rubi/rubi.prx`, which PPSSPP resolves from `PSP/PLUGINS/rubi/`, so one copy of the files serves
  both [measured: PPSSPPHeadless 1.20.4, `tests/ppsspp/run.py --zip`].

The data directory is the directory of `rubi.prx`, from the path the CFW passes to `module_start`; without one
(PPSSPP) it is the first of `ms0:/PSP/PLUGINS/rubi/`, `ms0:/SEPLUGINS/rubi/`, `ef0:/SEPLUGINS/rubi/` that holds
`config.ini`.

**Licences** (ADR-0010): this repository is GPL-3.0-or-later; release binaries combine it with Rubi for Vita's
EUPL-1.2 code and are distributed under **GPL-3.0-only** (EUPL-1.2's Appendix lists GPL v3, not "or later" [cited:
Rubi `LICENSE:128-131`]). The zip ships the GPL-3.0 and EUPL-1.2 texts and Rubi's notices, vita-vn-ocr's model
attributions (CC BY 4.0 for the dataset, CC BY-SA 4.0 for the vocabularies [cited: vita-vn-ocr `README.md:296-298`]),
the fonts' licences, JMdict's and the dictionary bundle's, and VNDB's (ODbL 1.0 / DbCL 1.0 [cited: Rubi
`docs/guide.md:933-934`]).

## 16. Phases

- **Phase 0 (lead):** this design, the repository, `AGENTS.md`, the gate, the ledger and its checker, the skeleton
  resident module (boot record, log, memory probe lines), `fakevn` and the PPSSPP harness.
- **Phase 1 (helpers, at most five at once), one pull request each, with tests and an independent audit:**
  1. `release`: the memory probe build, packaging, `INSTALL.md`, `SHA256SUMS` (§15, §17).
  2. `hooks`: catalogue, the farm titles' static buffers with relocation and the KID filter, Luna's tier A code
     hooks (off by default), MIPS checks, trampolines and mailbox, decoders and filters, the ring.
  3. `display`: display and controller hooks (CFW and PPSSPP paths), the freeze state machine and watchdog, the chord
     window, masking, HOME and suspend, the UI module's loading and its `RubiHost`/`RubiUi` table, frame backup and
     uncached drawing, the CPU clock, the reboot phase's `ok`, the self-test input script.
  4. `overlay`: renderer, fonts and their generator, the built-in ASCII font, layout with readings, Rubi's entry, the
     status line and footer, navigation, box drawing, messages.
  5. `dict`: Rubi's lookups and readings on the PSP (compat headers, file I/O), with both dictionaries.
  6. `ocr`: VOCR6.2 Small on the frozen frame, PPSSPP parity with the host runtime, region drawing.
  7. `anki`: the card writer and JPEG; `rubi_export` (the Rubi PR for its POSIX layer, prebuilt binaries).
  8. `settings`: `config.ini` through Rubi's `core/config.c`, `region.ini`, the boot and session records, the log,
     `history.csv` and earlier lines.
- **Phase 2 (lead):** integration, the first usable build, a pre-release, the hardware test issue.
- **Phase 3:** Luna's code hooks on by default (after a hardware run), tiers B1/B2/C, the `sceFont` hook, reading
  statistics, the settings page, the suggested box, the Normal OCR model if memory and speed allow.

**The first usable build** is accepted when, in PPSSPP with fakevn and the self-test script: (1) the `FAKE00001`
static-buffer profile captures every page; (2) the overlay opens on the right page, with its readings; (3) Right
steps through it with Rubi's entry at each step (a fixture dictionary); (4) a card saves, decodes with Rubi's decoder
and exports to an `.apkg` that `sqlite3` and `zipfile` open; (5) OCR of fakevn's frame equals the host runtime's text
and logits; (6) the `extra` pool reads 0 after close and fakevn runs to its end; and, on the host, each farm title's
filter turns the farm's recorded raw lines into its approved text (checked locally on the private farm data; the PR
reports the agreement). Where the farm's copies of those titles are on the fleet box, each is also booted in
PPSSPPHeadless with the plugin to its first dialogue page, reporting the signature check, Sharin's relocation and the
first captured line, with no game data committed. The farm titles themselves are tested on the owner's PSP (§17).

## 17. Measurements and targets for the hardware test

The first test request (the memory probe build, then the first usable build) asks for the items below; the probe
build's steps are `docs/test-requests/release-probe.md`, its code `plugin/debug/dprobe.c`:

1. Every existing partition's size and free and largest block (only those `sceKernelQueryMemoryPartitionInfo`
   reports) at game start, at each open and every 10 s, in at least two games (one ISO or UMD, one PSN), on ARK-4 and
   if possible PRO/ME, with and without other plugins and with ARK's ISO cache on and off.
2. Whether `sceKernelLoadModule` loads a kernel PRX into P9, P11 and P8 with `mpidtext`/`mpiddata`, and whether a
   thread stack goes there with `stackMpid`.
3. P1's free size around an open and a close (the firmware objects row), and stack use (painted stacks).
4. The resident module's start, and whether any game notices the 4 KiB `game` block (code hooks on).
5. Timings against these targets: open to text for a hook title ≤ 1 s; for an OCR title, open to the first line ≤ 2 s
   and to the whole box at the 90th percentile ≤ 4.4 s [targets; the second is the design's own estimate]; a lookup
   per cursor step ≤ 150 ms [target]; a card save ≤ 1 s [target]; OCR per line, scalar and (with its host check) VFPU;
   the clock OCR ran at; whether an ISO game hitches during the UI module's load before the freeze.
6. Whether the farm profiles' signatures match the owner's copies (the log says per title), and whether their text is
   right; which disc ID a PSN package gives (`PARAM.SFO`, `UMD_DATA.BIN`, `sceKernelGetGameInfo`).
7. First, whether the power event can still write to the Memory Stick (if it can, a power-off the handler saw counts
   as complete). Then: HOME → Quit with the overlay open, ARK-4's exit chords, Pause Game on the Go, a suspend with the overlay open, a
   power-off from a game, removing the Memory Stick while open: what happens, and what `boot.txt` says after (does the
   reboot phase's `ok` write land; can the power event still write); whether any game draws with the GE while frozen.
8. What the game's audio does while the overlay is open (continues, stops, loops), and the L-to-R gap of the chord
   (for the 300 ms window).
9. Whether the display can show a framebuffer in P9 (for ADR-0002's alternative).
10. The nub's resting values (for `stick_dead_zone`).

## 18. Sources

- bee-san/Rubi_for_vita 675272cf: `AGENTS.md`, `docs/` (memory-ledger, boot-safety, anki, local-dictionaries, guide,
  line-history, conjugation-display), `core/`, `kernel/triggers.c`, `shell/`, `settings/`, `tools/gen_luna_psp.py`,
  PR #318 (draft, `core/psp_text.c` at d0634fe).
- bee-san/vita-vn-ocr d408fe3: `runtime/`, `psp/README.md`, `psp/fl10_profile.py`, `psp/scripts/`, `docs/vocr6-psp.md`.
- Fleet reports: `reports/hooks-psp.md`, `reports/hooks-psp-probe.md`, `reports/audit-adrenaline-probe*.md`,
  `rubi-psp-hooks.notes.md`; this design's reviews, `reports/review-rubi-psp-mem.md` and `reports/review-rubi-psp-ux.md`.
- uOFW (`src/kd/sysmem`, `modulemgr`, `ctrl`, `ge`, `threadman`), ARK-4 7c03c37 (`core/compat/psp`, `core/systemctrl`,
  `core/inferno`, `common/include`), PPSSPP 1.20.4 (`Core/HLE`, `headless/`).
- Measurements: `smoke/` (a kernel PRX in PPSSPP), `smoke/memprobe` (partitions), `prof-s/` (the VOCR6.2 Small
  profile), psp-gcc object sizes, the skeleton's PPSSPP tests (PR #2).

## Changes after revision 3 (the reviews' round 3, MINOR and NIT)

| Finding | Where |
|---|---|
| mem F25 (after a release) | §6.1 (RubiMain at 0x76; note kept in RAM), §7 (the hook restores the intercept) |
| mem N16 (resident bss, UI config) | §3.3 |
| mem N17 (power-off rule) | §12 (an adjustment after the decision) |
| mem N18 (reboot phase) | §12 |
| mem N19 (ADR-0002 mirror) | ADR-0002 |
| mem N20 (fixed waits) | §6.6 |
| ux 32 (`toggle_button` values) | §7 |
| ux 33 (power-off message) | §12, §17 item 7 |
| ux 34 (NITs) | §12, §10, §6.6, §5.8, §3.3, §7, §17, ADR-0003, ADR-0012 |

## Changes in revision 3

| Finding (round 2) | Where fixed |
|---|---|
| mem F18 (watchdog priority, looping UI) | §6.1 (the watchdog in RubiMain at 0x2F; RubiUi dropped to 0x77 at a release), §4 |
| mem F19, N11 (interrupt context while frozen; refused waits) | §6.1 steps 3-4 |
| mem F20 (NEXTFRAME) | §6.1 step 4 (one vblank before reading the frame), §14 (fakevn uses NEXTFRAME) |
| mem F21 (PPSSPP lacks two calls) | §6.1 step 3, §7, §14 |
| mem F22 (power-offs sticky) | §12 (a session that reached stage 2 with the overlay closed keeps `failures`; the power event) |
| mem F23 (clean exit) | §12 (`module_reboot_phase`, phase 3), §6.6, §17 item 7 |
| mem F24 (config parser in the resident module) | §10 (`core/psp_config.c` for the resident module's keys) |
| mem N7-N10, N12-N15 | §3.4, §6.2, §7, §6.1, §6.6, §3.5, In plain words |
| ux 10 (reopen of a hooked page) | §5.7 (a trusted line at every open; OCR reuses unchanged lines) |
| ux 11 (OCR titles' earlier lines) | §5.8 |
| ux 18 (farm titles in PPSSPP) | §16 |
| ux 21 (readings by range) | §8 (`vjo_sentence_rubies`) |
| ux 22 (config parser) | §10 (`[psp]` section split off; Rubi's key names and values; data-directory paths) |
| ux 23 (Japanese in definitions) | §6.3 |
| ux 24 (more than four rows, status row) | §6.4 |
| ux 25 (buttons during the load) | §6.1 step 1, §7 |
| ux 26 (chord rules, ARK-4's exit chords) | §7, §6.6 |
| ux 27 (homebrew) | §12 (apitype) |
| ux 28 (silent states) | §12, §7 |
| ux 29 (PSP Go install line) | §15 |
| ux 30 (card write failure) | §6.6, §12 |
| ux 31 (NITs) | §12 (opaque band), §6.4, §6.3 (one file per size), §17 item 5, §5.2, §7, §5.7, §15 |

## Changes in revision 2

| Finding | Where fixed |
|---|---|
| mem F1 (free-size calls crash on a missing partition) | §2, §3.4 step 1, §17 item 1; the skeleton's probe is fixed in PR #2 |
| mem F2 (validate candidates; PPSSPP's P8/P10 are P2) | §3.4, §14 (detection) |
| mem F3, F4 (freeze entry, watchdog abort) | §6.1 |
| mem F5 (framebuffer caches and checks) | §6.1 step 4, §6.2 |
| mem F6, F12 (trampoline caches, site rules, mailbox) | §5.4 |
| mem F7, ux 6, ux 7 (boot record, writes, reset chord) | §12, §7 (at game start) |
| mem F8, ux 6 (HOME, suspend, Pause Game, stick errors) | §6.6 |
| mem F9, F11 (stacks, firmware costs, load peak) | §3.3, §14 |
| mem F10 (PPSSPP blind spots, its hook path) | §14 |
| mem F13, ux 4 (input) | §7 |
| mem F14 (priorities, clock) | §4 |
| mem F15, ux 5 (messages) | §12, ADR-0012 |
| mem F16 (Memory Stick writes) | §11, §12 |
| mem F17 (licences) | §15, ADR-0010 |
| ux 1 (readings are new; budget) | §1, §3.3, §8 |
| ux 2 (names dictionary, Rubi's popup) | §6.4, §8 |
| ux 3, ux 15 (font sizes, readings layout, coverage) | §6.3, §6.4, ADR-0005 |
| ux 8, ux 17 (export, record details) | §9, ADR-0007 |
| ux 9 (farm titles, relocation, KID) | §5.2, §5.3 |
| ux 10 (text source rules, △) | §5.7 |
| ux 11 (earlier lines) | §5.8 |
| ux 12, ux 16 (OCR differences, latency, progress) | §1, §5.6, §6.2, §17 item 5 |
| ux 13 (controls) | §7 |
| ux 14 (settings) | §10 |
| ux 18 (acceptance criteria; static first) | §5.3, §5.4, §16 |
| ux 19, ux 20, mem NITs | §2, §8, §1 |
