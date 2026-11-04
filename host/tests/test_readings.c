/* Readings over the page's kanji, range by range (ui/readings.c, docs/design.md §8), on the test dictionaries:
 *
 *   test_readings DATA_DIR CASES_TSV
 *
 * - where the ranges are cut: after each sentence's end and each line break that does not join, at a clause of a long
 *   sentence, never at a joined line break, never where cutting would change how Rubi joins a line break inside the
 *   range (vjo_sentence_rubies reads text[0, to) only);
 * - the ranges' readings are the whole text's (one vjo_sentence_rubies call over [0, len)), on every readings case;
 * - a range stopped at its k-th lookup (Rubi's `stopped`) stays pending and, computed again, gives the same readings,
 *   for every k;
 * - the store: a copy into fewer bytes keeps whole finished ranges; the rest are pending and computed again; a store is
 *   used only for its own text; too little scratch fails cleanly. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "dict.h"
#include "fake_sceio.h"
#include "readings.h"
#include "sentence_reading.h"

static uint8_t block[RUBI_DICT_BLOCK] __attribute__((aligned(16)));
static uint8_t scratch[VJO_READINGS_SCRATCH] __attribute__((aligned(16)));
static uint64_t store_mem[8192 / 8], small_mem[1024 / 8];
static char data_dir[512], cases_path[512];
static VjoConfig cfg;
static RubiDict dict;

static void open_dict(void)
{
    memset(&cfg, 0, sizeof(cfg));
    snprintf(cfg.local_dictionaries, sizeof(cfg.local_dictionaries), "plaintext.vjdict,vndb-names.vjdict");
    cfg.names_first = VJO_NAMES_DEFAULT;
    CHECK(rubi_dict_set_dir(&cfg, data_dir) == 0);
    CHECK(rubi_dict_open(&dict, block, sizeof(block), &cfg) == VJO_OK);
}

/* "base[kana] ..." of the store's readings */
static void shown(const RubiReadings *r, const char *text, char *out, size_t cap)
{
    RubiReadingsIter it;
    RubiReading rd;
    size_t n = 0;
    out[0] = 0;
    rubi_readings_iter(&it, r);
    while (rubi_readings_next(&it, &rd))
        n += (size_t)snprintf(out + n, cap - n, "%s%.*s[%.*s]", n ? " " : "", (int)(rd.end - rd.start),
                              text + rd.start, (int)rd.kana_len, rd.kana);
}

/* The whole text's readings in one call, the same form. */
static int whole(const char *text, char *out, size_t cap)
{
    static VjoRuby rb[512];
    static uint8_t keep_mem[32 * 1024];
    VjoArena a, keep;
    VjoPlatform p = *rubi_dict_platform(&dict);
    size_t n = 0;
    int k;
    p.local_text_generation = 0;
    vjo_arena_init(&a, scratch, sizeof(scratch));
    vjo_arena_init(&keep, keep_mem, sizeof(keep_mem));
    k = vjo_sentence_rubies(&keep, &a, &p, &cfg, NULL, text, 0, strlen(text), rb, 512, NULL);
    out[0] = 0;
    for (int i = 0; i < k; i++)
        n += (size_t)snprintf(out + n, cap - n, "%s%.*s[%.*s]", n ? " " : "", (int)(rb[i].end - rb[i].start),
                              text + rb[i].start, (int)rb[i].reading_len, rb[i].reading);
    return k;
}

static int run_all(RubiReadings *r, const char *text, int (*stopped)(void *), void *ud, int *cancels)
{
    RubiReadingsStep s;
    int rc = 0;
    for (int guard = 0; guard < 512; guard++) {
        rubi_readings_step(r, &dict, text, scratch, sizeof(scratch), stopped, ud, &s);
        if (s.rc == VJO_E_CANCELLED) {
            if (cancels)
                (*cancels)++;
            continue;
        }
        if (s.rc)
            rc = s.rc;
        if (s.range < 0)
            break;
    }
    CHECK(rubi_readings_done(r));
    return rc;
}

