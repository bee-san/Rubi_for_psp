/* The dictionary on the host (docs/design.md §8): ui/dict.c and ui/dict_io.c, with Rubi for Vita's lookup code from the
 * submodule, over the PSP's kernel file calls faked on POSIX files (host/tests/fake_sceio.c), on the test dictionaries
 * tools/make_dict_fixture.py builds with Rubi's converter.
 *
 *   test_dict DATA_DIR CASES_TSV     (DATA_DIR holds dict/plaintext.vjdict and dict/vndb-names.vjdict)
 *
 * 1. The cases file through the self-test routine (ui/dict_selftest.c, the one the PSP's self-test module runs): each
 *    lookup's span, entry and file reads, each page's readings, as tests/dict/cases.tsv expects them.
 * 2. The same lookups through Rubi for Vita's own host platform (host/platform_posix.c, pread): the same entries, the
 *    same styled bodies, and the same reads (file, offset, size) in the same order.
 * 3. Damaged and truncated files, failing reads and seeks, short reads, missing files, too many open files, invalid
 *    names, oversized text and cursors inside a character: every lookup ends with Rubi's error or a result, never a
 *    crash (ASan/UBSan), and no file stays open after the close. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "check.h"
#include "dict.h"
#include "dict_selftest.h"
#include "fake_sceio.h"
#include "local_dict.h"
#include "platform_posix.h"
#include "readings.h"
#include "sentence_reading.h"

static uint8_t block[RUBI_DICT_BLOCK] __attribute__((aligned(16)));
static uint8_t block2[RUBI_DICT_BLOCK] __attribute__((aligned(16)));
static uint8_t scratch[VJO_READINGS_SCRATCH] __attribute__((aligned(16)));
static uint8_t text_mem[32 * 1024] __attribute__((aligned(16)));
static uint8_t body_mem[2][16 * 1024] __attribute__((aligned(16)));
static char data_dir[512], cases_path[512];

static char *slurp(const char *path, size_t *len)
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
    if (buf) {
        buf[n] = 0;
        if (len)
            *len = (size_t)n;
    }
    return buf;
}

static int split(char *line, char **f, int max)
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

static void unescape(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    for (; *s && n + 1 < cap; s++) {
        if (s[0] == '\\' && s[1] == 'n') {
            out[n++] = '\n';
            s++;
        } else {
            out[n++] = *s;
        }
    }
    out[n] = 0;
}

/* ---- 1. the cases through the self-test routine ---- */

#define MAX_LINES 1024
static char *logged[MAX_LINES];
static int n_logged;

static void collect(void *ud, const char *line)
{
    (void)ud;
    if (n_logged < MAX_LINES)
        logged[n_logged++] = strdup(line);
    if (getenv("RUBI_DICT_VERBOSE"))
        printf("  %s\n", line);
}

/* The logged line of kind for id, split into f (in a copy the caller frees). */
static char *find_logged(const char *kind, const char *id, char **f, int max, int *nf)
{
    size_t k = strlen(kind), i = strlen(id);
    for (int j = 0; j < n_logged; j++)
        if (!strncmp(logged[j], kind, k) && logged[j][k] == '\t' && !strncmp(logged[j] + k + 1, id, i) &&
            logged[j][k + 1 + i] == '\t') {
            char *copy = strdup(logged[j]);
            *nf = split(copy, f, max);
            return copy;
        }
    return NULL;
}

