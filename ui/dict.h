/* The overlay's dictionary (design §8): Rubi for Vita's lookup code, unchanged, on the PSP. The configured .vjdict
 * files (local_dictionaries, by default plaintext.vjdict and vndb-names.vjdict, up to eight, in local_dictionary_dir:
 * the data directory's dict/) are read from the Memory Stick through ui/dict_io.c; nothing is loaded into RAM but
 * Rubi's session (open files, filter directories, word locators) and one lookup's pages and result.
 *
 * Memory: the caller's block of RUBI_DICT_BLOCK bytes (RUBI_BUDGET_XB_DICT_ARENA, from ui/mem.c), laid out as Rubi for
 * Vita's Shell lays out its 64 KiB result memory (shell/worker.c mem_alloc): Rubi's session first
 * (vjo_local_session_size(), 6,784 B on the PSP), then the lookup arena. The shown entry (its vocabulary, definitions
 * and the other dictionaries' entries) stays in that arena until the next lookup. The styled body the layout draws
 * (rubi_dict_body: Rubi's vjo_styled_entry, about 9.7 KiB for Rubi's 4,096 units and 96 spans) is the caller's, in
 * its text memory, as Rubi's is in the overlay's UI arena: the block has no room for it beside Rubi's largest lookup
 * (local_dict.c SessionLookupFits: 62,622 of 65,536 B on the PSP). Libraries never allocate (AGENTS.md).
 *
 * One lookup at a time, on one thread (RubiUi). Sentence readings (ui/readings.h) use the same session. */
#ifndef RUBI_UI_DICT_H
#define RUBI_UI_DICT_H
#include <stddef.h>
#include <stdint.h>
#include "client.h"     /* Rubi: VjoOverlayData, VjoConfig, VjoPlatform */
#include "styled.h"     /* Rubi: VjoStyled */
#include "dict_io.h"

/* The block (RUBI_BUDGET_XB_DICT_ARENA). */
#define RUBI_DICT_BLOCK (64u * 1024u)
/* The data directory's folder of the dictionaries (design §8, §15). */
#define RUBI_DICT_FOLDER "dict"

typedef struct {
    VjoPlatform platform;  /* file_open on io; local_session at the block's start */
    RubiDictIo io;
    VjoArena arena;        /* the rest of the block */
    const VjoConfig *cfg;  /* the caller's: local_dictionary_dir, local_dictionaries, names_first, the warnings */
    VjoOverlayData data;   /* the last lookup: its entry list (in the arena) and its error */
    const char *error;     /* Rubi's text for that error (vjo_err_text, in the arena), NULL after a lookup that worked */
    const char *text;      /* the text it looked up (the caller's, kept as long as the entry is shown) */
    size_t cursor;
    int looked_up;         /* data holds a lookup's result */
    int open;
} RubiDict;

/* What a lookup did, for the overlay and the log. */
typedef struct {
    int rc;               /* VJO_OK or Rubi's VJO_E_* (the body then shows Rubi's error text) */
    int found;            /* an entry starts at the cursor */
    size_t match_end;     /* bytes: the matched span is [cursor, match_end) (the cursor's character when none) */
    int chars;            /* the span in characters */
    int pages;            /* the dictionaries the entry was found in (Rubi's stacked entries + 1) */
    RubiDictIoCounts io;  /* its file reads */
    uint32_t us;          /* its time (the dictionary's: no drawing) */
    uint32_t arena_used;  /* what the entry keeps in the arena */
    uint32_t arena_peak;  /* the arena's peak since rubi_dict_open */
} RubiDictLookup;

/* How the entry is drawn (Rubi's vjo_styled_entry arguments, design §6.3-6.4). */
typedef struct {
    int ja_px, en_px;  /* the headword's and the definition's sizes: 16 and 12 on the PSP */
    int show_rank;     /* config.ini frequency_badge */
    int in_anki;       /* the entry's card is queued: Rubi's √ mark */
    int warnings;      /* append cfg's config.ini warnings after the entry, as Rubi's body does */
} RubiDictStyle;