/* Expected cuts: the ranges' texts joined by '|'. */
static void cuts(const char *text, int row_chars, const char *want)
{
    RubiReadings *r = (RubiReadings *)store_mem;
    char got[4096];
    size_t n = 0;
    CHECK(rubi_readings_plan(r, sizeof(store_mem), text, strlen(text), row_chars) == 0);
    got[0] = 0;
    for (int i = 0; i < r->n_ranges; i++)
        n += (size_t)snprintf(got + n, sizeof(got) - n, "%s%.*s", i ? "|" : "", (int)(r->ranges[i].to - r->ranges[i].from),
                              text + r->ranges[i].from);
    CHECK(!strcmp(got, want));
    if (strcmp(got, want))
        fprintf(stderr, "cuts of '%s': '%s', expected '%s'\n", text, got, want);
    /* the ranges cover the text, in order, without a gap */
    CHECK(r->n_ranges >= 1 && r->ranges[0].from == 0 && r->ranges[r->n_ranges - 1].to == strlen(text));
    for (int i = 1; i < r->n_ranges; i++)
        CHECK(r->ranges[i].from == r->ranges[i - 1].to);
}

static void test_plan(void)
{
    /* sentences: after 。！？ and a closing quote */
    cuts("今日は学校へ行って、それから図書館で本を読んだ。「明日も晴れるといいね」と彼女は言った。", 0,
         "今日は学校へ行って、それから図書館で本を読んだ。|「明日も晴れるといいね」|と彼女は言った。");
    cuts("本当？うん！そう。", 0, "本当？|うん！|そう。");
    /* a long sentence: also after a clause's 、 once a row (here 8 characters) is full */
    cuts("今日は学校へ行って、それから図書館で、本を読んで、帰った。", 8,
         "今日は学校へ行って、|それから図書館で、|本を読んで、帰った。");
    /* a speaker's name line does not join: a range; a wrapped line joins: no cut there (the lookup crosses it) */
    cuts("彼女\n今日は学校へ行って、それから図書\n館で本を読んだ。", 0,
         "彼女\n|今日は学校へ行って、それから図書\n館で本を読んだ。");
    /* a full line that is not the text's widest does not join (core/textjoin.h): a range ends after it */
    cuts("今日は学校へ行って、それから図書\n館で本を読んだ。それから図書館で本を読んで帰った。", 0,
         "今日は学校へ行って、それから図書\n|館で本を読んだ。|それから図書館で本を読んで帰った。");
    /* a break that joins in the whole text but not in the view up to a clause's space right after it (the line after
     * the break has no character before the cut): no cut there (joins_kept), the range keeps the whole text's join */
    cuts("今日は学校へ行って本\n 図書館で本を読んだ。", 8, "今日は学校へ行って本\n 図書館で本を読んだ。");
    /* nothing to cut */
    cuts("ケーキ", 0, "ケーキ");
    {
        RubiReadings *r = (RubiReadings *)store_mem;
        /* no kanji: nothing to look up, done at once */
        CHECK(rubi_readings_plan(r, sizeof(store_mem), "ケーキ。うん。", strlen("ケーキ。うん。"), 0) == 0);
        CHECK(r->n_ranges == 2 && r->ranges[0].state == RUBI_RANGE_EMPTY && rubi_readings_done(r));
        /* sizes */
        CHECK(rubi_readings_plan(r, sizeof(RubiReadings), "本", 3, 0) == -1);
        CHECK(rubi_readings_plan(r, 70000, "本", 3, 0) == -1);
    }
    {
        /* more cut points than ranges: the last range takes the rest */
        static char many[4000];
        RubiReadings *r = (RubiReadings *)store_mem;
        size_t n = 0;
        for (int i = 0; i < 100; i++)
            n += (size_t)snprintf(many + n, sizeof(many) - n, "本を読む。");
        CHECK(rubi_readings_plan(r, sizeof(store_mem), many, n, 0) == 0);
        CHECK(r->n_ranges == RUBI_READINGS_RANGES && r->ranges[RUBI_READINGS_RANGES - 1].to == n);
    }
}

static int stop_at, calls;
static int stop_once(void *ud)
{
    (void)ud;
    return ++calls == stop_at;
}

