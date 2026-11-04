/* The dictionary's self-test: see dict_selftest.h. */
#include "dict_selftest.h"

#include <string.h>
#include "local_dict.h"
#include "port.h" /* Rubi: vjo_snprintf */
#include "readings.h"
#include "sentence_reading.h"
#include "utf.h"

#define LINE 1024
#define MAX_TEXT VJO_LOCAL_MAX_TEXT

typedef struct {
    RubiDictSelftest *t;
    char line[LINE];
    int stop_after, calls, stopped; /* the stopper: stops once at its stop_after-th call */
} Ctx;

static void say(Ctx *c, const char *line)
{
    if (c->t->log)
        c->t->log(c->t->ud, line);
}

/* Cuts the next line out of *s in place: its start, or NULL at the end. */
static char *next_line(char **s)
{
    char *start = *s, *nl;
    if (!start || !*start)
        return NULL;
    nl = strchr(start, '\n');
    if (nl) {
        *nl = 0;
        if (nl > start && nl[-1] == '\r')
            nl[-1] = 0;
        *s = nl + 1;
    } else {
        *s = start + strlen(start);
    }
    return start;
}

/* Splits a line at its tabs in place, at most max fields; their count. */
static int fields(char *line, char **f, int max)
{
    int n = 0;
    while (n < max) {
        char *tab = strchr(line, '\t');
        f[n++] = line;
        if (!tab)
            break;
        *tab = 0;
        line = tab + 1;
    }
    return n;
}

/* A text field into out (cap bytes) with "\n" as a line break: its length, or -1 when it does not fit. */
static int unescape(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    for (; *s; s++) {
        char ch = *s;
        if (ch == '\\' && s[1] == 'n') {
            ch = '\n';
            s++;
        }
        if (n + 1 >= cap)
            return -1;
        out[n++] = ch;
    }
    out[n] = 0;
    return (int)n;
}

/* The styled body as UTF-8 (at most chars characters, a line break as "⏎") into out. */
static void body_text(const VjoStyled *b, char *out, size_t cap, int chars)
{
    size_t n = 0;
    for (uint32_t i = 0; i < b->len && chars > 0; i++, chars--) {
        uint32_t cp = b->text[i];
        char enc[4];
        int k;
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < b->len) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (uint32_t)(b->text[++i] - 0xDC00);
        }
        if (cp == '\n')
            cp = 0x23CE; /* ⏎ */
        else if (cp == '\t')
            cp = ' ';
        k = vjo_utf8_encode(cp, enc);
        if (n + (size_t)k + 1 > cap)
            break;
        memcpy(out + n, enc, (size_t)k);
        n += (size_t)k;
    }
    out[n] = 0;
}

static int stopper(void *ud)
{
    Ctx *c = (Ctx *)ud;
    if (c->stopped || !c->stop_after)
        return 0;
    if (++c->calls >= c->stop_after) {
        c->stopped = 1;
        return 1;
    }
    return 0;
}

/* Appends "base[kana]" (a space before all but the first; a line break in the base as "\n") to out (cap bytes, *n
 * used). */
static void put_reading(char *out, size_t cap, size_t *n, const char *text, size_t start, size_t end, const char *kana,
                        size_t kana_len)
{
    size_t need = (*n ? 1u : 0u) + 2u * (end - start) + 1u + kana_len + 1u;
    if (*n + need + 1 > cap)
        return;
    if (*n)
        out[(*n)++] = ' ';
    for (size_t i = start; i < end; i++) {
        if (text[i] == '\n') {
            out[(*n)++] = '\\';
            out[(*n)++] = 'n';
        } else {
            out[(*n)++] = text[i];
        }
    }
    out[(*n)++] = '[';
    memcpy(out + *n, kana, kana_len);
    *n += kana_len;
    out[(*n)++] = ']';
    out[*n] = 0;
}

/* The whole text's readings in one call of vjo_sentence_rubies, as "base[kana] ..." into out: its rc. */
static int whole_readings(RubiDict *d, const char *text, size_t len, void *scratch, size_t size, char *out,
                          size_t cap)
{
    VjoArena a, keep;
    VjoPlatform p = *rubi_dict_platform(d);
    VjoRuby *rb;
    void *km;
    size_t ks = 4u * len + 1024u, n = 0;
    int kanji = 0, k;
    out[0] = 0;
    for (size_t i = 0; i < len;)
        kanji += vjo_is_kanji(vjo_utf8_next(text, len, &i));
    vjo_arena_init(&a, scratch, size);
    rb = (VjoRuby *)vjo_arena_alloc(&a, sizeof(*rb) * (size_t)(kanji ? kanji : 1));
    km = vjo_arena_alloc(&a, ks);
    if (!rb || !km)
        return VJO_E_OOM;
    vjo_arena_init(&keep, km, ks);
    p.local_text_generation = 0;
    k = vjo_sentence_rubies(&keep, &a, &p, d->cfg, NULL, text, 0, len, rb, kanji, NULL);
    for (int i = 0; i < k; i++)
        put_reading(out, cap, &n, text, rb[i].start, rb[i].end, rb[i].reading, rb[i].reading_len);
    return k < 0 ? k : 0;
}

