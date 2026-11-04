# The dictionary and the readings on the PSP

Design §8 and §13. Rubi for Vita's dictionary code runs unchanged in `rubi_ui.prx`, against Rubi's `.vjdict` files in
the data directory's `dict/`, read from the Memory Stick with the PSP's kernel file calls. Every figure here is marked
**[measured: where]**, **[cited: source]** or **[estimate]**. PPSSPP figures are emulator figures. Nothing here has run
on a PSP.

## What is built

| File | What |
|---|---|
| Rubi for Vita `core/` (the submodule, unchanged) | `local_dict.c` (with its deinflection and lookup tables), `client.c` (`vjo_overlay_lookup_at`: the entry, the other dictionaries' entries and the other readings of the spelling), `entries.c`, `styled.c` (`vjo_styled_entry`), `sentence_reading.c` (`vjo_sentence_rubies`), `furigana.c`, `textjoin.c`, `textfilter.c`, `utf.c`, `arena.c`: what those four entry points reach, closed over `psp-nm -u`. `textnorm.c`, `word_key.c` and `pitch.c` are not reached (the card and the exporter use them). |
| `ui/dict.c`, `ui/dict.h` | The overlay's API (below). |
| `ui/dict_io.c`, `ui/dict_io.h`, `ui/kernel_io.h` | Rubi's platform interface (`VjoPlatform.file_open`, `VjoFile`) on `sceIoOpen`, `sceIoLseek`, `sceIoRead`, `sceIoClose`. Rubi makes the reads: its page cache's 4 KiB page reads, its 256 B header read, its payload reads. Each is one `sceIoRead` here (again after a short read), with an `sceIoLseek` only when the file is not already at that offset, as Rubi for Vita's `shell/platform_vita.c` makes one `sceIoPread` a read. It counts the reads, bytes, seeks and the time inside them, and holds up to ten open files in the caller's struct. |
| `ui/readings.c`, `ui/readings.h` | The page's readings, range by range (below). |
| `ui/dict_selftest.c`, `ui/dict_selftest.h` | The self-test: runs a cases file and logs one line per result (RUBI_SELFTEST builds). |
| `ui/dicttest/` | `rubi_dicttest.prx`, a self-test-only kernel module (below). Never released. |
| `ui/dict.mk` | The object list and rules the UI module's Makefile includes. |
| `compat/psp2common/types.h` | The one Vita SDK header Rubi's core reaches (below). |
| `compat/libc_psp.c` | `snprintf`, `vsnprintf`, `memchr`, `memset`, `memmove`, `strchr`, `strrchr` for the UI module (below). |

**Sizes** [measured: `psp-size` of the gate's objects, psp-gcc 15.2 `-Os`, text + data; no bss]: Rubi's files 64,086 B
(local_dict 28,518, sentence_reading 17,482, styled 4,491, client 4,099, furigana 2,632, entries 2,312, utf 1,884, arena
1,068, textjoin 1,060, textfilter 540) and ours 11,368 B (dict 3,865, readings 3,255, libc_psp 3,144, dict_io 1,104):
75,454 B, 23.0 % of `RUBI_BUDGET_XB_UI_MODULE` (327,680 B). The self-test adds 4,457 B (dict_selftest) to self-test
builds only. Against the budget row's own list: `client.c`, `entries.c`, `textjoin.c` and `textfilter.c` (8,011 B) are
needed and not in it; `textnorm.c` (2,636 B) is not the dictionary's.

### `psp2common/types.h`: a compat header, not a Rubi for Vita change

`core/config.h` includes `include/vjo_api.h`, which includes `<psp2common/types.h>` unless `VJO_HOST` is defined, for
the declarations of Rubi's Vita syscalls; one Vita type (`SceUInt32`) is all it needs. The choice was between a shim
here and a Rubi for Vita pull request that guards the include with `__vita__`. The shim was chosen:

- ADR-0006 and design §13 already name `compat/` as the place for these headers;
- the submodule stays at the commit every part builds against (675272cf): a Rubi PR would need its own merge gate and
  a submodule bump that brings in Rubi's other changes for every part at once;
- it is two lines: one `typedef`, pspsdk's own (`psptypes.h`: `typedef uint32_t SceUInt32`), so the two may meet in one
  file. A bump that needs another type fails to compile instead of guessing. (`psptypes.h` itself is not included: its
  `u16`, `u32` and `u64` typedefs clash with `core/local_dict.c`'s functions of those names.)

The host build compiles Rubi's files the same way (without `VJO_HOST`, through the shim), so the host tests run the
code the PSP runs.

### `libc_psp.c`: what the kernel's library lacks, and what PPSSPP gets wrong

The kernel modules link no C library (`USE_KERNEL_LIBS`). Rubi's `core/port.h` calls `snprintf` and `vsnprintf`. The
kernel's SysclibForKernel has an `snprintf` but no `vsnprintf`, and the firmware's `snprintf` is not documented.
PPSSPP 1.20.4's `snprintf` truncates at the size and returns the whole length [cited: PPSSPP 1.20.4
`Core/HLE/sceKernelInterrupt.cpp:864-869`]. Where it differs from C99 (same file):

- with a size of 0 it writes the whole result: its check is `limit != 0 && …` (`:867`);
- it ignores `%s`'s width and precision: it appends the whole string (`:769-794`);
- it has no `*`: its switch has no case for it (`:762-860`);
- it returns 0 where C99 returns the length when the destination is not valid memory for the result (`:875-878`;
  C99's `snprintf(NULL, 0, …)`, used to measure, is one such case), and when the format or a `%s` argument is not a
  valid string (`:726-729`, `:790-793`).

PPSSPP 1.20.4's SysclibForKernel also differs elsewhere (same file):

- it has no `memchr`: it is not in the table (`:999-1018`);
- `memset` and `memmove` return 0, not their first argument (`:893-899`, `:924-932`). GCC uses the return value, so
  Rubi's `vjo_arena_zalloc` returned NULL under PPSSPP;
- `strchr` and `strrchr` search for the string itself, from the character's value as an offset (`:971-993`).

`compat/libc_psp.c` defines those seven with the C library's meaning (C99 for the two printfs), so the emulator runs what
the PSP runs; `host/tests/test_compat_libc.c` compares each with the host's C library. The other functions the
dictionary module imports (`memcpy`, `memcmp`, `strlen`, `strcmp`, `strstr`, `strcpy` [measured: `psp-nm -u` of its
objects]) are the kernel's, which PPSSPP emulates as the C library does [cited: same file, `:669-722`, `:901-922`].
(The resident module calls the kernel's `memset` too; nothing there uses its return value today.)

## The API (`ui/dict.h`)

```c
RubiDict d;                                   /* the caller's: about 0.5 KiB */
rubi_dict_set_dir(&cfg, data_dir);            /* local_dictionary_dir = <data dir>dict (design §10) */
rubi_dict_open(&d, block, RUBI_DICT_BLOCK, &cfg);   /* the 64 KiB block: RUBI_BUDGET_XB_DICT_ARENA */
rubi_dict_missing(&d, name, sizeof(name));    /* > 0: "No dictionary: copy plaintext.vjdict to dict/" */
rubi_dict_lookup(&d, text, generation, cursor_byte, &lookup);  /* Rubi's vjo_overlay_lookup_at */
rubi_dict_body(&d, &body, &style);            /* Rubi's vjo_styled_entry into the caller's VjoStyled */
rubi_dict_log_line(&d, &lookup, line, sizeof(line));  /* Rubi's lookup log line, with the PSP's figures */
rubi_dict_close(&d);                          /* closes every file: at the overlay's close */
```

- **The files** are `config.ini`'s `local_dictionaries` (Rubi's default `plaintext.vjdict,vndb-names.vjdict`, up to
  eight) in `local_dictionary_dir`, with `names_first` (Rubi's default `auto`). The first lookup opens them; Rubi's
  session keeps them open, with their key filters' directories, until the close.
- **A lookup** is Rubi's overlay lookup at the cursor's character: the longest match with deinflection, the other
  enabled dictionaries' entries for the same span and the other readings of its spelling stacked after it. `text` is
  the page as shown (at most 4,095 bytes, as in Rubi); `generation` names the text for the session's word locators (a
  new value for each new text). The result has `match_end`: Whole word highlights `[cursor, match_end)` and Right steps
  to it; Character highlights the cursor's character and Right steps one (Rubi's `shell/overlay.cpp`
  `header_highlight`); the lookup is the same.
- **The body** is Rubi's overlay body after its status lines: `vjo_styled_entry` (headword, reading, rank, the
  conjugation line, the definition, its kanji lines, the other dictionaries' entries, `More entries omitted…`) with the
  room `config.ini`'s warnings take kept free, then the warnings in red; or `No dictionary entry starts at this
  character.`; or Rubi's error text for a failed lookup (`vjo_err_text`: a missing or damaged file).

### Memory

| What | Where | Bytes |
|---|---|---:|
| Rubi's session (open files, filter directories, 16 word locators) | the block's start, as Rubi for Vita's Shell lays out its 64 KiB (`shell/worker.c` `mem_alloc`) | 6,784 [measured: psp-gcc `sizeof`] |
| the lookup arena: one lookup's 4 page buffers, deinflection candidates and the shown entry | the rest of the block | 58,752 |
| Rubi's largest lookup (workspace 21,056 + 128 candidates 26,112 + the entry's 8,448 + locators 208 + 14) | in the arena | 55,838 [measured: psp-gcc `sizeof`; `local_dict.c` `SessionLookupFits` checks it at compile time] |
| the styled body (Rubi's 4,096 UTF-16 units and 96 spans) | the caller's text memory (`RUBI_BUDGET_XB_TEXT`), as Rubi's is in its overlay's UI arena | 9,730 [computed] |
| the readings job: the range's readings, their kana, Rubi's lookups | the caller's 196,608 B (`RUBI_BUDGET_XR_READINGS`, Rubi's `VJO_READINGS_SCRATCH`) | below |
| a page's finished readings | the caller's `RubiReadings` (`RUBI_READINGS_KEEP`, 4,096 B, for the resident module) | below |

The body does not fit in the block beside Rubi's largest lookup (62,622 of 65,536 B with the session). Nothing here
allocates: every buffer is the caller's, from `ui/mem.c`'s items of those rows. `ui/dict.c` checks at compile time that
the block is `RUBI_BUDGET_XB_DICT_ARENA` and Rubi's `VJO_LOCAL_RESULT_BUDGET`, and `ui/readings.c` that the scratch is
`RUBI_BUDGET_XR_READINGS` and `VJO_READINGS_SCRATCH`.

**Stack** [computed: `tools/check_psp.py` from gcc's frame sizes, with the gate's 2 KiB firmware allowance
[estimate]]: a lookup's deepest chain takes 4,984 B, the body's 2,392 B, a readings range's 22,640 B (Rubi's `parse`
recursion, at most five frames of 2,888 B, and `fit`'s, at most 65 of 24 B), of RubiUi's 32,768 B (`RUBI_STACK_UI`
[estimate]). `check_psp.py` now knows the dictionary's indirect calls and these two bounded recursions.

## Readings, range by range (`ui/readings.h`)

`rubi_readings_plan` cuts the page into ranges; `rubi_readings_step` computes the first pending one with Rubi's
`vjo_sentence_rubies`, unchanged, on the dictionary's session; `rubi_readings_next` gives the finished readings in text
order (bytes of the page and the kana) for the layout.

- **Where a range ends.** After each sentence's end or closing bracket (`。！？!?」』】》〉`), after a line break that does
  not join its lines (Rubi's `core/textjoin.h`: a speaker's name, a sentence's end, a short line), and inside a
  sentence longer than a row (29 characters [computed: design §6.4]) also after `、`, `,` or a space. Every cut follows a
  character Rubi's lookups stop at (`local_dict.c` `boundary()`), so no word crosses it, and is taken only where Rubi's
  view of the text up to it (`vjo_sentence_rubies` copies `text[0, to)`) joins each line break inside the range as the
  whole text does: that also keeps cuts away from line breaks that join.
- **Stopping.** A cursor move or Enter makes the caller's `stopped` callback return nonzero; Rubi asks it before each
  lookup, the range ends with `VJO_E_CANCELLED` and stays pending, and the next step computes it again from its start.
  The finished ranges stay.
- **Keeping them.** `RubiReadings` is position-independent (offsets, no pointers): a header, the ranges (64 at most)
  and a pool of `start, end, kana` records. `rubi_readings_copy` into the resident module's 4 KiB keeps the finished
  ranges that fit; the rest are computed again at the next open. `rubi_readings_matches` says whether a kept copy is
  this page's. A page's readings took at most 862 B of pool over 1,000 pages [measured: host, below].

The overlay must free the readings' scratch before an OCR job (design §3.3: the job sets never overlap); a range
interrupted that way is computed again later.

**A word across a joined line break gets no reading.** Rubi's `parse()` stops at every line break
(`core/sentence_reading.c` `boundary()`: code points ≤ U+0020), also where its lookup joins the two lines. So a word the
game wrapped onto two lines (図書\n館, which the cursor's lookup finds whole) gets no reading over the text. On Rubi's
3,000 test lines wrapped every 29 characters, that is 11,937 readings instead of 12,003: 66 fewer, 0.55 % [measured:
host]. Rubi's card path joins the sentence before `vjo_sentence_rubies` (`vjo_sentence_furigana` calls `vjo_text_join`).
The overlay could do the same: run the ranges on the page with its joining breaks removed, and map each reading back
(a reading may then span the break: `VjoRuby` allows it). This is left to the lead to decide (audit-rubipsp-dict
finding 7).

## Tests

| Test | What it shows |
|---|---|
| `host/tests/test_dict.c` (ctest `dict`) | The cases of `tests/dict/cases.tsv` through the self-test routine: each lookup's span, entry and file reads, each page's readings, as expected (deinflected forms: polite, potential/passive + negative + past, -te + -toku + volitional, -te + progressive + past; the longest match; a joined line break; a stacked name; `names_first`; a miss; punctuation; a clipped long entry). The same lookups through Rubi for Vita's own host platform (`host/platform_posix.c`, `pread`): the same entries, the same styled bodies, the same reads (file, offset, size) in the same order. Damaged files: 1,998 variants (truncated at 18 places, each of the first 256 bytes with two patterns, a byte every 61 bytes, the names file too): every lookup ends with a result or Rubi's error, never a crash under ASan/UBSan, and nothing stays open. Failing reads (each of a lookup's reads in turn), a failing seek, short reads, a missing file, one descriptor only, an invalid `local_dictionaries`, text over 4,095 bytes, a cursor inside a character; every call on a dictionary that failed to open and on one that was closed (the lookup, the log line, the body, `rubi_dict_missing`, `rubi_dict_entries`, `rubi_dict_platform`; on the closed one a readings step too). With `config.ini`'s four warnings at their longest and the long entry: the warnings stay whole and the definition is clipped with Rubi's mark. |
| `host/tests/test_readings.c` (ctest `readings`) | Where the ranges end, a cut `joins_kept` refuses included; ranges' readings = the whole text's, on every readings case; a range stopped at its k-th lookup, for every k, gives the same readings once computed again; the store's bounds on heap blocks of exactly their size (a range too large for the pool, a copy into a store that drops the last ranges, then into a big one where they are computed again); misuse (another text, too little scratch). |
| `host/tests/test_compat_libc.c` (ctest `compat_libc`) | `compat/libc_psp.c` against the C library. |
| `tests/ppsspp/dict.py` (the gate's ppsspp lane) | PPSSPPHeadless boots fakevn with the self-test `rubi.prx` and `rubi_dicttest.prx`; the module runs the same cases file on the same test dictionaries with the psp-gcc build, and its results equal the host's, read counts included. |

The test dictionaries are written by `tools/make_dict_fixture.py`: tiny Yomitan ZIPs (a few dozen hand-written entries
with English glosses written for these tests, a rank-based frequency ZIP, a names ZIP, and filler entries so each file
gets a key filter) converted by Rubi's own `tools/convert_dictionary.py` as the release's files are made (format 3 with
ranks, posting hints and the key filter; format 2 with the key filter; a title in page 0). They are built at test time
and never committed.

Failing cases, to show the tests test something:

- With the join check removed and a cut allowed at every line break, `test_readings` fails 36 checks. On the `lines`
  case the ranges give `図書[としょ]` where the whole text gives no reading for 図書館 across its joined line break.
- Each of these fails a test: `keep_range`'s room check removed, or `rubi_readings_copy`'s (ASan: a heap-buffer-overflow
  in `test_readings`); `joins_kept` off (`test_readings`, 1 check); the warnings' room set to 0 (`test_dict`, 6
  checks); the not-open check removed from `rubi_dict_log_line` (UBSan: a NULL member access in `test_dict`); `%.Ns`
  reading its string before its precision (ASan, `test_compat_libc`).

## Measurements

The real dictionaries are Rubi for Vita's release files, prepared from the fleet's copy of the frozen bundle with
Rubi's own pinned scripts and checked against Rubi's pins: `plaintext.vjdict` 157,298,688 B, sha256 `7d8618db…`
(`tools/prepare_plaintext.py`, Rubi `docs/plaintext-dictionaries.json` `key_filter`), and `vndb-names.vjdict`
10,358,784 B, sha256 `46e1ec9a…` (`tools/prepare_vndb.py`, Rubi `docs/vndb-names.json`). They are not in this
repository.

**On the host** [measured: `host/dict_tool.c`, x86-64, gcc 11.5, 2026-11-04; reads are the PSP's (the same code reads
the same files); times are the host's]:

| What | Result |
|---|---|
| Rubi's own lookup cases (`host/fixtures/word_lookup/expect.tsv`, 56 cases on real recognized lines), `plaintext.vjdict` alone as Rubi's test has it | 56 of 56 as Rubi expects; through Rubi's own platform: the same entries, rc and reads in all 56; reads a lookup mean 9.84, max 39 |
| the same with both dictionaries (the PSP's default) | 56 of 56; reads mean 12.12, max 40; bytes mean 42,518, max 98,776 |
| a lookup at every character of those 50 lines (1,593 lookups), both dictionaries | reads mean 9.74, max 40 (0 reads: 227; 6-10: 759; 11-20: 492; 21-40: 66); the same as Rubi's platform in all 1,593; arena peak 39,848 B (host struct sizes) |
| readings of Rubi's 3,000 sentence-readings test lines (`reports/sentence-readings.md`; local, never committed; checked against Rubi's committed manifest hashes), range by range against the whole line in one call | **0 of 3,000 differ**; 12,003 readings; 1.53 ranges, 17.3 lookups and 92.1 file reads a line |
| the same lines wrapped every 29 characters, as a text box's rows | 0 of 3,000 differ |
| pages of three wrapped lines (1,000 pages, 89 characters each on average) | 0 of 1,000 differ; 6.47 ranges, 51.2 lookups and 275.1 file reads a page; readings scratch peak 93,712 B of 196,608; at most 862 B of a page's store |

**In PPSSPP** [measured: PPSSPPHeadless 1.20.4, `tests/ppsspp/dict.py --dicts … --cases …` (the command below),
2026-11-04; **emulator figures**: its `sceIoRead` takes 1 µs per 100 bytes and at least 100 µs [cited: PPSSPP
`Core/HLE/sceIo.cpp:1044-1057`], so its times say nothing about a Memory Stick]:

| What | Result |
|---|---|
| the test dictionaries, the gate's cases | 20 lookups and 7 readings cases as on the host, read counts included; arena peak 39,360 B; readings scratch peak 92,808 B |
| Rubi's 56 lookup cases, both real dictionaries | reads median 10, mean 12.1, max 40 (as on the host); time a lookup median 2.0 ms, mean 2.65 ms, max 22.3 ms (the first, which opens both files); arena peak 38,680 B of the 58,752 B arena |
| 20 pages of three wrapped test lines | 6.3 ranges, 47.2 lookups (12-107) and 250.8 file reads (70-579) a page; time a page median 56 ms, mean 66 ms, max 171 ms; 1.4 ms a readings lookup; scratch peak 92,936 B |

**On a PSP** nothing is measured. The design's estimate of 1-3 ms a random 4 KiB Memory Stick read [estimate, design
§8] would put a lookup's 12 reads at 12-36 ms and a page's 251 at 0.25-0.75 s of reads, plus the CPU's share; the
hardware test measures both from `log.txt`.

Run them again (the dictionaries prepared with Rubi's scripts into `$D`, its `dict/` folder holding the two files; the
3,000 lines are the rubi-rm1 agent's local `test/lines.jsonl`, never committed):

```sh
build/host-gcc/host/rubi_dict_tool lookups $D third_party/Rubi_for_vita/host/fixtures/word_lookup plaintext.vjdict,vndb-names.vjdict
build/host-gcc/host/rubi_dict_tool readings $D LINES.txt 29     # one text a line
python3 tools/dict_bench_cases.py --rubi-fixtures third_party/Rubi_for_vita/host/fixtures/word_lookup \
    --lines lines.jsonl --pages 20 -o /tmp/cases.tsv
python3 tests/ppsspp/dict.py --ppsspp $PPSSPP --prx build/psp/selftest/rubi.prx --disc fakevn/disc \
    --dicttest build/psp/dicttest/rubi_dicttest.prx --dicts $D/dict --cases /tmp/cases.tsv --timeout 120
```

The PPSSPP bench takes 2.3 s, and its largest process peaks at 49 MiB [measured: wall clock, and `getrusage`'s
`ru_maxrss` of its children, host, 2026-11-04], now that
RubiMain no longer spins under PPSSPP (#8). Before #8, PPSSPP printed an error line on every `sceKernelSleepThread`
(it lacks the call), and `tests/ppsspp/run.py` keeps PPSSPP's output in memory, so a long `--timeout` ran out of memory
(audit-rubipsp-dict finding 3).

## The self-test module (`ui/dicttest`)

The dictionary code belongs to the UI module (AGENTS.md memory rule 2: none of it in the resident module), and the UI
module, its loader and its self-test input are the display part's. Until they land, `rubi_dicttest.prx` runs the
dictionary's self-test on the PSP side: PPSSPP loads it as a second plugin beside `rubi.prx`; at its start it reads
`dictcases.txt` from Rubi's data directory, runs the cases, appends its lines to `log.txt` and unloads itself. Its
buffers are static stand-ins of the UI module's items' sizes (the block, the scratch, the text memory), and it runs in
its start thread with RubiUi's priority and stack size, so the gate's stack check covers the dictionary's chains at
32 KiB. The gate builds it and checks its imports (IoFileMgrForKernel, SysclibForKernel, ThreadManForKernel), frames,
chains and objects. When the UI module exists, its self-test path calls `rubi_dict_selftest` the same way.

## For the UI module

- Build: `RUBI_ROOT = ..`, `include $(RUBI_ROOT)/ui/dict.mk`, add `$(RUBI_DICT_OBJS)` to `OBJS` and
  `$(RUBI_DICT_INCDIR)` to `INCDIR` (it puts `compat/` first). `compat/libc_psp.c` comes with it.
- Memory: the block from the `RUBI_BUDGET_XB_DICT_ARENA` item at open, the scratch from `RUBI_BUDGET_XR_READINGS` while
  readings run, the body (9,730 B) in the text memory, a `RubiReadings` of `RUBI_READINGS_KEEP` for the page.
- Threads: one lookup at a time, on RubiUi. Tick the heartbeat around each lookup (a lookup made at most 40 reads
  here). The readings' `stopped` callback, asked before each of Rubi's lookups, is where RubiUi sleeps 1 ms (design
  §4: the game's audio and streaming threads keep running), ticks the heartbeat, and returns nonzero when a cursor
  move or Enter is waiting (a range made at most about 100 lookups here).
- `RubiDict` must not move while it is open: Rubi's session holds pointers to its file slots. Close it before opening
  it again: `rubi_dict_open` starts it afresh and would forget the open files.
- Close: `rubi_dict_close` before the UI module frees the block, so no file stays open while the game runs.
- Log: `rubi_dict_log_line` and `rubi_readings_log_line` give one `log.txt` line each.

## Hardware test (for the test issue)

With the first build that has the overlay (the integration build):

1. Install the release zip: it puts `plaintext.vjdict` and `vndb-names.vjdict` in `SEPLUGINS/rubi/dict/` (check they
   are there: 157 MB and 10 MB).
2. Start a game, open the overlay (L + R) on a line of text, and move the cursor with Right about 20 times, then Left
   a few times; close and open again on the same line.
3. Send `log.txt`. Each `lookup cursor at …` line gives that lookup's reads and time (`… 12 reads 40960 B, rc=0, 25 ms;
   … reads 21 ms …`), and each `readings range …` line a range's time; they answer how long a cursor step and a page's
   readings take on the Memory Stick (design §8's ≤ 150 ms a step [target]).