static void test_cases(void)
{
    VjoConfig cfg;
    RubiDictSelftest t;
    char *cases = slurp(cases_path, NULL), *expect = slurp(cases_path, NULL), *s, *line;
    int ran, lookups = 0, readings = 0, unfilled = 0;
    CHECK(cases && expect);
    if (!cases || !expect)
        return;
    fake_sceio_reset();
    memset(&t, 0, sizeof(t));
    t.cases = cases;
    t.data_dir = data_dir;
    t.block = block;
    t.block_size = sizeof(block);
    t.scratch = scratch;
    t.scratch_size = sizeof(scratch);
    t.text_mem = text_mem;
    t.text_size = sizeof(text_mem);
    t.cfg = &cfg;
    t.log = collect;
    ran = rubi_dict_selftest(&t);
    CHECK(ran > 0);
    CHECK(fake_sceio.open_now == 0); /* the close closed every file */
    for (s = expect; (line = strsep(&s, "\n"));) {
        char *f[10], *g[16], *copy;
        int nf, ng;
        if (!line[0] || line[0] == '#')
            continue;
        nf = split(line, f, 10);
        if (!strcmp(f[0], "lookup") && nf >= 8) {
            lookups++;
            copy = find_logged("dictcase", f[1], g, 16, &ng);
            CHECK(copy && ng >= 12);
            if (!copy || ng < 12)
                continue;
            if (!strcmp(f[4], "?") || !strcmp(f[7], "?")) {
                unfilled++;
                printf("  fill in %s: span '%s' spelling '%s' reading '%s' reads %s (rc %s)\n", f[1], g[3], g[4], g[5],
                       g[7], g[2]);
            } else {
                int ok = !strcmp(g[2], "0") && !strcmp(g[3], f[4]) && !strcmp(g[4], f[5]) && !strcmp(g[5], f[6]) &&
                         !strcmp(g[7], f[7]);
                CHECK(ok);
                if (!ok)
                    fprintf(stderr, "lookup %s: rc %s span '%s' spelling '%s' reading '%s' reads %s; expected span "
                                    "'%s' spelling '%s' reading '%s' reads %s\n",
                            f[1], g[2], g[3], g[4], g[5], g[7], f[4], f[5], f[6], f[7]);
            }
            free(copy);
        } else if (!strcmp(f[0], "readings") && nf >= 4) {
            readings++;
            copy = find_logged("dictreadings", f[1], g, 16, &ng);
            CHECK(copy && ng >= 11);
            if (!copy || ng < 11)
                continue;
            CHECK(!strcmp(g[2], "0"));
            CHECK(!strcmp(g[10], "whole-same")); /* range by range = the whole text in one call */
            if (strcmp(g[10], "whole-same"))
                fprintf(stderr, "readings %s: %s\n", f[1], g[10]);
            CHECK(atoi(g[9]) >= 1); /* the stopped range was computed again */
            if (!strcmp(f[3], "?")) {
                unfilled++;
                printf("  fill in readings %s: %s\n", f[1], g[3]);
            } else {
                CHECK(!strcmp(g[3], f[3]));
                if (strcmp(g[3], f[3]))
                    fprintf(stderr, "readings %s: '%s', expected '%s'\n", f[1], g[3], f[3]);
            }
            free(copy);
        }
    }
    CHECK(ran == lookups + readings);
    CHECK(unfilled == 0);
    {
        int found = 0;
        for (int j = 0; j < n_logged; j++)
            found |= strstr(logged[j], "files open before the close, 0 after") != NULL;
        CHECK(found);
    }
    free(cases);
    free(expect);
}

/* ---- 2. the same lookups through Rubi for Vita's own platform ---- */

typedef struct {
    uint64_t size, off;
    uint32_t n;
} Read;
static Read posix_reads[FAKE_SCEIO_LOG];
static int n_posix_reads;
static int (*posix_open)(void *, const char *, VjoFile *);
static VjoFile posix_files[RUBI_DICT_IO_FILES];
static int posix_used[RUBI_DICT_IO_FILES];

static int rec_read(void *ctx, uint64_t off, void *dst, size_t n)
{
    VjoFile *f = (VjoFile *)ctx;
    if (n_posix_reads < FAKE_SCEIO_LOG)
        posix_reads[n_posix_reads++] = (Read){f->size, off, (uint32_t)n};
    return f->read(f->ctx, off, dst, n);
}

static void rec_close(void *ctx)
{
    VjoFile *f = (VjoFile *)ctx;
    f->close(f->ctx);
    posix_used[f - posix_files] = 0;
}

static int rec_open(void *ud, const char *path, VjoFile *out)
{
    for (int i = 0; i < RUBI_DICT_IO_FILES; i++) {
        if (posix_used[i])
            continue;
        if (posix_open(ud, path, &posix_files[i]))
            return -1;
        posix_used[i] = 1;
        *out = (VjoFile){&posix_files[i], posix_files[i].size, rec_read, rec_close, posix_files[i].stamp};
        return 0;
    }
    return -1;
}

