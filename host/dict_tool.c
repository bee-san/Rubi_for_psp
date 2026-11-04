/* Measurements with the real dictionaries (Bee's Ultimate Dictionary and VNDB Names: release assets, never in the
 * repository), through the PSP's I/O layer (ui/dict_io.c over host/tests/fake_sceio.c) and Rubi for Vita's own host
 * platform side by side. Host figures: file reads are the PSP's (the same code reads the same file), times are the
 * host's (not a PSP's). docs/dictionary.md has the runs.
 *
 *   rubi_dict_tool lookups DATA_DIR WORD_FIXTURES [NAMES]
 *       Rubi's own lookup cases (third_party/Rubi_for_vita/host/fixtures/word_lookup: expect.tsv on vocr_lines.tsv),
 *       each as Rubi's test runs it, then a lookup at every character of every line; NAMES is local_dictionaries
 *       (default plaintext.vjdict, as Rubi's test has it).
 *   rubi_dict_tool readings DATA_DIR LINES [ROW_CHARS]
 *       LINES: one text a line ("\n" a line break). Each text's readings range by range (ui/readings.c) against the
 *       whole text in one vjo_sentence_rubies call, then the text wrapped every ROW_CHARS characters (29: a 16 px row)
 *       as a text box's rows, again both ways; prints how many differ and the reads.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "client.h"
#include "dict.h"
#include "tests/fake_sceio.h"
#include "local_dict.h"
#include "platform_posix.h"
#include "readings.h"
#include "sentence_reading.h"
#include "textfilter.h"
#include "utf.h"

static uint8_t block[RUBI_DICT_BLOCK] __attribute__((aligned(16)));
static uint8_t block2[RUBI_DICT_BLOCK] __attribute__((aligned(16)));
static uint8_t scratch[VJO_READINGS_SCRATCH] __attribute__((aligned(16)));
static uint8_t text_arena[64 * 1024] __attribute__((aligned(16)));
static uint64_t store_mem[16384 / 8];

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void config(VjoConfig *cfg, const char *dir, const char *names)
{
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->local_dictionaries, sizeof(cfg->local_dictionaries), "%s", names);
    cfg->names_first = VJO_NAMES_DEFAULT;
    cfg->highlight_mode = VJO_HIGHLIGHT_WORD;
    cfg->frequency_badge = 1;
    cfg->non_japanese_filter = VJO_FILTER_LINES; /* Rubi's default (core/config.c) */
    if (rubi_dict_set_dir(cfg, dir)) {
        fprintf(stderr, "data directory too long\n");
        exit(2);
    }
}

typedef struct {
    unsigned n, reads_max, bytes_max, peak_max;
    unsigned long reads, bytes;
    double ms, ms_max;
    unsigned hist[8]; /* reads: 0, 1-2, 3-5, 6-10, 11-20, 21-40, 41-80, more */
} Stats;

static void count(Stats *s, const RubiDictLookup *l, double ms)
{
    unsigned r = l->io.reads;
    s->n++;
    s->reads += r;
    s->bytes += l->io.bytes;
    s->ms += ms;
    if (r > s->reads_max)
        s->reads_max = r;
    if (l->io.bytes > s->bytes_max)
        s->bytes_max = l->io.bytes;
    if (l->arena_peak > s->peak_max)
        s->peak_max = l->arena_peak;
    if (ms > s->ms_max)
        s->ms_max = ms;
    s->hist[r == 0 ? 0 : r <= 2 ? 1 : r <= 5 ? 2 : r <= 10 ? 3 : r <= 20 ? 4 : r <= 40 ? 5 : r <= 80 ? 6 : 7]++;
}

static void report(const char *what, const Stats *s)
{
    printf("%s: %u lookups; reads mean %.2f, max %u; bytes mean %.0f, max %u; arena peak %u of %u B; "
           "host %.3f ms mean, %.3f max\n",
           what, s->n, s->n ? (double)s->reads / s->n : 0.0, s->reads_max, s->n ? (double)s->bytes / s->n : 0.0,
           s->bytes_max, s->peak_max, (unsigned)(RUBI_DICT_BLOCK - ((vjo_local_session_size() + 7) & ~7u)),
           s->n ? s->ms / s->n : 0.0, s->ms_max);
    printf("  reads a lookup: 0 %u, 1-2 %u, 3-5 %u, 6-10 %u, 11-20 %u, 21-40 %u, 41-80 %u, more %u\n", s->hist[0],
           s->hist[1], s->hist[2], s->hist[3], s->hist[4], s->hist[5], s->hist[6], s->hist[7]);
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *buf;
    long n;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)n + 1);
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    if (buf)
        buf[n] = 0;
    return buf;
}

