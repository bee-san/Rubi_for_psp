/* The dictionary's self-test (RUBI_SELFTEST builds, design §14): runs the cases of a cases file (tests/dict/cases.tsv)
 * through ui/dict.c and ui/readings.c and logs each result as one machine-readable line, so the PPSSPP test can compare
 * the PSP build's lookups with the host's (host/tests/test_dict.c runs the same routine on the same file). Platform-
 * neutral: the caller reads the file, owns the memory and writes the lines.
 *
 * Cases file (UTF-8, tab-separated, '#' comments; "\n" in a text is a line break):
 *   config    KEY     VALUE                       local_dictionaries or names_first (off, on, auto)
 *   lookup    ID      TEXT    AT    SPAN    SPELLING    READING    READS
 *   readings  ID      TEXT    EXPECTED
 * A lookup's cursor is at the first occurrence of AT in TEXT (empty: 0). SPAN is the matched text ("" when no entry
 * starts there), READING "-" when it is the spelling, READS the lookup's file reads after the cases before it, in one
 * session. EXPECTED is the readings as "base[kana] base[kana]".
 *
 * Lines logged (tab-separated):
 *   dictcase     ID  RC  SPAN  SPELLING  READING  PAGES  READS  BYTES  SEEKS  US  ARENA_PEAK
 *   dictbody     ID  UNITS  SPANS  TRUNCATED  TEXT (the styled body as UTF-8, a line break as "⏎", at most 160 chars)
 *   dictreadings ID  RC  READINGS  RANGES  LOOKUPS  READS  US  SCRATCH_PEAK  STOPPED_AND_RESTARTED
 * and Rubi's lookup log line (rubi_dict_log_line) and the readings' step lines before them. */
#ifndef RUBI_UI_DICT_SELFTEST_H
#define RUBI_UI_DICT_SELFTEST_H
#include <stddef.h>
#include "dict.h"

typedef struct {
    char *cases;            /* the cases file's text, NUL-terminated: read (and its tabs cut) in place */
    const char *data_dir;   /* the data directory, with its trailing slash: dictionaries in its dict/ */
    void *block;            /* RUBI_DICT_BLOCK bytes, 8-byte aligned (RUBI_BUDGET_XB_DICT_ARENA) */
    size_t block_size;
    void *scratch;          /* the readings' scratch (RUBI_BUDGET_XR_READINGS), 8-byte aligned */
    size_t scratch_size;
    void *text_mem;         /* the texts, the styled body and the readings' store: 32 KiB (RUBI_BUDGET_XB_TEXT) */
    size_t text_size;
    VjoConfig *cfg;         /* filled here: Rubi's values for the dictionary keys, then the file's config lines */
    void (*log)(void *ud, const char *line);
    void *ud;
} RubiDictSelftest;

/* Runs every case; the number of cases run, or < 0 when the memory does not fit. */
int rubi_dict_selftest(RubiDictSelftest *t);
#endif