static void config(VjoConfig *cfg, const char *dir, const char *names)
{
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->local_dictionaries, sizeof(cfg->local_dictionaries), "%s", names);
    cfg->names_first = VJO_NAMES_DEFAULT;
    cfg->highlight_mode = VJO_HIGHLIGHT_WORD;
    cfg->frequency_badge = 1;
    if (dir)
        CHECK(rubi_dict_set_dir(cfg, dir) == 0);
}

static int same_styled(const VjoStyled *a, const VjoStyled *b)
{
    if (a->len != b->len || a->n_spans != b->n_spans || a->truncated != b->truncated)
        return 0;
    if (memcmp(a->text, b->text, sizeof(uint16_t) * a->len))
        return 0;
    for (int i = 0; i < a->n_spans; i++)
        if (a->spans[i].start != b->spans[i].start || a->spans[i].len != b->spans[i].len ||
            a->spans[i].rgb != b->spans[i].rgb || a->spans[i].px != b->spans[i].px)
            return 0;
    return 1;
}

static void test_parity(void)
{
    VjoConfig cfg;
    RubiDict d;
    VjoPlatform p;
    PosixPlatform pp = {0};
    VjoArena a2, ba, bb;
    VjoStyled sa, sb;
    char *cases = slurp(cases_path, NULL), *s, *line, text[VJO_LOCAL_MAX_TEXT + 1];
    uint32_t generation = 0;
    int compared = 0;
    CHECK(cases != NULL);
    if (!cases)
        return;
    config(&cfg, data_dir, "plaintext.vjdict,vndb-names.vjdict");
    fake_sceio_reset();
    CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
    /* Rubi's own: the Shell's layout of its 64 KiB (the session, then the arena), on host/platform_posix.c */
    posix_platform_init(&pp, &p);
    posix_open = p.file_open;
    p.file_open = rec_open;
    memset(block2, 0, vjo_local_session_size());
    p.local_session = (VjoLocalSession *)block2;
    vjo_arena_init(&a2, block2 + ((vjo_local_session_size() + 7) & ~(size_t)7),
                   sizeof(block2) - ((vjo_local_session_size() + 7) & ~(size_t)7));
    vjo_arena_init(&ba, body_mem[0], sizeof(body_mem[0]));
    vjo_arena_init(&bb, body_mem[1], sizeof(body_mem[1]));
    CHECK(vjo_styled_init(&sa, &ba, VJO_BODY_UNITS, VJO_BODY_SPANS) == 0);
    CHECK(vjo_styled_init(&sb, &bb, VJO_BODY_UNITS, VJO_BODY_SPANS) == 0);
    for (s = cases; (line = strsep(&s, "\n"));) {
        char *f[10];
        const char *at;
        size_t cursor;
        RubiDictLookup l;
        VjoOverlayData o;
        int rc2, nf;
        if (!line[0] || line[0] == '#')
            continue;
        nf = split(line, f, 10);
        if (strcmp(f[0], "lookup") || nf < 4)
            continue;
        unescape(f[2], text, sizeof(text));
        at = f[3][0] ? strstr(text, f[3]) : text;
        CHECK(at != NULL);
        if (!at)
            continue;
        cursor = (size_t)(at - text);
        generation++;
        fake_sceio.n_log = 0;
        rubi_dict_lookup(&d, text, generation, cursor, &l);
        memset(&o, 0, sizeof(o));
        o.ocr_text = o.filtered = o.sentence = text;
        o.list.header = text;
        n_posix_reads = 0;
        p.local_text_generation = generation;
        vjo_arena_reset(&a2);
        rc2 = vjo_overlay_lookup_at(&a2, &p, &cfg, cursor, &o);
        CHECK(l.rc == rc2);
        CHECK((rubi_dict_entries(&d) != NULL) == (o.list.n_entries > 0));
        /* the same entry list, rendered by Rubi's vjo_styled_entry: the same body, unit for unit and span for span */
        sa.len = sb.len = 0;
        sa.n_spans = sb.n_spans = 0;
        sa.truncated = sb.truncated = 0;
        if (rubi_dict_entries(&d) && o.list.n_entries > 0) {
            vjo_styled_entry(&sa, rubi_dict_entries(&d), 0, 16, 12, 0, 1);
            vjo_styled_entry(&sb, &o.list, 0, 16, 12, 0, 1);
            CHECK(same_styled(&sa, &sb));
            if (!same_styled(&sa, &sb))
                fprintf(stderr, "parity %s: the bodies differ\n", f[1]);
        }
        /* the same reads: file, offset and size, in the same order */
        {
            int same = fake_sceio.n_log == n_posix_reads;
            for (int i = 0; same && i < n_posix_reads; i++)
                same = fake_sceio.log[i].size == posix_reads[i].size && fake_sceio.log[i].off == posix_reads[i].off &&
                       fake_sceio.log[i].n == posix_reads[i].n;
            CHECK(same);
            if (!same)
                fprintf(stderr, "parity %s: %d reads through ui/dict_io.c, %d through Rubi's platform\n", f[1],
                        fake_sceio.n_log, n_posix_reads);
            /* every read the page cache makes is a whole 4 KiB page or a file's last part */
            for (int i = 0; i < n_posix_reads; i++)
                if (posix_reads[i].n == 4096)
                    CHECK(posix_reads[i].off % 4096 == 0);
        }
        CHECK((uint32_t)fake_sceio.n_log == l.io.reads);
        compared++;
    }
    CHECK(compared >= 10);
    rubi_dict_close(&d);
    vjo_local_session_close(p.local_session);
    CHECK(fake_sceio.open_now == 0);
    for (int i = 0; i < RUBI_DICT_IO_FILES; i++)
        CHECK(!posix_used[i]);
    free(cases);
}