static int tabs(char *line, char **f, int max)
{
    int n = 0;
    while (n < max) {
        char *t = strchr(line, '\t');
        f[n++] = line;
        if (!t)
            break;
        *t = 0;
        line = t + 1;
    }
    return n;
}

static void unescape(char *s)
{
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '\\' && s[1] == 'n') {
            *o++ = '\n';
            s++;
        } else {
            *o++ = *s;
        }
    }
    *o = 0;
}

/* Rubi's own platform, its reads recorded, for the comparison */
typedef struct {
    uint64_t size, off;
    uint32_t n;
} Read;
static Read prd[FAKE_SCEIO_LOG];
static int n_prd;
static int (*inner_open)(void *, const char *, VjoFile *);
static VjoFile inner[RUBI_DICT_IO_FILES];
static int inner_used[RUBI_DICT_IO_FILES];
static int rec_read(void *ctx, uint64_t off, void *dst, size_t n)
{
    VjoFile *f = (VjoFile *)ctx;
    if (n_prd < FAKE_SCEIO_LOG)
        prd[n_prd++] = (Read){f->size, off, (uint32_t)n};
    return f->read(f->ctx, off, dst, n);
}
static void rec_close(void *ctx)
{
    VjoFile *f = (VjoFile *)ctx;
    f->close(f->ctx);
    inner_used[f - inner] = 0;
}
static int rec_open(void *ud, const char *path, VjoFile *out)
{
    for (int i = 0; i < RUBI_DICT_IO_FILES; i++) {
        if (inner_used[i])
            continue;
        if (inner_open(ud, path, &inner[i]))
            return -1;
        inner_used[i] = 1;
        *out = (VjoFile){&inner[i], inner[i].size, rec_read, rec_close, inner[i].stamp};
        return 0;
    }
    return -1;
}

static int same_reads(void)
{
    if (fake_sceio.n_log != n_prd)
        return 0;
    for (int i = 0; i < n_prd; i++)
        if (fake_sceio.log[i].size != prd[i].size || fake_sceio.log[i].off != prd[i].off ||
            fake_sceio.log[i].n != prd[i].n)
            return 0;
    return 1;
}

static int same_entry(const VjoEntryList *a, const VjoEntryList *b)
{
    if (!a || !b)
        return !a && (!b || !b->n_entries);
    if (a->n_entries != b->n_entries || a->n_more != b->n_more || a->more_omitted != b->more_omitted)
        return 0;
    if (strcmp(a->entries[0].vocab->spelling, b->entries[0].vocab->spelling) ||
        strcmp(a->entries[0].vocab->reading, b->entries[0].vocab->reading) ||
        strcmp(a->entries[0].vocab->meanings[0], b->entries[0].vocab->meanings[0]) ||
        a->entries[0].hl_end != b->entries[0].hl_end || a->entries[0].conjugation != b->entries[0].conjugation)
        return 0;
    for (int i = 0; i < a->n_more; i++)
        if (strcmp(a->more[i]->spelling, b->more[i]->spelling) || strcmp(a->more[i]->meanings[0], b->more[i]->meanings[0]))
            return 0;
    return 1;
}