static void lookup_case(Ctx *c, RubiDict *d, char **f, int nf, char *text, size_t text_cap, VjoStyled *body,
                        uint32_t generation)
{
    RubiDictLookup l;
    RubiDictStyle st = {16, 12, 1, 0, 1};
    const VjoEntryList *e;
    const char *at;
    char head[96], reading[96], span[160], shown[512];
    size_t cursor = 0;
    int len = nf >= 4 ? unescape(f[2], text, text_cap) : -1;
    if (len < 0) {
        vjo_snprintf(c->line, LINE, "dictcase\t%s\tbad case", nf > 1 ? f[1] : "?");
        say(c, c->line);
        return;
    }
    at = f[3][0] ? strstr(text, f[3]) : text;
    if (!at) {
        vjo_snprintf(c->line, LINE, "dictcase\t%s\tno '%s' in the text", f[1], f[3]);
        say(c, c->line);
        return;
    }
    cursor = (size_t)(at - text);
    rubi_dict_lookup(d, text, generation, cursor, &l);
    rubi_dict_log_line(d, &l, c->line, LINE);
    say(c, c->line);
    e = rubi_dict_entries(d);
    head[0] = reading[0] = span[0] = 0;
    if (e) {
        const VjoVocab *v = e->entries[0].vocab;
        size_t n = 0;
        /* the span as the cases file writes it: a line break as "\n" */
        for (size_t i = cursor; i < l.match_end && n + 3 < sizeof(span); i++) {
            if (text[i] == '\n') {
                span[n++] = '\\';
                span[n++] = 'n';
            } else {
                span[n++] = text[i];
            }
        }
        span[n] = 0;
        vjo_snprintf(head, sizeof(head), "%s", v->spelling);
        vjo_snprintf(reading, sizeof(reading), "%s", strcmp(v->spelling, v->reading) ? v->reading : "-");
    }
    vjo_snprintf(c->line, LINE, "dictcase\t%s\t%d\t%s\t%s\t%s\t%d\t%u\t%u\t%u\t%u\t%u", f[1], l.rc, span, head,
                 reading, l.found ? l.pages : 0, (unsigned)l.io.reads, (unsigned)l.io.bytes, (unsigned)l.io.seeks,
                 (unsigned)l.us, (unsigned)l.arena_peak);
    say(c, c->line);
    body->len = 0;
    body->n_spans = 0;
    body->truncated = 0;
    body->text[0] = 0;
    rubi_dict_body(d, body, &st);
    body_text(body, shown, sizeof(shown) - 64, 160);
    vjo_snprintf(c->line, LINE, "dictbody\t%s\t%u\t%d\t%d\t%s", f[1], (unsigned)body->len, body->n_spans,
                 body->truncated, shown);
    say(c, c->line);
}

static void readings_case(Ctx *c, RubiDict *d, char **f, int nf, char *text, size_t text_cap, RubiReadings *r,
                          size_t r_size, char *got, char *whole, size_t cap)
{
    RubiReadingsStep s;
    RubiReadingsIter it;
    RubiReading rd;
    RubiDictIoCounts io;
    uint32_t us = 0, peak = 0;
    size_t n = 0;
    int len = nf >= 3 ? unescape(f[2], text, text_cap) : -1, rc = VJO_OK, restarted = 0, wrc;
    if (len < 0 || rubi_readings_plan(r, r_size, text, (size_t)len, 0)) {
        vjo_snprintf(c->line, LINE, "dictreadings\t%s\tbad case", nf > 1 ? f[1] : "?");
        say(c, c->line);
        return;
    }
    memset(&io, 0, sizeof(io));
    /* a cursor move stops the first range at its second lookup; it is computed again afterwards */
    c->stop_after = 2;
    c->calls = c->stopped = 0;
    for (int guard = 0; guard < 4 * RUBI_READINGS_RANGES; guard++) {
        rubi_readings_step(r, d, text, c->t->scratch, c->t->scratch_size, stopper, c, &s);
        io.reads += s.io.reads;
        io.bytes += s.io.bytes;
        us += s.us;
        if (s.scratch_peak > peak)
            peak = s.scratch_peak;
        rubi_readings_log_line(r, &s, c->line, LINE);
        say(c, c->line);
        if (s.rc == VJO_E_CANCELLED) {
            restarted++;
            continue;
        }
        if (s.rc)
            rc = s.rc;
        if (s.range < 0)
            break;
    }
    got[0] = 0;
    rubi_readings_iter(&it, r);
    while (rubi_readings_next(&it, &rd))
        put_reading(got, cap, &n, text, rd.start, rd.end, rd.kana, rd.kana_len);
    wrc = whole_readings(d, text, (size_t)len, c->t->scratch, c->t->scratch_size, whole, cap);
    vjo_snprintf(c->line, LINE, "dictreadings\t%s\t%d\t%s\t%d\t%u\t%u\t%u\t%u\t%d\t%s", f[1], rc, got,
                 (int)r->n_ranges, (unsigned)r->lookups, (unsigned)io.reads, (unsigned)us, (unsigned)peak, restarted,
                 wrc ? "whole-failed" : strcmp(got, whole) ? "whole-differs" : "whole-same");
    say(c, c->line);
}