/* ---- 3. damage and faults ---- */

static char tmp_dir[512];

static void copy_file(const char *from, const char *to, size_t keep, long flip_at, uint8_t flip)
{
    size_t n;
    char *buf = slurp(from, &n);
    FILE *f = fopen(to, "wb");
    CHECK(buf && f);
    if (!buf || !f)
        return;
    if (keep < n)
        n = keep;
    if (flip_at >= 0 && (size_t)flip_at < n)
        buf[flip_at] ^= (char)flip;
    CHECK(fwrite(buf, 1, n, f) == n);
    fclose(f);
    free(buf);
}

/* A few lookups on a fresh session of the dictionaries in dir: each ends with Rubi's error or a result, nothing stays
 * open after the close, and an error's body is Rubi's error text. Returns the first nonzero rc (0: none). */
static int lookups(const char *dir, const char *names)
{
    static const char *const texts[] = {"今日は学校へ行って、それから図書館で本を読んだ。", "食べられなかったケーキ",
                                        "なぎさが来た。", "桜の花びら"};
    VjoConfig cfg;
    RubiDict d;
    VjoArena ba;
    VjoStyled body;
    RubiDictStyle st = {16, 12, 1, 0, 1};
    int first = 0;
    config(&cfg, dir, names);
    vjo_arena_init(&ba, body_mem[0], sizeof(body_mem[0]));
    CHECK(vjo_styled_init(&body, &ba, VJO_BODY_UNITS, VJO_BODY_SPANS) == 0);
    CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
    for (unsigned i = 0; i < sizeof(texts) / sizeof(texts[0]); i++) {
        RubiDictLookup l;
        size_t len = strlen(texts[i]);
        for (size_t at = 0; at < len; at += 9) {
            int rc = rubi_dict_lookup(&d, texts[i], i + 1, at, &l);
            CHECK(rc == VJO_OK || rc == VJO_E_LOCAL_FORMAT || rc == VJO_E_LOCAL_IO || rc == VJO_E_TOO_LARGE ||
                  rc == VJO_E_OOM);
            CHECK(rubi_dict_io_open_files(&d.io) <= 2);
            body.len = 0;
            body.n_spans = 0;
            body.truncated = 0;
            rubi_dict_body(&d, &body, &st);
            CHECK(body.len > 0);
            if (rc == VJO_E_LOCAL_FORMAT) /* Rubi's text (core/client.c vjo_err_text) */
                CHECK(body.text[0] == 'I' && body.text[1] == 'n' && body.text[2] == 'v');
            if (rc && !first)
                first = rc;
        }
    }
    rubi_dict_close(&d);
    CHECK(rubi_dict_io_open_files(&d.io) == 0);
    CHECK(fake_sceio.open_now == 0);
    return first;
}