/* Sets cfg's local_dictionary_dir to the data directory's dict/ folder (data_dir with its trailing slash), as
 * design §10 sets it after Rubi's defaults. 0, or -1 when it does not fit. */
int rubi_dict_set_dir(VjoConfig *cfg, const char *data_dir);

/* Prepares d on block (RUBI_DICT_BLOCK bytes, 8-byte aligned) for cfg, which must stay valid until rubi_dict_close.
 * Opens no file: the first lookup opens the dictionaries (Rubi's session keeps them open until the close). VJO_OK,
 * or VJO_E_OOM for a block that is too small or misaligned (d is then closed: rubi_dict_lookup returns VJO_E_PARSE).
 * d must not move until the close: Rubi's session holds pointers to its file slots. Close an open d first: this starts
 * it afresh and would forget its open files. */
int rubi_dict_open(RubiDict *d, void *block, size_t size, const VjoConfig *cfg);

/* How many of the configured files cannot be opened (0: all there; -1: local_dictionaries is invalid), with the first
 * missing one's name in name (cap bytes): the overlay's "No dictionary: copy plaintext.vjdict to dict/". */
int rubi_dict_missing(RubiDict *d, char *name, size_t cap);

/* Looks up text (NUL-terminated, at most 4,095 bytes, the page as shown; the caller keeps it while the entry is shown)
 * at cursor_byte as Rubi's overlay does (core/client.c vjo_overlay_lookup_at): the longest match starting at the
 * cursor's character with deinflection, in local_dictionaries order with names_first, the other dictionaries' entries
 * for the same span and the other readings of its spelling stacked after it. generation identifies the text for the
 * session's word locators (nonzero; a new value whenever the text changes; 0 disables them). The previous entry is
 * released. Returns out->rc. Whole word or Character (highlight_mode) is the caller's: Rubi highlights
 * [cursor, match_end) in Whole word and the cursor's character in Character, and its Right steps to match_end or to the
 * next character (shell/overlay.cpp header_highlight); the lookup is the same. */
int rubi_dict_lookup(RubiDict *d, const char *text, uint32_t generation, size_t cursor_byte, RubiDictLookup *out);

/* Appends the last lookup's entry to body, as Rubi's overlay body (shell/overlay.cpp render) has it after its status
 * lines: a line break when body has text, then Rubi's vjo_styled_entry (headword, reading, rank, the conjugation line,
 * the definition, its kanji lines, the other dictionaries' entries, "More entries omitted…"), keeping the room the
 * warnings take at their longest; or "No dictionary entry starts at this character."; or Rubi's error text for a
 * failed lookup (vjo_err_text, in VJO_RGB_ERROR); then, with style->warnings, each "config.ini: …" warning in red. */
void rubi_dict_body(RubiDict *d, VjoStyled *body, const RubiDictStyle *style);

/* The last lookup's entries (Rubi's VjoEntryList: the card's word, its reading and definition), NULL without one. */
const VjoEntryList *rubi_dict_entries(const RubiDict *d);
/* The platform with the session, for the sentence readings (ui/readings.c): same files, same session. */
VjoPlatform *rubi_dict_platform(RubiDict *d);

/* One log.txt line for a lookup, in Rubi for Vita's form (shell/worker.c log_lookup) with the PSP's figures (when d
 * is not open, a line with the lookup's rc only):
 * lookup cursor at 12: 3 chars, dictionary 1/2, page 1/2, 7 reads 20480 B, rc=0, 12 ms; "食べました" -> 食べる (たべる)
 * #1234; reads 9 ms, 1 seek, arena 21344/58752 B. Returns the bytes written (a long line is cut at cap - 1). */
int rubi_dict_log_line(const RubiDict *d, const RubiDictLookup *l, char *out, size_t cap);

/* Closes the dictionaries (Rubi's session) and forgets the block: nothing stays open. */
void rubi_dict_close(RubiDict *d);
#endif