static void test_cases(void)
{
    FILE *f = fopen(cases_path, "r");
    char line[8192];
    int pages = 0;
    CHECK(f != NULL);
    if (!f)
        return;
    while (fgets(line, sizeof(line), f)) {
        RubiReadings *r = (RubiReadings *)store_mem;
        char text[VJO_LOCAL_MAX_TEXT + 1], ranges[8192], one[8192], again[8192], *fld[4], *p = line;
        size_t n = 0;
        int nf = 0, lookups;
        if (strncmp(line, "readings\t", 9))
            continue;
        line[strcspn(line, "\r\n")] = 0;
        while (nf < 4 && p) {
            fld[nf++] = p;
            p = strchr(p, '\t');
            if (p)
                *p++ = 0;
        }
        CHECK(nf >= 3);
        if (nf < 3)
            continue;
        for (const char *s = fld[2]; *s && n + 1 < sizeof(text); s++) {
            if (s[0] == '\\' && s[1] == 'n') {
                text[n++] = '\n';
                s++;
            } else {
                text[n++] = *s;
            }
        }
        text[n] = 0;
        pages++;
        /* range by range against the whole text */
        CHECK(rubi_readings_plan(r, sizeof(store_mem), text, n, 0) == 0);
        CHECK(run_all(r, text, NULL, NULL, NULL) == 0);
        shown(r, text, ranges, sizeof(ranges));
        CHECK(whole(text, one, sizeof(one)) >= 0);
        CHECK(!strcmp(ranges, one));
        if (strcmp(ranges, one))
            fprintf(stderr, "readings %s: ranges '%s', whole '%s'\n", fld[1], ranges, one);
        lookups = (int)r->lookups;
        /* stopped at its k-th lookup, for every k: the same readings once computed again */
        for (int k = 1; k <= lookups; k++) {
            int cancels = 0;
            CHECK(rubi_readings_plan(r, sizeof(store_mem), text, n, 0) == 0);
            stop_at = k;
            calls = 0;
            CHECK(run_all(r, text, stop_once, NULL, &cancels) == 0);
            CHECK(cancels == 1);
            shown(r, text, again, sizeof(again));
            CHECK(!strcmp(again, one));
        }
        /* a copy into 1 KiB keeps the finished ranges that fit; the rest are computed again */
        {
            RubiReadings *small = (RubiReadings *)small_mem;
            char part[8192];
            CHECK(rubi_readings_plan(r, sizeof(store_mem), text, n, 0) == 0);
            CHECK(run_all(r, text, NULL, NULL, NULL) == 0);
            CHECK(rubi_readings_copy(small, sizeof(small_mem), r) == 0);
            CHECK(rubi_readings_matches(small, text, n));
            shown(small, text, part, sizeof(part));
            CHECK(!strncmp(one, part, strlen(part))); /* a prefix of the readings */
            run_all(small, text, NULL, NULL, NULL);
            shown(small, text, part, sizeof(part));
            /* recomputed ranges whose readings no longer fit stay without them (OVERFLOW), so the copy's readings
             * are still a prefix */
            CHECK(!strncmp(one, part, strlen(part)));
        }
    }
    fclose(f);
    CHECK(pages >= 5);
}

/* The store's bounds (ui/readings.c keep_range, rubi_readings_copy) on heap blocks of exactly their size, so that
 * ASan sees a write past them (audit-rubipsp-dict finding 2). */