static void test_damage(void)
{
    char src_w[600], src_n[600], dict[600], dst_w[700], dst_n[700];
    struct stat st;
    size_t size;
    int formats = 0, variants = 0;
    snprintf(src_w, sizeof(src_w), "%sdict/plaintext.vjdict", data_dir);
    snprintf(src_n, sizeof(src_n), "%sdict/vndb-names.vjdict", data_dir);
    snprintf(dict, sizeof(dict), "%sdict", tmp_dir);
    mkdir(dict, 0700);
    snprintf(dst_w, sizeof(dst_w), "%s/plaintext.vjdict", dict);
    snprintf(dst_n, sizeof(dst_n), "%s/vndb-names.vjdict", dict);
    CHECK(stat(src_w, &st) == 0);
    size = (size_t)st.st_size;
    fake_sceio_reset();
    copy_file(src_n, dst_n, SIZE_MAX, -1, 0);
    /* the undamaged copy works */
    copy_file(src_w, dst_w, SIZE_MAX, -1, 0);
    CHECK(lookups(tmp_dir, "plaintext.vjdict,vndb-names.vjdict") == 0);
    /* truncated: at the header, page 0, the index pages, the data, the key filter */
    {
        const size_t cuts[] = {0, 1, 7, 63, 64, 127, 255, 256, 4095, 4096, 4097, 8191, 8192, 12288, size / 2,
                               size - 4097, size - 4096, size - 1};
        for (unsigned i = 0; i < sizeof(cuts) / sizeof(cuts[0]); i++) {
            int rc;
            copy_file(src_w, dst_w, cuts[i], -1, 0);
            rc = lookups(tmp_dir, "plaintext.vjdict,vndb-names.vjdict");
            CHECK(rc == VJO_E_LOCAL_FORMAT); /* the header's file size no longer matches */
            formats += rc == VJO_E_LOCAL_FORMAT;
            variants++;
        }
    }
    /* one byte of the header and page 0's fields (every bit of each of the first 256 bytes, one bit at a time would be
     * 2,048 runs: every byte with two patterns) */
    for (long at = 0; at < 256; at++) {
        for (int k = 0; k < 2; k++) {
            int rc;
            copy_file(src_w, dst_w, SIZE_MAX, at, k ? 0x80 : 0x01);
            rc = lookups(tmp_dir, "plaintext.vjdict,vndb-names.vjdict");
            formats += rc == VJO_E_LOCAL_FORMAT;
            variants++;
        }
    }
    /* a byte every 61 bytes over the rest of the file: index pages, key groups, postings, payloads, the filter */
    for (long at = 256; at < (long)size; at += 61) {
        copy_file(src_w, dst_w, SIZE_MAX, at, 0xA5);
        lookups(tmp_dir, "plaintext.vjdict,vndb-names.vjdict");
        variants++;
    }
    /* the names file damaged too */
    copy_file(src_w, dst_w, SIZE_MAX, -1, 0);
    for (long at = 0; at < 65536; at += 509) {
        copy_file(src_n, dst_n, SIZE_MAX, at, 0x5A);
        lookups(tmp_dir, "plaintext.vjdict,vndb-names.vjdict");
        variants++;
    }
    copy_file(src_n, dst_n, 100, -1, 0);
    CHECK(lookups(tmp_dir, "plaintext.vjdict,vndb-names.vjdict") == VJO_E_LOCAL_FORMAT);
    printf("  damaged files: %d variants, %d refused as a format error, no crash, nothing left open\n", variants,
           formats);
    CHECK(formats > 256);
    unlink(dst_w);
    unlink(dst_n);
    rmdir(dict);
}

/* The body with config.ini warnings and the long entry: the warnings keep their room at their longest and stay whole,
 * the definition is clipped with Rubi's mark, its kanji lines kept (audit-rubipsp-dict finding 2). */