static int lookups(const char *dir, const char *fixtures, const char *names)
{
    char path[1024], *lines_buf, *expect_buf, *s, *line;
    VjoConfig cfg;
    RubiDict d;
    VjoPlatform p;
    PosixPlatform pp = {0};
    VjoArena a2, ta;
    Stats cases = {0}, walk = {0};
    unsigned ok = 0, bad = 0, parity_bad = 0, generation = 0;
    struct {
        char *id, *model, *text;
    } L[256];
    int nl = 0;
    snprintf(path, sizeof(path), "%s/vocr_lines.tsv", fixtures);
    lines_buf = slurp(path);
    snprintf(path, sizeof(path), "%s/expect.tsv", fixtures);
    expect_buf = slurp(path);
    if (!lines_buf || !expect_buf) {
        fprintf(stderr, "no %s/vocr_lines.tsv or expect.tsv\n", fixtures);
        return 2;
    }
    for (s = lines_buf; (line = strsep(&s, "\n")) && nl < 256;) {
        char *f[6];
        if (!line[0] || line[0] == '#' || tabs(line, f, 6) < 6)
            continue;
        unescape(f[5]);
        L[nl].id = f[0];
        L[nl].model = f[1];
        L[nl].text = f[5];
        nl++;
    }
    config(&cfg, dir, names);
    fake_sceio_reset();
    if (rubi_dict_open(&d, block, sizeof(block), &cfg)) {
        fprintf(stderr, "open failed\n");
        return 2;
    }
    posix_platform_init(&pp, &p);
    inner_open = p.file_open;
    p.file_open = rec_open;
    memset(block2, 0, vjo_local_session_size());
    p.local_session = (VjoLocalSession *)block2;
    vjo_arena_init(&a2, block2 + ((vjo_local_session_size() + 7) & ~(size_t)7),
                   sizeof(block2) - ((vjo_local_session_size() + 7) & ~(size_t)7));
    printf("dictionaries: %s in %s\n", cfg.local_dictionaries, cfg.local_dictionary_dir);
    /* Rubi's cases: the overlay's sentence of the line (vjo_overlay_ocr_text), the cursor at the first occurrence of
     * `at` in it (host/tests/test_word_lookup.cpp) */
    for (s = expect_buf; (line = strsep(&s, "\n"));) {
        char *f[7];
        VjoOverlayData od, o2;
        RubiDictLookup l;
        const char *at, *sentence;
        char span[256];
        double t0;
        int i, rc2;
        if (!line[0] || line[0] == '#' || tabs(line, f, 7) < 7)
            continue;
        for (i = 0; i < nl && (strcmp(L[i].id, f[0]) || strcmp(L[i].model, f[1])); i++) {
        }
        if (i == nl)
            continue;
        vjo_arena_init(&ta, text_arena, sizeof(text_arena));
        if (vjo_overlay_ocr_text(&ta, &cfg, L[i].text, &od))
            continue;
        sentence = od.sentence;
        at = strstr(sentence, f[2]);
        if (!at)
            continue;
        generation++;
        fake_sceio.n_log = 0;
        t0 = now_ms();
        rubi_dict_lookup(&d, sentence, generation, (size_t)(at - sentence), &l);
        count(&cases, &l, now_ms() - t0);
        span[0] = 0;
        if (l.found)
            snprintf(span, sizeof(span), "%.*s", (int)(l.match_end - (size_t)(at - sentence)), at);
        {
            const VjoEntryList *e = rubi_dict_entries(&d);
            const char *sp = e ? e->entries[0].vocab->spelling : "", *rd = e ? e->entries[0].vocab->reading : "";
            int match = !strcmp(span, f[3]) && (!f[3][0] || (!strcmp(sp, f[4]) && (!strcmp(f[5], "-") ? !strcmp(rd, sp)
                                                                                                   : !strcmp(rd, f[5]))));
            if (match)
                ok++;
            else {
                bad++;
                printf("  differs from Rubi's expect.tsv: %s at '%s': span '%s' %s (%s), expected '%s' %s (%s)\n",
                       f[0], f[2], span, sp, rd, f[3], f[4], f[5]);
            }
        }
        /* the same lookup through Rubi's own platform */
        memset(&o2, 0, sizeof(o2));
        o2.ocr_text = o2.filtered = o2.sentence = sentence;
        o2.list.header = sentence;
        n_prd = 0;
        p.local_text_generation = generation;
        vjo_arena_reset(&a2);
        rc2 = vjo_overlay_lookup_at(&a2, &p, &cfg, (size_t)(at - sentence), &o2);
        if (rc2 != l.rc || !same_entry(rubi_dict_entries(&d), &o2.list) || !same_reads()) {
            parity_bad++;
            printf("  differs from Rubi's own platform: %s at '%s' (rc %d / %d, reads %d / %d)\n", f[0], f[2], l.rc,
                   rc2, fake_sceio.n_log, n_prd);
        }
    }
    printf("Rubi's lookup cases (expect.tsv): %u as Rubi expects, %u not; through Rubi's own platform: %u differ\n", ok,
           bad, parity_bad);
    report("  those lookups", &cases);
    /* every character of every line, Right one character at a time: Character mode's lookups */
    for (int i = 0; i < nl; i++) {
        VjoOverlayData od;
        size_t len, cur = 0;
        vjo_arena_init(&ta, text_arena, sizeof(text_arena));
        if (vjo_overlay_ocr_text(&ta, &cfg, L[i].text, &od))
            continue;
        len = strlen(od.sentence);
        generation++;
        while (cur < len) {
            RubiDictLookup l;
            double t0 = now_ms();
            size_t next;
            fake_sceio.n_log = 0;
            rubi_dict_lookup(&d, od.sentence, generation, cur, &l);
            count(&walk, &l, now_ms() - t0);
            n_prd = 0;
            {
                VjoOverlayData o2;
                memset(&o2, 0, sizeof(o2));
                o2.ocr_text = o2.filtered = o2.sentence = od.sentence;
                o2.list.header = od.sentence;
                p.local_text_generation = generation;
                vjo_arena_reset(&a2);
                if (vjo_overlay_lookup_at(&a2, &p, &cfg, cur, &o2) != l.rc ||
                    !same_entry(rubi_dict_entries(&d), &o2.list) || !same_reads())
                    parity_bad++;
            }
            next = vjo_utf8_cursor_step(od.sentence, len, cur, 1);
            cur = next > cur ? next : len;
        }
    }
    report("every character of the lines", &walk);
    printf("through Rubi's own platform, in all: %u lookups differ (entry, rc or reads)\n", parity_bad);
    rubi_dict_close(&d);
    vjo_local_session_close(p.local_session);
    free(lines_buf);
    free(expect_buf);
    return bad || parity_bad;
}

