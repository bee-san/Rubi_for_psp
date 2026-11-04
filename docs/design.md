# Rubi for PSP: design

Status: proposed (2026-11-04). Owner's request (2026-11-03): Rubi for the PSP, "assume the psp we use has
64mb of ram". The short decision records are in [docs/adr/](adr/). Every number below is marked:
**[measured: where]**, **[cited: source]**, or **[estimate]**. PPSSPP figures are emulator figures, not
hardware figures. Nothing here has run on a PSP yet.

## In plain words

- **What it is.** A CFW plugin (`rubi.prx`) that reads a PSP game's Japanese text and shows Rubi's overlay
  on top of the game: the text with furigana, the dictionary entry of the word under the cursor, d-pad and
  analog navigation, and Enter to save an Anki card to the same offline queue Rubi for Vita uses.
- **Memory first.** The game keeps its 24 MiB untouched (one 4 KiB page at most, only for games whose
  hook needs code). The permanent part of Rubi is a small kernel module, about 40-60 KiB of the kernel
  partition [estimate]. Everything heavy (the overlay code, the font, the dictionary buffers, OCR) is a
  second module and its buffers, about 2.4 MiB at most [estimate from measured parts], taken from the
  64 MB models' extra RAM only while the overlay is open, and given back when it closes.
- **Never slow the game.** While the overlay is closed, Rubi does almost nothing: it copies hooked text
  lines into a small ring and checks the buttons the game itself reads. It writes nothing to the Memory
  Stick during play. All heavy work happens while the game is frozen at a frame boundary with the overlay
  open.
- **Text: hooks first, OCR second.** For games in the hook catalogue, text comes from the game's memory:
  first the five titles whose text buffers were found and checked in PPSSPP (Memories Off 6, Memories Off
  ~Sorekara~, CHAOS;HEAD NOAH, Sharin no Kuni, Hayarigami), then code hooks ported from LunaTranslator's
  PSP table (415 entries, 354 title IDs [cited: reports/hooks-psp.md]). Any other game is read with OCR:
  vita-vn-ocr's VOCR6.2 Small model (819,792 B [measured: file]) on the frozen frame.
- **Same files as Rubi for Vita.** The dictionary is Rubi's `.vjdict` read straight from the Memory Stick
  through Rubi's own lookup code (an on-disk hash index, no index in RAM). Cards are Rubi's queue records
  (version 4), marked `"platform": "psp"`, so the Rubi tools export them as Lapis notes.
- **Testing.** Host tests, the PSP build with memory and import gates, and PPSSPP-headless runs of the
  plugin against a small fake VN (`fakevn`) run in the local gate and in CI. Hardware numbers come only
  from test requests the owner runs.

## 1. Goal, targets and non-goals

**Target.** PSP-2000, PSP-3000 and PSP Go (N1000): 64 MiB of RAM, Allegrex MIPS32 at up to 333 MHz with
FPU and VFPU [cited: vita-vn-ocr `psp/README.md`], 480 × 272 screen. Custom firmware with kernel plugin
loading: ARK-4 first (its `SEPLUGINS/PLUGINS.TXT`), then PRO-C and ME/LME (`seplugins/game.txt`).

**Parity with Rubi for Vita, where the hardware allows.**

| Rubi for Vita | Rubi for PSP v1 | Later |
|---|---|---|
| L + R opens and closes the overlay | the same | |
| text from hooks, else OCR of the dialogue region | the same (hook catalogue, VOCR6.2 Small) | Normal model if memory allows |
| furigana over the text, dictionary entry of the word | the same | |
| d-pad word/character navigation, Up/Down rows, left stick | the same; the analog nub is the left stick | |
| right stick scrolls a long definition | L / R alone scroll it (no right stick) | |
| Enter saves a card (queue + JPEG of the screen) | the same | |
| □ draws the dialogue region, hold □ restores full screen | the same | |
| Cancel then draw: read a box once | the same (OCR) | |
| △: source and reading statistics | source only | statistics (needs a line log, §5.8) |
| Up past the top row: earlier lines | the last lines the ring holds (§5.8) | the whole history file |
| the Rubi app (settings, install, Anki export) | `config.ini`; export with the Rubi app or `tools/rubi_export` (§9) | an in-overlay settings page |
| subtitle strip (Select + R) | not in v1 | maybe |
| touch lookups, rear-touch scan | none (no touch screen) | |

**Non-goals for v1.** PSP-1000 (32 MiB: no extra RAM; the plugin logs a line and stays inert there);
Adrenaline on the Vita (Rubi for Vita covers it; the plugin may still work there, untested); PS1 games;
network; a settings app on the XMB.

## 2. Platform facts this design rests on