static void test_warnings_room(void)
{
    VjoConfig cfg;
    RubiDict d;
    RubiDictLookup l;
    VjoArena ba;
    VjoStyled body;
    RubiDictStyle st = {16, 12, 1, 0, 1};
    static char shown[16384];
    size_t n = 0;
    config(&cfg, data_dir, "plaintext.vjdict,vndb-names.vjdict");
    cfg.n_warnings = VJO_CONFIG_MAX_WARNINGS;
    for (int i = 0; i < VJO_CONFIG_MAX_WARNINGS; i++) {
        memset(cfg.warnings[i], 'a' + i, sizeof(cfg.warnings[i]) - 1);
        cfg.warnings[i][sizeof(cfg.warnings[i]) - 1] = 0;
    }
    fake_sceio_reset();
    CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
    CHECK(rubi_dict_lookup(&d, "長文", 1, 0, &l) == VJO_OK && l.found);
    vjo_arena_init(&ba, body_mem[0], sizeof(body_mem[0]));
    CHECK(vjo_styled_init(&body, &ba, VJO_BODY_UNITS, VJO_BODY_SPANS) == 0);
    rubi_dict_body(&d, &body, &st);
    CHECK(!body.truncated && body.len <= VJO_BODY_UNITS);
    /* the body as UTF-8, BMP only here */
    for (uint32_t i = 0; i < body.len && n + 4 < sizeof(shown); i++) {
        uint32_t cp = body.text[i];
        if (cp < 0x80) {
            shown[n++] = (char)cp;
        } else if (cp < 0x800) {
            shown[n++] = (char)(0xC0 | cp >> 6);
            shown[n++] = (char)(0x80 | (cp & 0x3F));
        } else {
            shown[n++] = (char)(0xE0 | cp >> 12);
            shown[n++] = (char)(0x80 | (cp >> 6 & 0x3F));
            shown[n++] = (char)(0x80 | (cp & 0x3F));
        }
    }
    shown[n] = 0;
    CHECK(strstr(shown, "…") != NULL);                                          /* clipped */
    CHECK(strstr(shown, "長=long") && strstr(shown, "文=sentence"));            /* its kanji lines whole */
    for (int i = 0; i < VJO_CONFIG_MAX_WARNINGS; i++) {                         /* every warning whole */
        char line[128];
        snprintf(line, sizeof(line), "config.ini: %s", cfg.warnings[i]);
        CHECK(strstr(shown, line) != NULL);
    }
    {
        char last[128];
        snprintf(last, sizeof(last), "config.ini: %s", cfg.warnings[VJO_CONFIG_MAX_WARNINGS - 1]);
        CHECK(n >= strlen(last) && !strcmp(shown + n - strlen(last), last)); /* the body ends with the last one */
    }
    rubi_dict_close(&d);
    CHECK(fake_sceio.open_now == 0);
}