/* "base[kana] ..." */
static size_t put(char *out, size_t cap, size_t n, const char *text, size_t a, size_t b, const char *k, size_t kl)
{
    return n + (size_t)snprintf(out + n, cap - n, "%s%.*s[%.*s]", n ? " " : "", (int)(b - a), text + a, (int)kl, k);
}

typedef struct {
    unsigned texts, differ, readings, ranges, lookups_whole, lookups_ranges;
    unsigned long reads_whole, reads_ranges, chars;
    unsigned scratch_peak, pool_max;
    double ms_whole, ms_ranges;
} RStats;

static void readings_of(RubiDict *d, VjoConfig *cfg, const char *text, RStats *st, int verbose)
{
    static VjoRuby rb[2048];
    static uint8_t keep_mem[64 * 1024];
    static char a[65536], b[65536];
    RubiReadings *r = (RubiReadings *)store_mem;
    RubiReadingsIter it;
    RubiReading rd;
    VjoArena sa, keep;
    VjoPlatform p = *rubi_dict_platform(d);
    VjoReadingStats rs;
    size_t len = strlen(text), n = 0;
    double t0;
    int k;
    memset(&rs, 0, sizeof(rs));
    p.local_text_generation = 0;
    vjo_arena_init(&sa, scratch, sizeof(scratch));
    vjo_arena_init(&keep, keep_mem, sizeof(keep_mem));
    fake_sceio.reads = 0;
    t0 = now_ms();
    k = vjo_sentence_rubies(&keep, &sa, &p, cfg, NULL, text, 0, len, rb, 2048, &rs);
    st->ms_whole += now_ms() - t0;
    st->reads_whole += (unsigned long)fake_sceio.reads;
    st->lookups_whole += rs.lookups;
    a[0] = 0;
    for (int i = 0; i < k; i++)
        n = put(a, sizeof(a), n, text, rb[i].start, rb[i].end, rb[i].reading, rb[i].reading_len);
    if (rubi_readings_plan(r, sizeof(store_mem), text, len, 0)) {
        printf("  plan failed: %s\n", text);
        return;
    }
    fake_sceio.reads = 0;
    t0 = now_ms();
    for (;;) {
        RubiReadingsStep s;
        rubi_readings_step(r, d, text, scratch, sizeof(scratch), NULL, NULL, &s);
        if (s.scratch_peak > st->scratch_peak)
            st->scratch_peak = s.scratch_peak;
        if (s.range < 0 || (s.rc && s.rc != VJO_E_CANCELLED))
            break;
    }
    st->ms_ranges += now_ms() - t0;
    st->reads_ranges += (unsigned long)fake_sceio.reads;
    st->lookups_ranges += r->lookups;
    st->ranges += r->n_ranges;
    if (r->pool_used > st->pool_max)
        st->pool_max = r->pool_used;
    n = 0;
    b[0] = 0;
    rubi_readings_iter(&it, r);
    while (rubi_readings_next(&it, &rd))
        n = put(b, sizeof(b), n, text, rd.start, rd.end, rd.kana, rd.kana_len);
    st->texts++;
    st->readings += (unsigned)(k > 0 ? k : 0);
    for (size_t i = 0; i < len;) {
        vjo_utf8_next(text, len, &i);
        st->chars++;
    }
    if (strcmp(a, b)) {
        st->differ++;
        if (verbose)
            printf("  differs:\n    text   %s\n    whole  %s\n    ranges %s\n", text, a, b);
    }
}