static void test_store_bounds(void)
{
    const char *one = "窓の外では、桜の花びらが静かに散っていた。"; /* one range, 66 B of readings */
    const char *page = "今日は学校へ行って、それから図書館で本を読んだ。「明日も晴れるといいね」と彼女は言った。"
                       "窓の外では、桜の花びらが静かに散っていた。";
    char want[4096], got[4096];
    size_t small = sizeof(RubiReadings) + 64, len = strlen(page);
    RubiReadings *r = malloc(small), *big = malloc(sizeof(RubiReadings) + 4096), *cut, *again;
    RubiReadingsIter it;
    RubiReading rd;
    CHECK(r && big);
    if (!r || !big)
        return;
    /* a range whose readings do not fit the pool: OVERFLOW, nothing written past the block, nothing shown */
    CHECK(rubi_readings_plan(r, small, one, strlen(one), 0) == 0 && r->n_ranges == 1);
    CHECK(run_all(r, one, NULL, NULL, NULL) == 0);
    CHECK(r->ranges[0].state == RUBI_RANGE_OVERFLOW && r->pool_used <= r->pool_size);
    rubi_readings_iter(&it, r);
    CHECK(!rubi_readings_next(&it, &rd));
    /* a page computed in a big store, copied into a small one that drops its last ranges (they are pending there),
     * then into a big one again, where they are computed again: the whole page's readings */
    CHECK(whole(page, want, sizeof(want)) > 0);
    CHECK(rubi_readings_plan(big, sizeof(RubiReadings) + 4096, page, len, 0) == 0);
    CHECK(run_all(big, page, NULL, NULL, NULL) == 0);
    shown(big, page, got, sizeof(got));
    CHECK(!strcmp(got, want) && big->n_ranges >= 3 && big->pool_used > 100);
    {
        size_t cap = sizeof(RubiReadings) + 100; /* room for the first ranges' readings, not the last's */
        int pending = 0;
        cut = malloc(cap);
        again = malloc(sizeof(RubiReadings) + 4096);
        CHECK(cut && again);
        if (cut && again) {
            CHECK(rubi_readings_copy(cut, cap, big) == 0);
            CHECK(cut->pool_used <= cut->pool_size && cut->pool_size == 100);
            for (int i = 0; i < cut->n_ranges; i++)
                pending += cut->ranges[i].state == RUBI_RANGE_PENDING;
            CHECK(pending >= 1 && !rubi_readings_done(cut));
            shown(cut, page, got, sizeof(got));
            CHECK(got[0] && !strncmp(want, got, strlen(got)) && strcmp(want, got)); /* a strict prefix */
            CHECK(rubi_readings_copy(again, sizeof(RubiReadings) + 4096, cut) == 0);
            CHECK(run_all(again, page, NULL, NULL, NULL) == 0);
            shown(again, page, got, sizeof(got));
            CHECK(!strcmp(got, want));
            /* a cap below the header: refused */
            CHECK(rubi_readings_copy(cut, sizeof(RubiReadings) - 1, big) == -1);
        }
        free(cut);
        free(again);
    }
    free(r);
    free(big);
}

static void test_misuse(void)
{
    RubiReadings *r = (RubiReadings *)store_mem;
    RubiReadingsStep s;
    const char *text = "今日は学校へ行った。";
    CHECK(rubi_readings_plan(r, sizeof(store_mem), text, strlen(text), 0) == 0);
    /* another text than the store's */
    CHECK(rubi_readings_step(r, &dict, "今日は学校へ行く。", scratch, sizeof(scratch), NULL, NULL, &s) == VJO_E_PARSE);
    CHECK(!rubi_readings_done(r));
    /* too little scratch: no room even for the readings */
    CHECK(rubi_readings_step(r, &dict, text, scratch, 64, NULL, NULL, &s) == VJO_E_OOM);
    CHECK(!rubi_readings_done(r));
    /* room for the readings but not for Rubi's lookups: Rubi's error, the range marked failed, never a crash */
    CHECK(rubi_readings_step(r, &dict, text, scratch, 16 * 1024, NULL, NULL, &s) == VJO_E_OOM);
    CHECK(r->ranges[0].state == RUBI_RANGE_FAILED && rubi_readings_done(r));
    /* a copy marks a failed range pending again */
    CHECK(rubi_readings_copy(small_mem, sizeof(small_mem), r) == 0);
    CHECK(((RubiReadings *)small_mem)->ranges[0].state == RUBI_RANGE_PENDING);
    /* a store that is not one */
    memset(small_mem, 0, sizeof(small_mem));
    CHECK(!rubi_readings_matches((RubiReadings *)small_mem, text, strlen(text)));
    CHECK(rubi_readings_copy(store_mem, sizeof(store_mem), (RubiReadings *)small_mem) == -1);
    /* the dictionary's own session is used and left open (the overlay closes it with the dictionary) */
    CHECK(rubi_dict_io_open_files(&dict.io) <= 2);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_readings DATA_DIR CASES_TSV\n");
        return 2;
    }
    snprintf(data_dir, sizeof(data_dir), "%s%s", argv[1], argv[1][strlen(argv[1]) - 1] == '/' ? "" : "/");
    snprintf(cases_path, sizeof(cases_path), "%s", argv[2]);
    fake_sceio_reset();
    open_dict();
    test_plan();
    test_cases();
    test_store_bounds();
    test_misuse();
    rubi_dict_close(&dict);
    CHECK(fake_sceio.open_now == 0);
    DONE();
}