int rubi_dict_selftest(RubiDictSelftest *t)
{
    Ctx *c;
    RubiDict *d;
    VjoStyled body;
    VjoArena mem;
    RubiReadings *r;
    char *text, *got, *whole, *s = t->cases, *line, name[64];
    int ran = 0, missing;
    uint32_t generation = 0;
    if (!t->cases || !t->cfg || !t->data_dir || !t->text_mem)
        return -1;
    /* the texts, the body, the readings and their strings in the caller's text memory */
    vjo_arena_init(&mem, t->text_mem, t->text_size);
    c = (Ctx *)vjo_arena_zalloc(&mem, sizeof(*c));
    if (!c)
        return -2;
    c->t = t;
    d = (RubiDict *)vjo_arena_zalloc(&mem, sizeof(*d));
    text = (char *)vjo_arena_alloc(&mem, MAX_TEXT + 1);
    r = (RubiReadings *)vjo_arena_alloc(&mem, RUBI_READINGS_KEEP);
    got = (char *)vjo_arena_alloc(&mem, 2048);
    whole = (char *)vjo_arena_alloc(&mem, 2048);
    if (!d || !text || !r || !got || !whole || vjo_styled_init(&body, &mem, VJO_BODY_UNITS, VJO_BODY_SPANS)) {
        vjo_snprintf(c->line, LINE, "dict: self-test: %u B of text memory is too little (%u used)",
                     (unsigned)t->text_size, (unsigned)mem.used);
        say(c, c->line);
        return -3;
    }
    /* Rubi's defaults for the keys the dictionary reads (core/config.c vjo_config_defaults), the data directory's dict/
     * (design §10) */
    memset(t->cfg, 0, sizeof(*t->cfg));
    vjo_snprintf(t->cfg->local_dictionaries, sizeof(t->cfg->local_dictionaries), "plaintext.vjdict,vndb-names.vjdict");
    t->cfg->names_first = VJO_NAMES_DEFAULT;
    t->cfg->highlight_mode = VJO_HIGHLIGHT_WORD;
    t->cfg->frequency_badge = 1;
    if (rubi_dict_set_dir(t->cfg, t->data_dir)) {
        say(c, "dict: self-test: the data directory's path is too long");
        return -4;
    }
    /* config lines first (they may come anywhere in the file) */
    {
        char *scan = t->cases;
        while ((scan = strstr(scan, "config\t"))) {
            if (scan == t->cases || scan[-1] == '\n') {
                char key[32], value[512];
                size_t k = 0, v = 0;
                const char *p = scan + 7;
                while (*p && *p != '\t' && *p != '\n' && k + 1 < sizeof(key))
                    key[k++] = *p++;
                key[k] = 0;
                if (*p == '\t')
                    p++;
                while (*p && *p != '\n' && *p != '\r' && v + 1 < sizeof(value))
                    value[v++] = *p++;
                value[v] = 0;
                if (!strcmp(key, "local_dictionaries"))
                    vjo_snprintf(t->cfg->local_dictionaries, sizeof(t->cfg->local_dictionaries), "%s", value);
                else if (!strcmp(key, "names_first"))
                    t->cfg->names_first = !strcmp(value, "off") ? VJO_NAMES_OFF
                                          : !strcmp(value, "on") ? VJO_NAMES_ON : VJO_NAMES_AUTO;
            }
            scan += 7;
        }
    }
    if (rubi_dict_open(d, t->block, t->block_size, t->cfg)) {
        vjo_snprintf(c->line, LINE, "dict: self-test: the %u B block does not fit (session %u B)", (unsigned)t->block_size,
                     (unsigned)vjo_local_session_size());
        say(c, c->line);
        return -5;
    }
    missing = rubi_dict_missing(d, name, sizeof(name));
    vjo_snprintf(c->line, LINE, "dict: open %s/{%s}: %d missing%s%s; session %u B, arena %u B", t->cfg->local_dictionary_dir,
                 t->cfg->local_dictionaries, missing, missing > 0 ? ", first " : "", missing > 0 ? name : "",
                 (unsigned)vjo_local_session_size(), (unsigned)d->arena.size);
    say(c, c->line);
    while ((line = next_line(&s))) {
        char *f[10];
        int nf;
        if (!line[0] || line[0] == '#')
            continue;
        nf = fields(line, f, 10);
        if (!strcmp(f[0], "lookup")) {
            lookup_case(c, d, f, nf, text, MAX_TEXT + 1, &body, ++generation);
            ran++;
        } else if (!strcmp(f[0], "readings")) {
            readings_case(c, d, f, nf, text, MAX_TEXT + 1, r, RUBI_READINGS_KEEP, got, whole, 2048);
            ran++;
        }
    }
    {
        int open = rubi_dict_io_open_files(&d->io);
        rubi_dict_close(d);
        vjo_snprintf(c->line, LINE, "dict: %d cases; %d files open before the close, %d after", ran, open,
                     rubi_dict_io_open_files(&d->io));
        say(c, c->line);
    }
    return ran;
}