static void test_faults(void)
{
    VjoConfig cfg;
    RubiDict d;
    RubiDictLookup l, ref;
    const char *text = "食べられなかったケーキは、冷蔵庫にしまっておこう。";
    char name[64];
    int stacked_failures = 0;
    config(&cfg, data_dir, "plaintext.vjdict,vndb-names.vjdict");
    /* the reference: no fault, a fresh session */
    fake_sceio_reset();
    CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
    CHECK(rubi_dict_lookup(&d, text, 1, 0, &ref) == VJO_OK && ref.found);
    rubi_dict_close(&d);
    CHECK(ref.io.reads > 4);
    /* the k-th read fails: an I/O error, the session closed, then the next lookup opens it again and works. A read
     * of the other dictionaries' entries that fails leaves them out and keeps the shown one (core/client.c
     * stack_pages: "More entries omitted"), as on the Vita; the session is closed all the same. */
    for (int k = 1; k <= (int)ref.io.reads + 2; k++) {
        fake_sceio_reset();
        CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
        fake_sceio.fail_read_at = k;
        rubi_dict_lookup(&d, text, 1, 0, &l);
        if (k <= (int)ref.io.reads) {
            const VjoEntryList *e = rubi_dict_entries(&d);
            CHECK(l.rc == VJO_E_LOCAL_IO || (l.rc == VJO_OK && e && e->more_omitted && l.match_end == ref.match_end));
            if (l.rc == VJO_OK)
                stacked_failures++;
            CHECK(rubi_dict_io_open_files(&d.io) == 0); /* Rubi closes the session after an I/O error */
        } else {
            CHECK(l.rc == VJO_OK && l.match_end == ref.match_end);
        }
        fake_sceio.fail_read_at = 0;
        CHECK(rubi_dict_lookup(&d, text, 1, 0, &l) == VJO_OK && l.found && l.match_end == ref.match_end);
        rubi_dict_close(&d);
        CHECK(fake_sceio.open_now == 0);
    }
    printf("  a failing read: %u reads, %d of them in the stacked entries' reads\n", (unsigned)ref.io.reads,
           stacked_failures);
    /* a failing seek */
    fake_sceio_reset();
    CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
    fake_sceio.fail_seek_at = 1;
    CHECK(rubi_dict_lookup(&d, text, 1, 0, &l) == VJO_E_LOCAL_IO);
    rubi_dict_close(&d);
    CHECK(fake_sceio.open_now == 0);
    /* short reads: the same result, more kernel reads */
    fake_sceio_reset();
    fake_sceio.short_reads = 1;
    CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
    CHECK(rubi_dict_lookup(&d, text, 1, 0, &l) == VJO_OK && l.found && l.match_end == ref.match_end);
    CHECK(l.io.reads == ref.io.reads && fake_sceio.reads > (int)ref.io.reads);
    rubi_dict_close(&d);
    /* one descriptor only: the second dictionary cannot open; nothing stays open */
    fake_sceio_reset();
    fake_sceio.max_open = 1;
    CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
    CHECK(rubi_dict_lookup(&d, text, 1, 0, &l) == VJO_E_LOCAL_IO);
    CHECK(fake_sceio.open_now == 0);
    rubi_dict_close(&d);
    /* the slots of ui/dict_io.c: eleven configured files would be more than it has; Rubi allows eight */
    fake_sceio_reset();
    CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
    CHECK(rubi_dict_missing(&d, name, sizeof(name)) == 0 && name[0] == 0);
    rubi_dict_close(&d);
    /* missing files: the overlay's message, and Rubi's error at a lookup */
    {
        VjoConfig none;
        VjoArena ba;
        VjoStyled body;
        RubiDictStyle st = {16, 12, 1, 0, 1};
        char text16[128] = "";
        config(&none, "/nonexistent/rubi/", "plaintext.vjdict,vndb-names.vjdict");
        fake_sceio_reset();
        CHECK(rubi_dict_open(&d, block, sizeof(block), &none) == VJO_OK);
        CHECK(rubi_dict_missing(&d, name, sizeof(name)) == 2 && !strcmp(name, "plaintext.vjdict"));
        CHECK(rubi_dict_lookup(&d, text, 1, 0, &l) == VJO_E_LOCAL_IO && !l.found);
        vjo_arena_init(&ba, body_mem[0], sizeof(body_mem[0]));
        CHECK(vjo_styled_init(&body, &ba, VJO_BODY_UNITS, VJO_BODY_SPANS) == 0);
        rubi_dict_body(&d, &body, &st);
        for (uint32_t i = 0; i < body.len && i < 20; i++)
            text16[i] = (char)body.text[i];
        CHECK(!strncmp(text16, "Cannot read local di", 20)); /* Rubi's text for VJO_E_LOCAL_IO */
        rubi_dict_close(&d);
        /* names that are no .vjdict list */
        config(&none, data_dir, "../secret.vjdict");
        CHECK(rubi_dict_open(&d, block, sizeof(block), &none) == VJO_OK);
        CHECK(rubi_dict_missing(&d, name, sizeof(name)) == -1);
        CHECK(rubi_dict_lookup(&d, text, 1, 0, &l) == VJO_E_LOCAL_IO);
        rubi_dict_close(&d);
        CHECK(fake_sceio.open_now == 0);
    }
    /* the text and the cursor */
    {
        static char big[VJO_LOCAL_MAX_TEXT + 8];
        memset(big, 'a', sizeof(big) - 1);
        big[sizeof(big) - 1] = 0;
        fake_sceio_reset();
        CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
        CHECK(rubi_dict_lookup(&d, big, 1, 0, &l) == VJO_E_TOO_LARGE);
        CHECK(rubi_dict_lookup(&d, text, 2, 1, &l) == VJO_E_PARSE); /* inside 食's three bytes */
        CHECK(rubi_dict_lookup(&d, text, 2, strlen(text), &l) == VJO_OK && !l.found && l.io.reads == 0);
        CHECK(rubi_dict_lookup(&d, "", 3, 0, &l) == VJO_OK && !l.found);
        rubi_dict_close(&d);
        /* a block that is too small or misaligned; then every call on the unopened d is safe, the log line too
         * (audit-rubipsp-dict finding 1: it read d->cfg) */
        CHECK(rubi_dict_open(&d, block, 16 * 1024, &cfg) == VJO_E_OOM);
        CHECK(rubi_dict_open(&d, block + 4, sizeof(block) - 8, &cfg) == VJO_E_OOM);
        CHECK(rubi_dict_lookup(&d, text, 4, 0, &l) == VJO_E_PARSE && !l.found);
        {
            char line[256];
            VjoArena ba;
            VjoStyled body;
            RubiDictStyle st = {16, 12, 1, 0, 1};
            int n = rubi_dict_log_line(&d, &l, line, sizeof(line));
            CHECK(n > 0 && (size_t)n == strlen(line) && strstr(line, "not open") && strstr(line, "rc=-104"));
            CHECK(rubi_dict_missing(&d, name, sizeof(name)) == -1 && !rubi_dict_entries(&d) && !rubi_dict_platform(&d));
            vjo_arena_init(&ba, body_mem[0], sizeof(body_mem[0]));
            CHECK(vjo_styled_init(&body, &ba, VJO_BODY_UNITS, VJO_BODY_SPANS) == 0);
            rubi_dict_body(&d, &body, &st);
            CHECK(body.len == 0);
            /* and after a close */
            CHECK(rubi_dict_open(&d, block, sizeof(block), &cfg) == VJO_OK);
            CHECK(rubi_dict_lookup(&d, text, 5, 0, &l) == VJO_OK && l.found);
            rubi_dict_close(&d);
            CHECK(rubi_dict_lookup(&d, text, 5, 0, &l) == VJO_E_PARSE);
            n = rubi_dict_log_line(&d, &l, line, sizeof(line));
            CHECK(n > 0 && strstr(line, "not open"));
            CHECK(rubi_dict_missing(&d, name, sizeof(name)) == -1 && !rubi_dict_entries(&d) && !rubi_dict_platform(&d));
            body.len = 0;
            body.n_spans = 0;
            /* a warning in cfg: the closed d must not read cfg any more (dict.h: valid until the close) */
            cfg.n_warnings = 1;
            snprintf(cfg.warnings[0], sizeof(cfg.warnings[0]), "x");
            rubi_dict_body(&d, &body, &st);
            CHECK(body.len == 0);
            cfg.n_warnings = 0;
            {
                /* the readings on a closed dictionary: refused, nothing read */
                static uint64_t store[8192 / 8];
                RubiReadings *r = (RubiReadings *)store;
                RubiReadingsStep step;
                CHECK(rubi_readings_plan(r, sizeof(store), text, strlen(text), 0) == 0);
                CHECK(rubi_readings_step(r, &d, text, scratch, sizeof(scratch), NULL, NULL, &step) == VJO_E_PARSE);
                CHECK(!rubi_readings_done(r) && fake_sceio.open_now == 0);
            }
            /* a line cut at its buffer: the bytes written */
            CHECK(rubi_dict_log_line(&d, &l, line, 8) == 7 && strlen(line) == 7);
            CHECK(rubi_dict_log_line(&d, &l, line, 0) == 0);
        }
        CHECK(fake_sceio.open_now == 0);
    }
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_dict DATA_DIR CASES_TSV\n");
        return 2;
    }
    snprintf(data_dir, sizeof(data_dir), "%s%s", argv[1], argv[1][strlen(argv[1]) - 1] == '/' ? "" : "/");
    snprintf(cases_path, sizeof(cases_path), "%s", argv[2]);
    snprintf(tmp_dir, sizeof(tmp_dir), "%s", "/tmp/rubi-test-dict-XXXXXX");
    if (!mkdtemp(tmp_dir))
        return 2;
    strcat(tmp_dir, "/");
    test_cases();
    test_parity();
    test_warnings_room();
    test_faults();
    test_damage();
    tmp_dir[strlen(tmp_dir) - 1] = 0;
    rmdir(tmp_dir);
    for (int i = 0; i < n_logged; i++)
        free(logged[i]);
    DONE();
}
