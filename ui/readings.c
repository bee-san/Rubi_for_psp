/* Readings over the page's kanji, range by range, with Rubi's vjo_sentence_rubies: see readings.h. */
#include "readings.h"

#include <string.h>
#include "sentence_reading.h" /* Rubi: vjo_sentence_rubies, VJO_READINGS_SCRATCH */
#include "textjoin.h"         /* Rubi: vjo_text_joins */
#include "port.h"             /* Rubi: vjo_snprintf */
#include "utf.h"
#include "../include/rubi_ledger_budget.h"

/* The readings job's budget row is Rubi's scratch for a card's sentence (core/sentence_reading.h), and the resident
 * module's copy of a page's readings fits its 4 KiB (design §3.3). */
typedef char ReadingsScratchIsItsBudget[(RUBI_BUDGET_XR_READINGS == VJO_READINGS_SCRATCH) ? 1 : -1];
typedef char ReadingsKeepFits[(sizeof(RubiReadings) + 1024u <= RUBI_READINGS_KEEP) ? 1 : -1];

#define RECORD 5u /* u16 start, u16 end, u8 kana bytes */

static uint32_t fnv(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}

/* The characters Rubi's lookups stop at (core/local_dict.c and core/sentence_reading.c boundary(): the same list). */
static int stops(uint32_t cp)
{
    return cp <= 0x20 || cp == 0x3000 || cp == 0x3001 || cp == 0x3002 || (cp >= 0x3008 && cp <= 0x3011) ||
           cp == 0xFF01 || cp == 0xFF1F || cp == '!' || cp == '?' || cp == ',' || cp == '.';
}

/* A sentence's end, or the closing bracket after it: always the end of a range (design §8: 。！？」). */
static int sentence_end(uint32_t cp)
{
    return cp == 0x3002 || cp == 0xFF01 || cp == 0xFF1F || cp == '!' || cp == '?' || cp == 0x300D || cp == 0x300F ||
           cp == 0x3011 || cp == 0x300B || cp == 0x3009;
}

/* A clause's boundary inside a long sentence: 、 , and spaces (each one Rubi's lookups stop at). */
static int clause_mark(uint32_t cp)
{
    return cp == 0x3001 || cp == ',' || cp == ' ' || cp == '\t' || cp == 0x3000;
}

/* Whether Rubi's view of the text up to `to` (vjo_sentence_rubies reads text[0, to): a lookup inside the range sees
 * nothing after it) joins every line break in [from, to) as the whole text does. */
static int joins_kept(const char *text, size_t len, size_t from, size_t to)
{
    for (size_t b = from; b < to; b++)
        if (text[b] == '\n' && vjo_text_joins(text, len, b) != vjo_text_joins(text, to, b))
            return 0;
    return 1;
}

static int has_kanji(const char *text, size_t from, size_t to)
{
    size_t i = from;
    while (i < to)
        if (vjo_is_kanji(vjo_utf8_next(text, to, &i)))
            return 1;
    return 0;
}

static void add_range(RubiReadings *r, const char *text, size_t from, size_t to)
{
    RubiReadingsRange *g = &r->ranges[r->n_ranges++];
    memset(g, 0, sizeof(*g));
    g->from = (uint16_t)from;
    g->to = (uint16_t)to;
    g->state = has_kanji(text, from, to) ? RUBI_RANGE_PENDING : RUBI_RANGE_EMPTY;
}

int rubi_readings_plan(RubiReadings *r, size_t size, const char *text, size_t len, int row_chars)
{
    size_t i = 0, from = 0;
    int chars = 0;
    if (!r || !text || size < sizeof(*r) + 64u || size - sizeof(*r) > UINT16_MAX || len > UINT16_MAX)
        return -1;
    if (row_chars <= 0)
        row_chars = RUBI_READINGS_ROW_CHARS;
    memset(r, 0, sizeof(*r));
    r->magic = RUBI_READINGS_MAGIC;
    r->text_hash = fnv(text, len);
    r->text_len = (uint16_t)len;
    r->pool_size = (uint16_t)(size - sizeof(*r));
    while (i < len) {
        size_t at = i;
        uint32_t cp = vjo_utf8_next(text, len, &i);
        int cut = 0;
        chars++;
        if (cp == '\r' || cp == '\n') {
            /* a break that does not join its lines: Rubi's lookup stops there (a "\r\n" is decided at its '\n') */
            cut = cp == '\n' && !vjo_text_joins(text, len, at);
        } else if (sentence_end(cp)) {
            cut = 1;
        } else if (clause_mark(cp) && chars >= row_chars) {
            cut = 1;
        }
        /* (every cut is after a character Rubi's lookups stop at, so no word crosses it) */
        if (cut && stops(cp) && i < len && r->n_ranges < RUBI_READINGS_RANGES - 1 && joins_kept(text, len, from, i)) {
            add_range(r, text, from, i);
            from = i;
            chars = 0;
        }
    }
    if (from < len)
        add_range(r, text, from, len);
    return 0;
}

