/* Readings over the page's kanji (design §8): Rubi for Vita's vjo_sentence_rubies (core/sentence_reading.c),
 * unchanged, called one range of the page at a time, so that a cursor move or Enter stops only the current range (Rubi's
 * VjoReadingStats.stopped, asked before each lookup) and the range is computed again afterwards. Finished ranges stay in
 * a RubiReadings, a position-independent block the caller keeps with the page's text (a reopen draws them at once).
 *
 * Ranges are cut only where Rubi's readings of the range are its readings of the whole text:
 *   - where no word can cross: after a character Rubi's lookups stop at (core/local_dict.c boundary(): 。！？!?、，,
 *     spaces, 「」『』【】《》〈〉), or after a line break that does not join its lines (core/textjoin.h: Rubi's lookup
 *     does not read past it);
 *   - and where Rubi's view of the text (vjo_sentence_rubies reads text[0, to) only) joins each line break inside the
 *     range as the whole text does (vjo_text_joins compares a line with the text's widest).
 * A range ends after each sentence's end (。！？!?」』】》〉) and after a line break that does not join; inside a
 * sentence longer than row_chars characters (a row of the overlay: about 29 at 16 px, design §6.4) also after a clause's
 * boundary (、，, a space). host/tests/test_readings.c and host/dict_tool.c (readings) check that the ranges' readings
 * equal the whole text's.
 *
 * Memory: the readings job's scratch is the caller's (RUBI_BUDGET_XR_READINGS, 196,608 B = VJO_READINGS_SCRATCH), as
 * Rubi's vjo_sentence_furigana uses it: the range's VjoRuby array and their kana first, Rubi's lookups after them. The
 * dictionary session is the RubiDict's (ui/dict.h). Nothing is allocated. */
#ifndef RUBI_UI_READINGS_H
#define RUBI_UI_READINGS_H
#include <stddef.h>
#include <stdint.h>
#include "dict.h"

#define RUBI_READINGS_MAGIC 0x31535252u /* "RRS1" */
#define RUBI_READINGS_RANGES 64
/* What the resident module keeps of a page's readings across opens (design §3.3, the kernel pool's module row):
 * rubi_readings_copy into this many bytes keeps the finished ranges that fit. */
#define RUBI_READINGS_KEEP 4096u
/* A sentence longer than this many characters is cut at its clauses too (design §6.4: a 16 px row). */
#define RUBI_READINGS_ROW_CHARS 29

enum { RUBI_RANGE_PENDING = 0, RUBI_RANGE_DONE = 1, RUBI_RANGE_EMPTY = 2, RUBI_RANGE_OVERFLOW = 3,
       RUBI_RANGE_FAILED = 4 };

typedef struct {
    uint16_t from, to; /* bytes of the page */
    uint16_t pool;     /* where its readings start in the pool (a finished range) */
    uint8_t state;     /* RUBI_RANGE_*: EMPTY has no kanji (nothing to look up); OVERFLOW's did not fit the pool;
                        * FAILED's lookups failed (a dictionary could not be read) */
    uint8_t count;     /* its readings */
} RubiReadingsRange;

/* A page's readings: this header, then the pool. Each finished range's readings are in it in text order, each a
 * record of 5 bytes and its kana: u16 start, u16 end (byte offsets into the page, little-endian), u8 kana bytes. */
typedef struct {
    uint32_t magic;
    uint32_t text_hash; /* FNV-1a 32 of the page's bytes */
    uint16_t text_len;
    uint16_t n_ranges;
    uint16_t pool_used, pool_size;
    uint32_t lookups;   /* Rubi's lookups so far, for the log */
    RubiReadingsRange ranges[RUBI_READINGS_RANGES];
    uint8_t pool[];
} RubiReadings;

/* One reading: the bytes [start, end) of the page (a kanji run or a whole word), read kana (not NUL-terminated). */
typedef struct {
    size_t start, end;
    const char *kana;
    size_t kana_len;
} RubiReading;

typedef struct {
    const RubiReadings *r;
    int range, k;
    size_t at;
} RubiReadingsIter;

/* What one step did, for the overlay and the log. */
typedef struct {
    int rc;               /* VJO_OK; VJO_E_CANCELLED: stopped, the range stays pending; < 0 otherwise: it failed */
    int range;            /* the range it computed (-1: none was left) */
    int readings;         /* the range's readings */
    unsigned lookups;     /* Rubi's lookups for it */
    RubiDictIoCounts io;  /* their file reads */
    uint32_t us;          /* its time */
    uint32_t scratch_peak;
} RubiReadingsStep;

/* Lays out r in size bytes (RUBI_READINGS_KEEP or more) for text (len bytes, the page as shown, at most 65,535) and
 * cuts it into ranges (above); row_chars <= 0: RUBI_READINGS_ROW_CHARS. 0, or -1 when size or len do not fit. */
int rubi_readings_plan(RubiReadings *r, size_t size, const char *text, size_t len, int row_chars);
/* Whether r holds the readings of text (len bytes): a reopen keeps them; anything else plans again. */
int rubi_readings_matches(const RubiReadings *r, const char *text, size_t len);
/* 1 when no range is pending. */
int rubi_readings_done(const RubiReadings *r);

/* Computes the first pending range of text (the text r was planned for, NUL-terminated) with Rubi's
 * vjo_sentence_rubies on d's dictionaries, in scratch (scratch_size bytes, 8-byte aligned; VJO_READINGS_SCRATCH at
 * most). stopped (may be NULL) is asked before each lookup: nonzero stops the range (VJO_E_CANCELLED), which stays
 * pending. The overlay's callback is where RubiUi sleeps 1 ms between the readings' lookups (design §4: the game's
 * audio and streaming threads keep running), ticks the watchdog's heartbeat, and returns nonzero when a cursor move
 * or Enter is waiting. Returns out->rc. */
int rubi_readings_step(RubiReadings *r, RubiDict *d, const char *text, void *scratch, size_t scratch_size,
                       int (*stopped)(void *ud), void *ud, RubiReadingsStep *out);

/* The readings of the finished ranges, in text order. */
void rubi_readings_iter(RubiReadingsIter *it, const RubiReadings *r);
int rubi_readings_next(RubiReadingsIter *it, RubiReading *out);

/* Copies src into dst (cap bytes): the header, the ranges and the readings of the finished ranges that fit; a range
 * whose readings do not fit is pending in the copy. The resident module's 4 KiB (RUBI_READINGS_KEEP). 0, or -1. */
int rubi_readings_copy(void *dst, size_t cap, const RubiReadings *src);

/* One log.txt line for a step. Returns the bytes written (a long line is cut at cap - 1). */
int rubi_readings_log_line(const RubiReadings *r, const RubiReadingsStep *s, char *out, size_t cap);
#endif