static void rreport(const char *what, const RStats *s)
{
    printf("%s: %u texts (%lu characters), %u differ range by range from the whole text; %u readings; "
           "%.2f ranges a text; lookups %.1f a text whole, %.1f by ranges; file reads %.1f a text whole, %.1f by ranges; "
           "scratch peak %u of %u B; store pool up to %u B; host %.2f ms a text whole, %.2f by ranges\n",
           what, s->texts, s->chars, s->differ, s->readings, s->texts ? (double)s->ranges / s->texts : 0.0,
           s->texts ? (double)s->lookups_whole / s->texts : 0.0, s->texts ? (double)s->lookups_ranges / s->texts : 0.0,
           s->texts ? (double)s->reads_whole / s->texts : 0.0, s->texts ? (double)s->reads_ranges / s->texts : 0.0,
           s->scratch_peak, (unsigned)VJO_READINGS_SCRATCH, s->pool_max, s->texts ? s->ms_whole / s->texts : 0.0,
           s->texts ? s->ms_ranges / s->texts : 0.0);
}

static int readings(const char *dir, const char *lines_path, int row_chars)
{
    char *buf = slurp(lines_path), *s, *line;
    static char wrapped[8192], page[8192];
    VjoConfig cfg;
    RubiDict d;
    RStats one = {0}, rows = {0}, pages = {0};
    int in_page = 0;
    size_t page_len = 0;
    if (!buf) {
        fprintf(stderr, "no %s\n", lines_path);
        return 2;
    }
    config(&cfg, dir, "plaintext.vjdict,vndb-names.vjdict");
    fake_sceio_reset();
    if (rubi_dict_open(&d, block, sizeof(block), &cfg))
        return 2;
    printf("dictionaries: %s in %s\n", cfg.local_dictionaries, cfg.local_dictionary_dir);
    for (s = buf; (line = strsep(&s, "\n"));) {
        size_t len, n = 0, i = 0;
        int chars = 0;
        if (!line[0])
            continue;
        unescape(line);
        len = strlen(line);
        if (len > VJO_LOCAL_MAX_TEXT)
            continue;
        readings_of(&d, &cfg, line, &one, 1);
        /* as a text box's rows: a break every row_chars characters */
        while (i < len && n + 8 < sizeof(wrapped)) {
            size_t at = i;
            vjo_utf8_next(line, len, &i);
            memcpy(wrapped + n, line + at, i - at);
            n += i - at;
            if (++chars % row_chars == 0 && i < len)
                wrapped[n++] = '\n';
        }
        wrapped[n] = 0;
        readings_of(&d, &cfg, wrapped, &rows, 1);
        /* pages of three lines, one a row group, as a VN's box shows a few sentences */
        if (page_len + n + 2 < sizeof(page)) {
            if (page_len)
                page[page_len++] = '\n';
            memcpy(page + page_len, wrapped, n);
            page_len += n;
            page[page_len] = 0;
        }
        if (++in_page == 3) {
            if (page_len <= VJO_LOCAL_MAX_TEXT)
                readings_of(&d, &cfg, page, &pages, 1);
            in_page = 0;
            page_len = 0;
        }
    }
    rreport("each line", &one);
    rreport("each line wrapped into rows", &rows);
    rreport("pages of three wrapped lines", &pages);
    rubi_dict_close(&d);
    free(buf);
    return one.differ || rows.differ || pages.differ;
}

int main(int argc, char **argv)
{
    char dir[600];
    if (argc >= 4) {
        snprintf(dir, sizeof(dir), "%s%s", argv[2], argv[2][strlen(argv[2]) - 1] == '/' ? "" : "/");
        if (!strcmp(argv[1], "lookups"))
            return lookups(dir, argv[3], argc > 4 ? argv[4] : "plaintext.vjdict");
        if (!strcmp(argv[1], "readings"))
            return readings(dir, argv[3], argc > 4 ? atoi(argv[4]) : RUBI_READINGS_ROW_CHARS);
    }
    fprintf(stderr, "usage: rubi_dict_tool lookups DATA_DIR WORD_FIXTURES [NAMES]\n"
                    "       rubi_dict_tool readings DATA_DIR LINES [ROW_CHARS]\n");
    return 2;
}