| Fact | Source |
|---|---|
| Partition IDs: 1 kernel, 2 user, 3/4 other kernel, 5 VSH (volatile), 6 SC user, 7 ME user, 8 extScKernel, 9 extSc2Kernel, 10 extMeKernel, 11 extVshell, 12 ext kernel (an alias) | [cited: uOFW `src/kd/sysmem/partition.c:40-70`, `sysmem.c:216-320`] |
| Partitions 8-11 are created with attribute 12, which lets kernel modules be loaded into them (the module manager accepts a kernel module's `mpidtext` only for such a partition) | [cited: uOFW `sysmem.c:288-320`, `modulemgr/modulemgr.c` `_CheckKernelOnlyModulePartition`] |
| The game's user partition (P2) starts at 0x08800000: 24 MiB by default, up to 55 MiB in ARK-4's high-memory mode, which shrinks P9 to 0 and keeps P8 (1 MiB) and P11 (4 MiB) at the top of RAM; never on a PSP-1000 | [cited: ARK-4 7c03c37 `core/compat/psp/high_mem.c`, `common/include/ark.h` `MAX_HIGH_MEMSIZE 55`] |
| Outside high-memory mode, P9 can therefore span up to 27 MiB between the end of P2 (0x0A000000) and P8 (0x0BB00000) | [estimate: inference from `high_mem.c`; to measure, §17] |
| ARK-4's ISO driver (Inferno) caches 8 MiB (128 × 64 KiB) in P9 on 64 MB models, in P2 when high memory is forced | [cited: ARK-4 `core/compat/psp/syspatch.c:233-238`] |
| ARK-4 loads each `PLUGINS.TXT` line whose runlevel matches (`all`/`always`, `game`, `umd`, `homebrew`, `pops`, `vsh`, or a game ID) and starts it with its own path as `argp` | [cited: ARK-4 `core/systemctrl/src/plugin.c:94-210`] |
| CFW plugins patch a game before its code runs from SystemControl's start-module handler; display and controller calls are hooked with `sctrlHENFindFunction` + `sctrlHENPatchSyscall` | [cited: ARK-4 `common/include/systemctrl.h:400-500`; RemasteredControls, reports/hooks-psp.md §4] |
| PPSSPP 1.20.4 loads plugins from `ms0:/PSP/PLUGINS/<dir>/plugin.ini` after the game's module is loaded and before it runs; it has no SystemControl (no `sctrl*`) | [measured: our smoke PRX ran its `module_start` under PPSSPPHeadless 1.20.4 before the game; cited: PPSSPP `Core/HLE/Plugins.cpp`, reports/hooks-psp.md §4d] |
| PPSSPP's kernel-side allocator knows partitions 1-6, 8 and 10; 9, 11 and 12 fail with `SCE_KERNEL_ERROR_ILLEGAL_PARTITION` (0x800200d2); 8 and 10 are the user partition | [measured: `smoke/memprobe` under PPSSPPHeadless 1.20.4, below; cited: PPSSPP `Core/HLE/sceKernelMemory.cpp:870-890`] |
| Luna's PPSSPP addresses are guest addresses in the game's main module, which PPSSPP loads where a PSP does; a native site is `text_addr + (luna_addr - 0x08804000)` | [cited: reports/hooks-psp.md §3] |

**Free memory under PPSSPP** [measured: a kernel PRX in `PSP/PLUGINS/rubi/`, the fakevn EBOOT, at the
plugin's `module_start`, PPSSPPHeadless 1.20.4, 2026-11-04]:

| Partition | free (default) | free (`memory = 64` in `plugin.ini`) | 4 KiB test allocation |
|---|---:|---:|---|
| 1, 3, 4 (kernel, one 4 MiB region) | 3,784,704 B | 3,784,704 B | P1: 64 KiB at 0x08021e00 |
| 2, 6, 8, 10 (user) | 24,732,672 B | 58,287,104 B | P2 High: 0x09fbf000 (0x0bfbf000 with 64) |
| 5 (volatile) | 4,194,304 B | 4,194,304 B | 0x08400000 |
| 7, 9, 11, 12 | error 0x800200d2 | error 0x800200d2 | P9: error 0x800200d6 |

None of this says what a PSP has free during a game. The memory probe (§17, helper 1) measures that.

## 3. Process and memory model

### 3.1 Two modules (ADR-0001)

Everything runs in the game's address space on the one Allegrex core the game uses. There is no second
process to put heavy work in, as Rubi for Vita does with its game worker, so Rubi for PSP splits by time
instead:

1. **`rubi.prx`, resident.** A kernel module loaded by the CFW at game start into the kernel partition
   (P1). It identifies the game, runs the boot guard, installs the title's text hook, hooks the display
   and controller calls, keeps a small ring of the latest text lines, and watches for the hotkey. It has
   no renderer, no dictionary, no OCR, no font and no JPEG encoder.
2. **`rubi_ui.prx`, the overlay.** A kernel module the resident module loads when the overlay opens,
   into extra RAM (P9, else P8, else P11; P1 under PPSSPP) with `sceKernelLoadModule`'s `mpidtext` /
   `mpiddata`, and unloads when it closes. It holds the renderer, the font, the layout and navigation,
   the dictionary lookup, sentence readings, OCR and the Anki writer. All its buffers come from the same
   extra partition and are freed at close.

The two modules share one table, `include/rubi_api.h`: the resident module passes a pointer to its
`RubiHost` (the text ring, the configuration, the ledger, the frame it captured, input state, services
such as `alloc`, `log` and file paths) in `argp`, and the UI module fills in its `RubiUi` callbacks
(`open`, `frame`, `close`). There are no NID exports between them.

### 3.2 Pools

| Pool | Partition | Held | What |
|---|---|---|---|
| `kernel` | P1 | from game start to exit | the resident module's pages, its thread stack, the text ring, the log ring |
| `game` | P2 (High) | from game start to exit, code-hook titles only | one block for trampolines and the mailbox |
| `extra` | P9, P8, P11 in that order (P1 under PPSSPP) | only while the overlay is open | the UI module's pages, its thread stack, all overlay buffers |

The ledger (§3.5) counts every byte of every pool.

### 3.3 Budget table

Each row is a ledger item in `include/rubi_ledger_budget.h`; the checker fails the build when a pool's
worst case exceeds its limit or a built module has more pages than declared.

**Pool `kernel` (P1), permanent.**

| Item | Budget | Basis |
|---|---:|---|
| `rubi.prx` pages (text + data + bss) | 40,960 B | [estimate] ~20-28 KiB of code: boot guard 2,690 B, ledger 664 B [measured: psp-gcc 15.2 `-Os` objects of Rubi core 675272cf], hook installer and MIPS checks, catalogue reader, display/controller hooks, module loader, log writer [estimate]. The memory-probe stub is 1,587 B of text and 2,052 B of bss [measured: `smoke/memprobe`]. The skeleton PR measures the real module and the gate keeps it |
| resident thread stack | 4,096 B | [estimate]; painted and checked in the debug build |
| text ring | 8,192 B | the latest raw hooked lines, about 40-80 lines of 100-200 B [estimate] |
| log ring | 2,048 B | flushed only while frozen (§11) |
| **limit** | **65,536 B** | a deliberate cap; P1's free size during a game is unmeasured (§17) |

**Pool `game` (P2), code-hook titles only.**

| Item | Budget | Basis |
|---|---:|---|
| hook block | 4,096 B | at most 6 sites a title (Luna's maximum [cited: `core/hook_luna_psp.inc`]): 6 × (128 B trampoline + 528 B mailbox slot) + 64 B header = 4,000 B [computed] |
| **limit** | **4,096 B** | one page; zero for static-buffer titles and for OCR-only games |

**Pool `extra`, transient (overlay open).**

| Item | Budget | Basis |
|---|---:|---|
| `rubi_ui.prx` pages | 327,680 B | [estimate] Rubi core it needs, psp-gcc `-Os` before `--gc-sections`: local_dict 28,518, sentence_reading 17,482, furigana 2,632, utf 1,884, textnorm 2,636, text_rows 2,652, linebreak 1,521, styled 4,491, anki 5,726, anki_queue 4,884, json 4,586, jpegsw 4,706, hook_text 14,034, hook_re 5,862, arena 1,068 B [measured]; VOCR runtime `vocr.o` 33,823, `vocr_lines.o` 19,084, `vocr_lines_refine.o` 7,904 B [measured: vita-vn-ocr d408fe3 `psp/`, VFPU build]; renderer, layout, navigation, glue and libc 40-80 KiB [estimate] |
| UI thread stack | 32,768 B | [estimate]; VOCR used 3,080 B of 4,096 [measured: PPSSPP profile]; painted in the debug build, then cut |
| frame backup | 522,240 B | 480 × 272 × 4 (8888) [computed]; 261,120 B for the 16-bit formats |
| font | 262,144 B | [estimate] JIS X 0208's 6,879 characters at 12 px, 1 bpp: 18 B a glyph, 123,822 B, plus a 13,758 B code index; 16 px: 32 B a glyph, 220,128 B (§6.3) |
| dictionary result arena | 65,536 B | Rubi's one lookup arena; 53,584 B used at most over 25 Daijirin cases [cited: Rubi `docs/local-dictionaries.md:144`]; lookup scratch ≤ 48 KiB inside it [cited: same, compile-time bound] |
| sentence readings | 65,536 B | [estimate]; measured by the dictionary helper |
| OCR model | 819,792 B | `VOCR6.2_S_w8.vocr` [measured: file, sha256 864bbd19…] |
| OCR arena | 118,432 B | w8f, tile 4, any width up to 1,024 px [measured: PPSSPP, `fl10_profile.py`; the same for vita-vn-ocr's v1 model, cited `psp/README.md`] |
| OCR model + context structs | 3,920 B | [measured: PPSSPP profile] |
| OCR grey crop | 130,560 B | the whole 480 × 272 screen at 8 bit [computed]; a dialogue region is smaller |
| line finder arena | 25,355 B | a full 480 × 272 screen [cited: vita-vn-ocr `psp/README.md`] |
| Anki arena | 90,112 B | Rubi's card arena, `ANKI_FULLEST` 87,013 B on the host [cited: Rubi `docs/memory-ledger.md`] |
| JPEG of the screen | 131,072 B | [estimate] output and encoder state of a 480 × 272 baseline JPEG |
| **worst case** | **2,595,147 B** | every item at once [computed]; OCR and a card save do not overlap in practice, but the budget assumes they do |
| **reserve** | **1,048,576 B** | left free in the partition after our allocations [estimate; revisited after §17's measurements] |

So the overlay asks for a partition with at least 3,643,723 B free (worst case + reserve). In PPSSPP the
transient set comes from P1, which had 3,784,704 B free at plugin start [measured, §2]; there the reserve
is 256 KiB, since no firmware shares that memory with us.

### 3.4 Preflight, reserve, degrade

At each open the resident module checks, with `sceKernelPartitionMaxFreeMemSize`, P9, then P8, then P11:

1. **Full overlay** where `max_free ≥ worst case + reserve`.
2. **No OCR** where `max_free ≥ worst case − OCR rows (1,098,059 B) + reserve`: hook text, lookups and
   cards work; OCR requests say "Not enough memory for OCR here".
3. **Nothing** otherwise: the overlay does not open, a one-line banner says so for two seconds (drawn by
   the resident module into the front buffer, no allocation), and `log.txt` gets the free sizes.

A failed allocation after a passed check is normal and degrades the same way; it never crashes. Every
allocation is freed at close, in reverse order, and the ledger's `extra` pool must read 0 after close (the
debug build asserts it and logs a mismatch).

The UI module and the OCR model are loaded again at each open (the Memory Stick read is an estimated
0.2-0.6 s for both [estimate: MS PRO Duo sequential reads of 1-4 MB/s; to measure]). Keeping them across
opens is a later option, only if §17's numbers show the extra partition stays free.

### 3.5 The memory ledger (adapted from Rubi for Vita)

- `include/rubi_ledger_budget.h`: one `#define` per item and pool limit, with its source, as plain integer
  arithmetic both C and the checker read.
- `core/ledger.c`: current and peak bytes per item and pool, no libc (Rubi's `core/ledger.c` design).
- Wrappers in `plugin/mem.c` and `ui/mem.c` are the only callers of `sceKernelAllocPartitionMemory`,
  `sceKernelCreateThread` and `sceKernelLoadModule`.
- `tools/check_ledger.py` fails the gate on an allocation call outside the wrappers, a pool over its
  limit, or a built PRX with more pages than declared, and prints the table. It runs from the first PR.
- At run time the ledger's table goes to `log.txt` at each open and close.

## 4. Threads and priorities

PSP thread priority: a lower number runs first. Retail games commonly run their main thread at 0x20 and
audio at 0x10-0x18 [estimate: typical PSPSDK samples; not measured per game].

| Thread | Module | Priority | Stack | Life | Does |
|---|---|---:|---:|---|---|
| `RubiMain` | resident | 0x6F | 4 KiB in P1 | game start to exit | every 100 ms: drains the mailbox or reads the static buffer into the ring, writes the boot record's later stages, starts the overlay |
| `RubiUi` | UI | 0x30 | 32 KiB in `extra` (`stackMpid`) | overlay open | input, drawing, lookups, OCR, card saves |

- `RubiMain` is below every game thread, so it runs only when the game sleeps (VNs sleep most of each
  frame waiting for vblank). It makes no syscall that can block except `sceKernelDelayThread` and the
  overlay's event flag.
- While the overlay is open the game thread that called the display function is blocked (§6.1), and
  `RubiUi` at 0x30 runs ahead of the game's lower-priority threads but behind its audio thread, so sound
  keeps playing. During OCR it calls `sceKernelDelayThread(0)` between lines.
- **The CPU clock.** Many games run at 222 MHz. While OCR runs (overlay open, game frozen) the UI module
  raises the clock to 333/166 MHz with `scePowerSetClockFrequency` and restores the game's own values
  before the game resumes (`ocr_clock = 333`, the default; `game` keeps it).
- Hooks run on game threads: display, controller, and the text trampolines. They never allocate, never
  do file I/O, never take a lock, never call the UI module, and only the display hook ever waits (§6.1).

## 5. Text capture

### 5.1 Which game is running

At `module_start` the resident module reads the disc ID: `sceKernelGetGameInfo` (+0x44, as Adrenaline
does [cited: reports/hooks-psp.md §4a]), else `DISC_ID` from the running `PARAM.SFO`, else the UMD's
`UMD_DATA.BIN`. PSN versions and UMD versions of a VN have different IDs (`NPJH50382` and `ULJM05467` for
Memories Off 6); the catalogue lists both where they share an executable.

### 5.2 The catalogue (`hooks.bin`)

A binary file in the data directory, generated by `tools/gen_catalogue.py` from:

1. `hooks/profiles.json` (committed): the profiles checked in PPSSPP, with the signature words of the
   decrypted EBOOT around each site, the buffer address, the encoding, the longest line and the filter.
   The first five come from the PPSSPP hook farm [cited: `rubi-psp-hooks.notes.md`; Rubi PR #318 draft
   `core/psp_text.c`]:

   | Title (IDs) | Kind | Site / buffer | Encoding, max |
   |---|---|---|---|
   | Memories Off 6 (NPJH50382, ULJM05467) | static buffer, ET_EXEC | site 0x08898920, buffer 0x089DA830 | CP932, 156 B |
   | Sharin no Kuni (NPJH50621, ULJM06022) | static buffer, relocatable (base 0x08804000) | site 0x088749D4, buffer 0x09CA9D58 | CP932, 182 B |
   | CHAOS;HEAD NOAH (NPJH50551, ULJM05692) | static buffer, ET_EXEC | site 0x08898F1C, buffer 0x08A4185C | CP932 |
   | Memories Off ~Sorekara~ (NPJH50132, ULJM05350) | static buffer, ET_EXEC | site 0x08942070, buffer 0x08BA8100 | CP932 |
   | Hayarigami (NPJH50001, ULJS00035) | static buffer, relocatable | buffer 0x089170DC | CP932 |

2. LunaTranslator's PSP table (`ppsspp_1.cpp` in Rubi's pinned `third_party/LunaTranslator`, GPL-3.0):
   each entry's address, register, encoding, flags, padding and filter. v1 takes tiers A1 (49 entries, no
   filter) and A2 (166, string-replacement filters) as code hooks; B1 (161, regex filters), B2 (12, one
   character a hit) and C (27, custom C functions) come later [cited: reports/hooks-psp.md §3].

The resident module reads only the running title's record (a sorted ID index, then one seek), into a
512 B buffer on its stack. The catalogue is not held in memory.

### 5.3 Static-buffer profiles

The game keeps the shown page as one string at a known address. `RubiMain` checks the profile's
signature words at the site (a wrong version or a different executable fails here and the profile is
skipped), then every 100 ms reads the buffer: a bounded NUL-terminated read of at most the profile's
maximum length inside P2, twice; if both reads are equal and differ from the last line, the line goes
into the ring. No game code is patched and no game memory is taken. This is the safest path, and the
first build relies on it.

### 5.4 Code hooks (Luna entries)

For a code-hook profile the resident module, at the game module's start (from the CFW's start-module
handler, or in its own `module_start` under PPSSPP, where the game is already loaded):

1. computes the site: `text_addr + (luna_addr − 0x08804000)`, and refuses it outside the module's text;
2. checks the two words it will overwrite: neither may be a branch, jump, `syscall`, `eret`, `ll`/`sc`, and
   the word before must not be a branch (no delay slot) [cited: reports/hooks-psp.md §3];
3. allocates the `game` block (§3.3, once), writes a trampoline per site: save the registers it uses,
   check that the text register (plus padding) points into P2, copy at most 512 B into the site's mailbox
   slot with uncached stores until the encoding's NUL, bump the slot's sequence number (a seqlock: odd
   while writing), restore the registers, run the two original words, jump back to site + 8;
4. writes `j trampoline; nop` over the site and flushes both caches for those words.

`RubiMain` copies a slot only when its sequence number was even and unchanged across the copy. A slot
that changes more than 20 times a second is noise (a per-character renderer) and is dropped for the
session. Only the trampolines write the mailbox; the kernel only reads it.

Luna's addresses were found in PPSSPP and are unverified on hardware [cited: reports/hooks-psp.md §3].
Code-hook text is shown with the source "hook (unverified)" until a hardware test confirms a title.

### 5.5 Decoding and filters

Bytes are decoded with Rubi's `core/hook_text.c` (CP932, UTF-8, UTF-16LE). Filters are C: the 5pb filter
(`%K %P %p` removed, `%N` → newline, `∬` removed, `{base}[reading]` → base, `%X<2 hex>` and `%XE` removed;
CHAOS;HEAD's `%T\d+ %t\d+ %O\d+ %L[A-Z] %C[0-9A-F]{4} %F[SE] %B\d[SE]` removed) [cited:
`rubi-psp-hooks.notes.md`], and Luna's A2 string replacements, generated with the catalogue. B1's regex
filters can use Rubi's `core/hook_re.c` (5,862 B [measured]) later. Decoding happens in the UI module when
the overlay opens; the ring holds raw bytes.

### 5.6 OCR fallback

When the title has no hook, or its hook gave nothing since the last page, or the user draws a box, the UI
module reads the frozen frame with vita-vn-ocr:

1. convert the dialogue region of the frame backup to 8-bit grey (any of the four pixel formats);
2. find the lines with `vocr_lines` (25,355 B arena for the full screen [cited]);
3. recognize each line with VOCR6.2 Small, w8f weights, scalar by default (ADR-0004).

**Speed** [measured: PPSSPP 1.20.4 JIT, 333 MHz, `fl10_profile.py` on generated lines, 2026-11-03; no
accuracy claim]: scalar w8f 12.32 ms a CTC frame, VFPU w8f 8.37 ms (tile 4), VFPU tile 16 7.47 ms with a
353,536 B arena, scalar w8i 15.90 ms. vita-vn-ocr's calibration puts a console at 1.05-1.45× the
emulated time for scalar w8f and 0.98-1.55× for VFPU [cited: `psp/README.md`]. A median line of 31
frames [cited: same, psp-test] would take 0.40-0.55 s scalar and 0.25-0.40 s VFPU, so a three-line box
1.2-1.7 s and 0.8-1.2 s [estimate]. The VFPU kernels are bit-exact in PPSSPP; they stay opt-in
(`ocr_vfpu = on`) until a console run's built-in host check passes, as in vita-vn-ocr, because the real
VFPU flushes denormals [cited: same].

**Dialogue region.** As in Rubi for Vita: □ draws it, hold □ restores the full screen, and it is saved per
title in `region.ini`. The default is the bottom 40 % of the screen [estimate: where PSP VN text boxes
usually are].

### 5.7 Which text the overlay shows

1. A trusted hook line (a profile from `profiles.json` whose signature matched), the newest in the ring.
2. Else an unverified hook line (Luna tier A), marked as such.
3. Else OCR of the dialogue region.

△ shows the source. With an unverified hook, the session's first open also runs OCR once (`hook_check =
on`, the default) and compares; agreement on ≥ 80 % of characters marks the stream trusted for the
session [estimate of a useful threshold; tuned by the hooks helper on PPSSPP lines].

### 5.8 Earlier lines

Up on the top row shows the ring's earlier lines (Rubi's line history, limited to what the 8 KiB ring
holds). When the overlay opens, the lines that reached the ring since the last open are appended to
`history.csv` (the game is frozen, so the write cannot stall its own Memory Stick reads). Reading time
and characters per hour need every line with its time; that needs a log written during play, which is a
later, opt-in feature (`history_log = on`) after a hardware test shows ISO games do not stutter from it.

## 6. The overlay

### 6.1 Opening: the game stops at a frame boundary (ADR-0002)

1. The controller hook sees the hotkey (§7) on the buttons the game reads, and sets `want_open`.
2. The next time any game thread calls `sceDisplaySetFrameBuf`, `sceDisplayWaitVblankStart(CB)` or
   `sceDisplayWaitVblank(CB)`, the display hook calls the original, then waits on the overlay's event flag
   instead of returning. The game is now stopped between frames: not inside a file read, a GE list or an
   allocation of its own.
3. `RubiMain` waits one vblank and `sceGeDrawSync`, reads the shown buffer (`sceDisplayGetFrameBuf`:
   address, stride, pixel format), runs the preflight (§3.4), loads `rubi_ui.prx` and starts `RubiUi`.
4. If no game thread reaches a display call within 500 ms (a loading screen, a movie decoder that does not
   use them), the overlay does not open: "The game is busy; try again".

The waiting display hook loops in 100 ms slices and checks the UI thread's heartbeat. If the heartbeat
stops for 2 s, the hook returns, the overlay is marked broken for the session, and `log.txt` says why.
The game never waits more than 2 s for a dead overlay.

No thread is suspended: a thread stopped by `sceKernelSuspendThread` can hold a kernel lock or be inside a
Memory Stick read, and other game threads (audio) need to keep running.

### 6.2 Drawing

The UI module copies the shown buffer's 480 × 272 pixels into the frame backup, then draws the overlay
into the shown buffer itself with the CPU: dim the game, panels, text, the cursor. A navigation step
redraws only the rectangles that changed, from the backup. At close it copies the backup back, so the
game's frame is exactly as it was when the game resumes. The renderer supports the four PSP pixel formats
(565, 5551, 4444, 8888) and any stride. It does not use the GE.

### 6.3 Fonts (ADR-0005)

The PSP has no system UI to borrow (Rubi for Vita draws with PAF). Rubi for PSP ships a compact 1-bit
bitmap font file, `rubi.rfnt`: a header, a sorted UTF-16 code index, and fixed-size glyphs for a body size
(12 px; 16 px as an option) and a ruby size (8 px, kana and ASCII only). `tools/make_font.py` builds it
from pinned, freely redistributable pixel fonts with JIS X 0208 coverage (candidates: Shinonome 12/14/16,
public domain; JF Dot / M+ bitmap fonts; Misaki 8 × 8 for ruby; the font helper checks each licence and
coverage against the dictionary's headwords and the hooked lines). The font file is a release asset, not
committed. The UI module reads the whole file into the `extra` pool at open (≤ 256 KiB [estimate]).
A character missing from the font is drawn as a box and logged once.

### 6.4 Layout at 480 × 272

```
+----------------------------------------------------------+
| [text]  きょう      がっこう                            |   ruby row, 8 px
|         今日は ［学校］へ行って、それから…               |   body row, 12 px (about 38 per row)
|         …                                    (3-4 rows)  |
+----------------------------------------------------------+
| 学校 【がっこう】 ⓪  N5  Jiten #312                      |   entry header
| school                                                   |   definitions, scrolled with L / R
| …                                                        |
+----------------------------------------------------------+
| ←→ word  ↑↓ row  ○ card  □ region  △ source  L+R close   |   footer (the confirm button the system uses)
+----------------------------------------------------------+
```

At 12 px a 480 px row holds about 38 characters with margins; with an 8 px ruby row each text row takes
22 px, so four text rows and an entry of six lines fit (exact metrics are the overlay helper's, tested on
the host with golden checksums).

### 6.5 Closing

L + R (or the hotkey) closes: restore the frame, stop `RubiUi`, free every `extra` allocation, unload
`rubi_ui.prx`, check the ledger's `extra` pool reads 0, mask the buttons until they are all released
(§7), set the event flag. The game resumes inside its display call.

## 7. Input (ADR-0008)

- **Hotkey: L + R**, as in Rubi for Vita (`hotkey` in `config.ini`: also `select+r`, `note`, `screen`, any
  two-button chord). With `hotkey_window_ms = 50` (the default), a press of L or R alone is withheld from
  the game for up to 50 ms; if the other trigger follows, neither reaches the game; otherwise the press is
  passed on, late by at most 50 ms. `0` passes L and R through at once.
- **Masking.** The controller hooks (`sceCtrlRead/PeekBuffer{Positive,Negative}`, `sceCtrlRead/PeekLatch`)
  call the original, then clear the masked buttons while the overlay is open and after it closes until
  every button is released. For latches they clear the make/break bits of masked buttons, and a withheld
  L or R is reported as a make event at its release time, so latch-reading games see one press.
- **The overlay's own input** comes from the kernel's `sceCtrlPeekBufferPositive` in `RubiUi`, which also
  sees the HOME, NOTE and SCREEN bits. HOME still reaches the system.
- **Navigation, ported from Rubi for Vita:** Left/Right move a word (Whole word) or a character (Character),
  across rows in reading order; Up/Down move a row, Up past the top row shows earlier lines (§5.8); the
  analog nub moves the cursor like Rubi's left stick (dead zone, speed while held); repeats after 0.35 s,
  10 steps a second [cited: Rubi `docs/guide.md` controls table]. L or R alone scrolls the definition.
- **Buttons.** Enter (the system's confirm button: ○ on Japanese systems, × elsewhere, read from the
  system registry's button setting at each open; the display helper confirms the key) saves the card. Cancel then draw reads a box
  once (OCR). □ draws the dialogue region, hold □ restores the full screen. △ shows the line's source.
- **Hold L while the game starts** to start the game without Rubi (the plugin returns at once and writes
  only a log line), as in Rubi for Vita.

## 8. Dictionary

Rubi's `.vjdict` files on the Memory Stick (`dict/` in the data directory, up to eight, in
`dictionaries = …` order), read through Rubi's `core/local_dict.c`: a term hashes to a 4 KiB index bucket
on the file, a key filter on the file answers most deinflection candidates that are not words with no
index read, four shared 4 KiB page buffers, one 64 KiB arena a lookup, scratch ≤ 48 KiB, 32 code points
and 128 deinflection candidates at most [cited: Rubi `docs/local-dictionaries.md` "Memory and lookup
behavior"]. No index is loaded into RAM, nothing is unzipped. The default file is the bundle Rubi for Vita
ships, Bee's Ultimate Dictionary (`plaintext.vjdict`, 156,372,960 B [cited:
`docs/plaintext-dictionaries.json`]).

hoshidicts was considered: its readers memory-map `blobs.bin` and `hash.table` and keep Bloom filters
resident, with a 32 MiB page cache by default [cited: hoshidicts README], which does not fit the
`extra` pool; Rubi's format was designed for exactly this budget.

**Speed** is unmeasured on a PSP. A lookup reads 2-20 pages [estimate from Rubi's host counts]; at an
estimated 1-3 ms a random 4 KiB Memory Stick read, 10-60 ms a lookup [estimate]. Sentence readings
(furigana over the whole text, Rubi's `core/sentence_reading.c`) run once per opened text, about one lookup
a word [estimate]; a 100-character line could take 0.5-2 s on the Memory Stick [estimate], so readings are
drawn row by row as they arrive, after the text and the first entry.

## 9. Anki queue (ADR-0007)

Cards are Rubi for Vita's queue records, version 4 (`core/anki_queue.c`, unchanged): `<id>.json`, the
record (≤ 32 KiB), with `<id>.jpg`, a JPEG of the frozen frame (480 × 272), in `anki_queue/` in the data
directory; written to a temp file, flushed, renamed, and the directory synced, the JPEG first [cited: Rubi
`docs/anki.md` "The queue on the memory card"]. The record says `"platform": "psp"`, `"title_id"` (the disc
ID), `"game"` (the `PARAM.SFO` title), `"ocr_engine": "vocr"` and the model when the text came from OCR,
and `"ocr_engine": "hook"` with `"ocr_model": null` when it came from a hook (Rubi's decoder reads the
engine as a plain string [cited: Rubi `settings/lookup.c:240`]; the Anki helper confirms Rubi's exporter
accepts it, or upstreams the change).

**Export.** Two ways, both producing Rubi's Lapis notes:

1. Copy `anki_queue/` to a Vita's `ux0:data/VitaJPOverlay/anki_queue/` and export in the Rubi app.
2. `tools/rubi_export` (built on a PC from Rubi's `settings/anki_export.c`, `core/apkg.c`, `core/zipw.c`,
   `core/lapis.c` through the submodule): `rubi_export <anki_queue dir> -o cards.apkg`.

The device never builds a package (Lapis alone is 62,800 B of code [measured: psp-gcc `-Os`]).

## 10. Settings

`config.ini` in the data directory, read by the resident module at start (its few keys) and by the UI
module at open (the rest); unknown keys are ignored and logged once.

```ini
enabled = on
hotkey = l+r              ; l+r, select+r, note, screen, or any two of l r select start up down left right
hotkey_window_ms = 50
text_source = auto        ; auto (hook, else OCR), hook, ocr
dictionaries = plaintext.vjdict
furigana = on
font_size = 12            ; 12 or 16
ocr_model = VOCR6.2_S_w8.vocr
ocr_vfpu = off
ocr_clock = 333           ; 333 or game
anki_mining = on
anki_screenshot = on
log = normal              ; normal or debug
```

`region.ini` keeps each title's dialogue region. An in-overlay settings page is a later phase.

## 11. Logging

`log.txt` in the data directory (cut to its last 64 KiB at start). The resident module keeps its lines in
the 2 KiB log ring and writes them only at start (before the game runs), when the overlay opens (the game
is frozen) and on a fatal error. The UI module writes directly while open. Lines: the start line (build,
CFW, model, title ID, the profile and its checks, the partitions' free sizes), each open (source, the
partition used, free sizes, the ledger table), each close (timings: load, capture, OCR, lookups, card
save), and errors with their rc. The debug build adds the memory probe lines (every partition's free and
largest block at start, at each open and every 10 s, the last only into the ring) and writes the ring every
30 s, which can cause a short stutter in ISO games: debug only.

## 12. Crash safety

1. **Boot record** (`boot.txt`, Rubi's `vjoboot1` line with PSP stages): stage 1 written first thing in
   `module_start` (before any hook, thread or allocation), stage 2 when the hooks are installed, stage 3
   (`ok`) after 600 frames of the game (about 10 s at 60 Hz) or the first overlay close. The decision is
   Rubi's `vjo_boot_decide` [cited: Rubi `docs/boot-safety.md`]: after a normal start that did not reach
   `ok`, the next start is **safe** (no patches, no hooks, no thread; the module writes its record and log
   line and returns `1`, so it is unloaded), `failures + 1`; two failures in a row keep every start safe
   until the record is reset (delete `boot.txt`, or hold L + R + START while a game starts).
2. **Session record**: `boot.txt` also gets `open=1` before the game is frozen and `open=0` after it
   resumes. A start that finds `open=1` left behind starts with the overlay disabled (text capture stays
   on) and says so in `log.txt`.
3. **Watchdog**: the frozen display hook releases the game after 2 s without a UI heartbeat (§6.1).
4. **Hard rules for code that runs on game threads**: bounded copies with address checks, no allocation,
   no I/O, no locks, no calls into the UI module. Only the display hook waits, and only while the overlay
   is open.
5. **Recovery** if a start still crashes: hold L while starting the game (§7), or turn the line off in
   `PLUGINS.TXT` (ARK-4's menu can do it).

## 13. What is shared with Rubi for Vita and vita-vn-ocr (ADR-0006)

Both are public repositories of the same owner, added as pinned, shallow git submodules:
`third_party/Rubi_for_vita` and `third_party/vita-vn-ocr`. The PSP build compiles their files from there and
never edits them; a change one of them needs for the PSP is a pull request there, then a submodule bump.

| Shared, compiled from the submodule | PSP-specific, in this repo |
|---|---|
| Rubi `core/`: `utf`, `textnorm`, `linebreak`, `text_rows`, `textjoin`, `styled`, `word_key`, `pitch`, `furigana`, `sentence_reading`, `local_dict` and its tables, `anki`, `anki_queue`, `json`, `jpegsw`, `arena`, `boot_guard` (the decision), `ledger` (the counters), `hook_text`, `hook_re` | `plugin/` (resident): start, boot guard I/O, catalogue reader, static buffers, MIPS patcher and trampolines, mailbox, display/controller hooks, freeze, UI loader, `mem.c` |
| Rubi `tools/gen_luna_psp.py`'s Luna parsing, `third_party/LunaTranslator` | `ui/`: renderer, `rfnt` font reader, layout, navigation, the overlay's screens, OCR glue, card writer glue |
| vita-vn-ocr `runtime/` (`vocr.c`, `vocr_lines.c`, `vocr_lines_refine.c`) | `compat/`: the small headers Rubi's core expects (`psp2common/types.h` shim, a `vjo_platform` for PSP file I/O) |
| vita-vn-ocr `psp/scripts/` (pinned pspdev and PPSSPP builds), its PPSSPP runner as a model | `tools/`: catalogue and font generators, ledger checker, gate, PPSSPP harness; `fakevn/` |
| Rubi `settings/anki_export.c`, `core/apkg.c`, `core/zipw.c`, `core/lapis.c` (host exporter only) | `host/`: host tests |

Some of Rubi's core headers include Vita SDK headers through `config.h` → `vjo_api.h`
(`psp2common/types.h`) [measured: psp-gcc fails without a shim]; `compat/psp2common/types.h` gives those
types, and the dictionary helper decides whether an upstream change to Rubi is cleaner.

## 14. Build, gate, CI and tests (ADR-0009)

- **Toolchain:** pspdev v20261001 (psp-gcc 15.2.0, pspsdk 6f15c15), sha256-pinned, fetched by
  `tools/fetch_pspdev.sh` (vita-vn-ocr's script); PPSSPPHeadless 1.20.4 built by `tools/build_ppsspp.sh`.
  Kernel modules are built with `USE_KERNEL_LIBC = 1` and `USE_KERNEL_LIBS = 1` (no newlib).
- **Host tests** (`host/`, CMake + ctest, gcc and clang, ASan/UBSan): ledger, boot decision, config, the
  catalogue reader and generator, the MIPS checks and trampoline encoder, the mailbox reader, decoders and
  filters, the renderer (golden checksums for each pixel format), the font reader, layout and navigation,
  the card record (decoded by Rubi's own decoder), the exporter.
- **PSP build gates:** both modules build without warnings; module pages ≤ the ledger's declared sizes; the
  import list holds only allowed libraries (no newlib, no user-only imports in kernel code); stack chains
  from `-fstack-usage` within the declared stacks.
- **PPSSPP-headless tests** (`tests/ppsspp/`): a temporary `HOME` with `PSP/PLUGINS/rubi/` (the PRX files,
  `plugin.ini`, `config.ini`, `selftest.ini`) and `PSP/GAME/FAKEVN/`; PPSSPPHeadless runs `fakevn` with a
  timeout; the test reads `log.txt`, `selftest.txt` and the overlay frames the self-test build writes. The
  self-test build (`RUBI_SELFTEST=1`, never released) reads a script of button states with frame numbers
  from `selftest.ini` and feeds it through the controller hook, so a test can open the overlay, move the
  cursor, save a card and close.
- **`fakevn`**: a homebrew EBOOT in this repo that shows Japanese pages from a list: it keeps the shown page
  in a static buffer at a fixed address and passes each line to a text function in `a0`, so the catalogue's
  two `FAKEVN` profiles exercise the static-buffer path and the code-hook path. It draws with our own font
  file, so OCR has something to read.
- **The gate** (`tools/gate.sh`): host tests, both PSP builds (release and self-test) with their gates, the
  ledger checker, and the PPSSPP tests; `GATE: PASS` or `FAIL` with one line per lane. It is the merge gate
  (the repository is private, so GitHub Actions do not run [cited: fleet rules 2026-10-13 08:35Z]).
  `.github/workflows/ci.yml` runs the same lanes for when Actions run.
- **Hardware**: only by a test request the owner runs (an issue assigned to bee-san with exact steps, what
  to log and how to send `log.txt`), as Rubi for Vita's test builds do. No hardware number is claimed before
  one comes back.

What PPSSPP cannot tell: the CFW paths (start-module handler, `sctrlHENPatchSyscall`), P8-P11, free memory
on a PSP, real speed (CPU, Memory Stick, VFPU denormals), and real games unless the owner's ISOs are
available locally.

## 15. Packaging and install

The release zip holds `SEPLUGINS/rubi/` (`rubi.prx`, `rubi_ui.prx`, `config.ini`, `hooks.bin`,
`rubi.rfnt`, `models/VOCR6.2_S_w8.vocr`, `dict/plaintext.vjdict` from the pinned Rubi for Vita release,
sha256-checked), `INSTALL.md`, the licences and attributions, and `SHA256SUMS`.

- **ARK-4:** copy `SEPLUGINS/` to the Memory Stick root (`ef0:` on a PSP Go) and add
  `game, ms0:/SEPLUGINS/rubi/rubi.prx, on` to `SEPLUGINS/PLUGINS.TXT` (or a title ID instead of `game`).
- **PRO / ME / LME:** add `ms0:/seplugins/rubi/rubi.prx 1` to `seplugins/game.txt`.
- **PPSSPP:** copy `rubi/` to `PSP/PLUGINS/rubi/` with the `plugin.ini` from the zip.

The data directory is the directory of `rubi.prx`, from the path the CFW passes to `module_start`;
without one (PPSSPP) it is the first of `ms0:/PSP/PLUGINS/rubi/`, `ms0:/SEPLUGINS/rubi/`,
`ef0:/SEPLUGINS/rubi/` that holds `config.ini`.

## 16. Phases

- **Phase 0 (lead):** this design, the repository, `AGENTS.md`, the gate, the ledger and its checker, the
  skeleton resident module (boot record, log, memory probe lines), `fakevn` and the PPSSPP harness.
- **Phase 1 (helpers, at most five at once), one pull request each, with tests and an independent audit:**
  1. `memprobe`: the debug probe lines, the PPSSPP numbers, the first hardware test request (§17).
  2. `hooks`: catalogue generator and reader, static-buffer profiles (the five farm titles + `FAKEVN`),
     code hooks (MIPS checks, trampolines, mailbox, CFW and PPSSPP paths), decoders and filters.
  3. `display`: display and controller hooks, freeze, masking, the hotkey, the UI module's loading and
     its `RubiHost`/`RubiUi` table, the self-test input script.
  4. `overlay`: renderer, font generator and reader, layout, navigation, the overlay's screens.
  5. `dict`: Rubi's dictionary and sentence readings on the PSP (compat headers, file I/O), lookups in
     PPSSPP.
  6. `ocr`: VOCR6.2 Small in the UI module: capture, grey crop, line finder, recognizer, PPSSPP parity with
     the host runtime on the same frame, region drawing.
  7. `anki`: the card writer and JPEG, `tools/rubi_export`, Rubi's exporter accepting PSP records.
  8. `settings`: `config.ini`, the full boot and session guard, `log.txt`.
  9. `package`: the release zip, `INSTALL.md` for ARK-4, PRO/ME and PPSSPP, `SHA256SUMS`.
- **Phase 2 (lead):** integration, the first usable build (hooks for the five farm titles and Luna's tier
  A, the overlay, lookups, cards), a pre-release, and the hardware test issue.
- **Phase 3:** Luna tiers B1, B2 and C; the `sceFont` hook for titles that draw per character; the line
  log and reading statistics; the settings page; the Normal OCR model if the measured memory allows.

## 17. Measurements needed on a PSP (the first test request)

1. Free and largest block of every partition (1-12) at game start, at each open and every 10 s, in at
   least two games (one UMD or ISO, one PSN), on ARK-4 and, if available, PRO/ME; with and without other
   plugins.
2. Whether `sceKernelLoadModule` loads a kernel PRX into P9 (and P8, P11) with `mpidtext`/`mpiddata`.
3. The resident module's start-to-ready time, and whether any game notices the 4 KiB `game` block.
4. Overlay open time (module load, model load), OCR time per line (scalar and, with its host check, VFPU),
   lookup time, card save time.
5. Whether the five farm profiles' signatures match the owner's copies (the log says per title).

## 18. Sources

- bee-san/Rubi_for_vita 675272cf: `AGENTS.md`, `docs/memory-ledger.md`, `docs/boot-safety.md`,
  `docs/anki.md`, `docs/local-dictionaries.md`, `docs/guide.md`, `core/`, `tools/gen_luna_psp.py`, PR #318
  (draft, `core/psp_text.c`).
- bee-san/vita-vn-ocr d408fe3: `runtime/`, `psp/README.md`, `psp/fl10_profile.py`, `psp/scripts/`.
- Fleet reports: `reports/hooks-psp.md`, `reports/hooks-psp-probe.md`, `reports/audit-adrenaline-probe*.md`,
  `rubi-psp-hooks.notes.md`.
- uOFW (`src/kd/sysmem`, `src/kd/modulemgr`), ARK-4 7c03c37 (`core/compat/psp`, `core/systemctrl`,
  `common/include`), PPSSPP 1.20.4 (`Core/HLE/Plugins.cpp`, `sceKernelMemory.cpp`, `sceKernelHeap.cpp`,
  `headless/Headless.cpp`).
- Measurements of this design: `smoke/` (kernel PRX in PPSSPP), `smoke/memprobe` (partitions), `prof-s/`
  (VOCR6.2 Small profile), psp-gcc object sizes; scripts and outputs are reproduced by the memprobe helper's
  pull request.