int rubi_readings_matches(const RubiReadings *r, const char *text, size_t len)
{
    return r && r->magic == RUBI_READINGS_MAGIC && r->text_len == len && r->text_hash == fnv(text, len);
}

int rubi_readings_done(const RubiReadings *r)
{
    for (int i = 0; i < r->n_ranges; i++)
        if (r->ranges[i].state == RUBI_RANGE_PENDING)
            return 0;
    return 1;
}

static void put16(uint8_t *p, size_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static size_t get16(const uint8_t *p)
{
    return (size_t)p[0] | (size_t)p[1] << 8;
}

/* The range's readings into the pool, whole or not at all: 1, or 0 when they do not fit. */
static int keep_range(RubiReadings *r, RubiReadingsRange *g, const VjoRuby *rb, int n)
{
    size_t need = 0, at = r->pool_used;
    if (n > 255)
        return 0;
    for (int k = 0; k < n; k++) {
        if (rb[k].reading_len > 255 || rb[k].end > UINT16_MAX || rb[k].start >= rb[k].end)
            return 0;
        need += RECORD + rb[k].reading_len;
    }
    if (need > (size_t)(r->pool_size - r->pool_used))
        return 0;
    g->pool = (uint16_t)at;
    for (int k = 0; k < n; k++) {
        uint8_t *p = r->pool + at;
        put16(p, rb[k].start);
        put16(p + 2, rb[k].end);
        p[4] = (uint8_t)rb[k].reading_len;
        memcpy(p + RECORD, rb[k].reading, rb[k].reading_len);
        at += RECORD + rb[k].reading_len;
    }
    r->pool_used = (uint16_t)at;
    g->count = (uint8_t)n;
    return 1;
}

int rubi_readings_step(RubiReadings *r, RubiDict *d, const char *text, void *scratch, size_t scratch_size,
                       int (*stopped)(void *ud), void *ud, RubiReadingsStep *out)
{
    RubiReadingsRange *g = NULL;
    VjoArena a, keep;
    VjoPlatform p;
    VjoReadingStats st;
    VjoRuby *rb;
    void *keep_mem;
    size_t keep_size, len;
    uint64_t t0;
    int cap = 0, n;
    memset(out, 0, sizeof(*out));
    out->range = -1;
    if (!r || !d || !text || !rubi_dict_platform(d))
        return out->rc = VJO_E_PARSE;
    len = strlen(text);
    if (!rubi_readings_matches(r, text, len))
        return out->rc = VJO_E_PARSE;
    for (int i = 0; i < r->n_ranges && !g; i++)
        if (r->ranges[i].state == RUBI_RANGE_PENDING) {
            g = &r->ranges[i];
            out->range = i;
        }
    if (!g)
        return out->rc = VJO_OK;
    if (!scratch || ((uintptr_t)scratch & 7u))
        return out->rc = VJO_E_OOM;
    for (size_t i = g->from; i < g->to;)
        cap += vjo_is_kanji(vjo_utf8_next(text, g->to, &i));
    /* As Rubi's vjo_sentence_furigana lays out its scratch: the readings (one a kanji at most) and their kana first,
     * the lookups after them. */
    vjo_arena_init(&a, scratch, scratch_size);
    keep_size = 4u * (size_t)(g->to - g->from) + 1024u;
    rb = (VjoRuby *)vjo_arena_alloc(&a, sizeof(*rb) * (size_t)(cap ? cap : 1));
    keep_mem = vjo_arena_alloc(&a, keep_size);
    if (!rb || !keep_mem)
        return out->rc = VJO_E_OOM;
    vjo_arena_init(&keep, keep_mem, keep_size);
    /* The dictionary's platform and session; no word locators: Rubi's lookups here look up copies of the text's
     * parts (core/sentence_reading.c), never the page as the cursor's lookups do. */
    p = *rubi_dict_platform(d);
    p.local_text_generation = 0;
    memset(&st, 0, sizeof(st));
    st.stopped = stopped;
    st.stopped_ud = ud;
    rubi_dict_io_reset(&d->io);
    t0 = p.now_us ? p.now_us(p.ud) : 0;
    n = vjo_sentence_rubies(&keep, &a, &p, d->cfg, NULL, text, g->from, g->to, rb, cap, &st);
    out->us = (uint32_t)((p.now_us ? p.now_us(p.ud) : 0) - t0);
    out->lookups = st.lookups;
    out->io = d->io.counts;
    out->scratch_peak = (uint32_t)a.peak;
    r->lookups += st.lookups;
    if (n == VJO_E_CANCELLED)
        return out->rc = VJO_E_CANCELLED; /* still pending: computed again from its start */
    if (n < 0) {
        g->state = RUBI_RANGE_FAILED;
        return out->rc = n;
    }
    out->readings = n;
    g->state = keep_range(r, g, rb, n) ? RUBI_RANGE_DONE : RUBI_RANGE_OVERFLOW;
    return out->rc = VJO_OK;
}

void rubi_readings_iter(RubiReadingsIter *it, const RubiReadings *r)
{
    it->r = r;
    it->range = 0;
    it->k = 0;
    it->at = 0;
}

int rubi_readings_next(RubiReadingsIter *it, RubiReading *out)
{
    const RubiReadings *r = it->r;
    while (r && it->range < r->n_ranges) {
        const RubiReadingsRange *g = &r->ranges[it->range];
        if (g->state != RUBI_RANGE_DONE || it->k >= g->count) {
            it->range++;
            it->k = 0;
            continue;
        }
        if (!it->k)
            it->at = g->pool;
        if (it->at + RECORD > r->pool_used)
            return 0;
        {
            const uint8_t *p = r->pool + it->at;
            size_t n = p[4];
            if (it->at + RECORD + n > r->pool_used)
                return 0;
            out->start = get16(p);
            out->end = get16(p + 2);
            out->kana = (const char *)p + RECORD;
            out->kana_len = n;
            it->at += RECORD + n;
            it->k++;
            return 1;
        }
    }
    return 0;
}

int rubi_readings_copy(void *dst, size_t cap, const RubiReadings *src)
{
    RubiReadings *d = (RubiReadings *)dst;
    size_t room;
    if (!dst || !src || src->magic != RUBI_READINGS_MAGIC || cap < sizeof(*d) || cap - sizeof(*d) > UINT16_MAX)
        return -1;
    room = cap - sizeof(*d);
    memcpy(d, src, sizeof(*d));
    d->pool_size = (uint16_t)room;
    d->pool_used = 0;
    for (int i = 0; i < d->n_ranges; i++) {
        RubiReadingsRange *g = &d->ranges[i];
        if (g->state == RUBI_RANGE_FAILED) {
            g->state = RUBI_RANGE_PENDING; /* tried again at the next open */
        } else if (g->state == RUBI_RANGE_DONE) {
            size_t end = g->pool, k;
            for (k = 0; k < g->count && end + RECORD <= src->pool_used; k++)
                end += RECORD + src->pool[end + 4];
            if (k < g->count || end > src->pool_used || end > room) {
                g->state = RUBI_RANGE_PENDING; /* does not fit: computed again */
                g->count = 0;
                g->pool = 0;
                continue;
            }
            if ((size_t)d->pool_used < end)
                d->pool_used = (uint16_t)end;
        }
    }
    memcpy(d->pool, src->pool, d->pool_used);
    return 0;
}

int rubi_readings_log_line(const RubiReadings *r, const RubiReadingsStep *s, char *out, size_t cap)
{
    int done = 0, n;
    for (int i = 0; i < r->n_ranges; i++)
        done += r->ranges[i].state != RUBI_RANGE_PENDING;
    if (s->range < 0 || s->range >= r->n_ranges)
        n = vjo_snprintf(out, cap, "readings: all %d ranges done, %u lookups", (int)r->n_ranges, (unsigned)r->lookups);
    else
        n = vjo_snprintf(out, cap,
                        "readings range %d/%d [%u, %u): %d readings, %u lookups, %u reads %u B, rc=%d, %u ms; "
                        "reads %u ms, scratch %u B; %d of %d ranges done, pool %u/%u B",
                        s->range + 1, (int)r->n_ranges, (unsigned)r->ranges[s->range].from,
                        (unsigned)r->ranges[s->range].to, s->readings, s->lookups, (unsigned)s->io.reads,
                        (unsigned)s->io.bytes, s->rc, (unsigned)(s->us / 1000u), (unsigned)(s->io.read_us / 1000u),
                        (unsigned)s->scratch_peak, done, (int)r->n_ranges, (unsigned)r->pool_used,
                        (unsigned)r->pool_size);
    /* what was written, not snprintf's whole length */
    return n < 0 || !cap ? 0 : (size_t)n >= cap ? (int)cap - 1 : n;
}
