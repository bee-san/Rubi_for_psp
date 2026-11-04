/* core/dprobe.c: probe.txt's record and its skip rule, the timing statistics and rate, the nub's figures and the
 * frame test's colour bars. */
#include <string.h>
#include "check.h"
#include "rubi_dprobe.h"

int main(void)
{
    RubiProbeRecord r, prev, next;
    char buf[RUBI_PROBE_RECORD_BYTES + 1];
    uint32_t v[64], s;
    RubiStats st;
    RubiNub nub;
    char line[200];
    uint16_t px[16 * 9];
    int i, n;

    /* slots and names */
    CHECK(rubi_probe_slot(1) == 0 && rubi_probe_slot(8) == 1 && rubi_probe_slot(9) == 2 && rubi_probe_slot(11) == 3);
    CHECK(rubi_probe_slot(2) == -1 && rubi_probe_slot(10) == -1);
    CHECK(strcmp(rubi_probe_step_name(RUBI_STEP_LOAD + rubi_probe_slot(9)), "load p9") == 0);
    CHECK(strcmp(rubi_probe_step_name(RUBI_STEP_THREAD + rubi_probe_slot(11)), "thread p11") == 0);
    CHECK(strcmp(rubi_probe_step_name(RUBI_STEP_FRAME), "frame") == 0 && rubi_probe_step_name(99)[0] == '?');
    CHECK(strcmp(rubi_probe_step_name(RUBI_STEP_NUB), "nub") == 0 && rubi_probe_step_name(-1)[0] == '?');

    /* the record: fixed 64 B, in place, round trip */
    r.run = 3;
    r.step = RUBI_STEP_LOAD + 2;
    r.skip = 0x104;
    CHECK(rubi_probe_record_format(&r, buf) == RUBI_PROBE_RECORD_BYTES);
    buf[RUBI_PROBE_RECORD_BYTES] = 0;
    CHECK(strncmp(buf, "rubiprobe1 run=3 step=6 skip=0x104 ", 35) == 0 && buf[63] == '\n' && strlen(buf) == 64);
    memset(&prev, 0, sizeof(prev));
    CHECK(rubi_probe_record_parse(buf, RUBI_PROBE_RECORD_BYTES, &prev) == 0);
    CHECK(prev.run == 3 && prev.step == 6 && prev.skip == 0x104);
    CHECK(rubi_probe_record_parse("rubiprobe1 run=1 step=0 skip=0x0\n", 33, &prev) == 0 && prev.run == 1);
    CHECK(rubi_probe_record_parse("rubiprobe1 run=1 step=0 skip=0xABC", 34, &prev) == 0 && prev.skip == 0xABC);
    /* not records: another magic, junk after the fields, a step out of range, an overflow, truncation, empty */
    CHECK(rubi_probe_record_parse("rubiprobe2 run=1 step=0 skip=0x0\n", 33, &prev) < 0);
    CHECK(rubi_probe_record_parse("rubiprobe1 run=1 step=0 skip=0x0 x\n", 35, &prev) < 0);
    CHECK(rubi_probe_record_parse("rubiprobe1 run=1 step=12 skip=0x0\n", 34, &prev) < 0);
    CHECK(rubi_probe_record_parse("rubiprobe1 run=99999999999 step=0 skip=0x0\n", 43, &prev) < 0);
    CHECK(rubi_probe_record_parse("rubiprobe1 run=1 step=0 skip=0x", 31, &prev) < 0);
    CHECK(rubi_probe_record_parse("rubiprobe1 run=1 step=", 22, &prev) < 0);
    CHECK(rubi_probe_record_parse("", 0, &prev) < 0 && rubi_probe_record_parse(NULL, 5, &prev) < 0);
    /* n bounds the read: a record cut by n is not a record */
    CHECK(rubi_probe_record_parse("rubiprobe1 run=1 step=0 skip=0x0\n", 20, &prev) < 0);

    /* the skip rule: a step left running is skipped from the next run on; finished runs keep the mask */
    CHECK(rubi_probe_record_next(NULL, &next) == RUBI_STEP_NONE && next.run == 1 && next.skip == 0 && next.step == 0);
    prev.run = 1;
    prev.step = RUBI_STEP_LOAD + 2; /* "load p9" was running when the PSP stopped */
    prev.skip = 0;
    CHECK(rubi_probe_record_next(&prev, &next) == RUBI_STEP_LOAD + 2 && next.run == 2 && next.step == RUBI_STEP_NONE);
    CHECK(rubi_probe_step_skipped(&next, RUBI_STEP_LOAD + 2) && !rubi_probe_step_skipped(&next, RUBI_STEP_LOAD + 3));
    CHECK(!rubi_probe_step_skipped(&next, RUBI_STEP_NONE) && !rubi_probe_step_skipped(&next, 40));
    prev = next; /* that run finished */
    CHECK(rubi_probe_record_next(&prev, &next) == RUBI_STEP_NONE && next.run == 3 &&
          rubi_probe_step_skipped(&next, RUBI_STEP_LOAD + 2));
    prev.run = 0xFFFFFFFFu;
    prev.step = 0;
    CHECK(rubi_probe_record_next(&prev, &next) == RUBI_STEP_NONE && next.run == 0xFFFFFFFFu);

    /* statistics: nearest rank on 64 samples */
    for (i = 0; i < 64; i++)
        v[i] = (uint32_t)(64 - i) * 100u; /* 6400 .. 100 */
    rubi_stats(v, 64, &st);
    CHECK(st.n == 64 && st.min == 100 && st.max == 6400 && v[0] == 100 && v[63] == 6400);
    CHECK(st.p50 == 3200 && st.p90 == 5800 && st.mean == 3250);
    v[0] = 7;
    rubi_stats(v, 1, &st);
    CHECK(st.min == 7 && st.p50 == 7 && st.p90 == 7 && st.max == 7 && st.mean == 7);
    rubi_stats(v, 0, &st);
    CHECK(st.n == 0 && st.max == 0);
    v[0] = 0xFFFFFFF0u;
    v[1] = 0xFFFFFFF0u;
    rubi_stats(v, 2, &st);
    CHECK(st.mean == 0xFFFFFFFFu / 2u); /* the sum saturates instead of wrapping */

    /* the rate in KiB/s, in 32-bit arithmetic */
    CHECK(rubi_rate_kibps(1048576u, 1000000u) == 1024u);
    CHECK(rubi_rate_kibps(1048576u, 400000u) == 2560u);
    CHECK(rubi_rate_kibps(1048576u, 0) == 0);
    CHECK(rubi_rate_kibps(157298688u, 60000000u) == 2560u); /* 153,612 KiB in 60 s: the big-number path */
    CHECK(rubi_rate_kibps(157298688u, 500u) == 0xFFFFFFFFu);

    /* the LCG: reproducible, and the offsets cover the pages */
    s = 0x52554249u;
    n = 0;
    for (i = 0; i < 64; i++) {
        uint32_t page = (rubi_lcg_next(&s) >> 8) % 38403u;
        if (page >= 19201u)
            n++;
    }
    CHECK(n > 16 && n < 48); /* both halves of the file are read */
    s = 1;
    CHECK(rubi_lcg_next(&s) == 1015568748u && s == 1015568748u);

    /* the nub */
    rubi_nub_init(&nub);
    CHECK(rubi_nub_max_offset(&nub) == -1);
    rubi_nub_line(&nub, 3000, line, sizeof(line));
    CHECK(strstr(line, "no samples in 3000 ms") != NULL);
    rubi_nub_add(&nub, 126, 130, 0);
    rubi_nub_add(&nub, 131, 128, 0x8000);
    rubi_nub_add(&nub, 128, 121, 0);
    CHECK(nub.n == 3 && nub.min_x == 126 && nub.max_x == 131 && nub.min_y == 121 && nub.max_y == 130);
    CHECK(rubi_nub_max_offset(&nub) == 7 && nub.buttons == 0x8000);
    rubi_nub_line(&nub, 3010, line, sizeof(line));
    CHECK(strstr(line, "3 samples in 3010 ms, x 126-131 mean 128, y 121-130 mean 126, at most 7 from the centre") !=
          NULL);
    CHECK(strstr(line, "buttons 0x00008000") != NULL);

    /* the bars: eight colours across or down, inside w x h only */
    for (i = 0; i < 16 * 9; i++)
        px[i] = 0x1234;
    rubi_bars565(px, 16, 8, 8, 1);
    for (i = 0; i < 8; i++)
        CHECK(px[i] == rubi_bar_colours[i] && px[7 * 16 + i] == rubi_bar_colours[i]);
    CHECK(px[8] == 0x1234 && px[15] == 0x1234 && px[8 * 16] == 0x1234); /* the rest of the stride, the next row */
    rubi_bars565(px, 16, 8, 8, 0);
    for (i = 0; i < 8; i++)
        CHECK(px[i * 16] == rubi_bar_colours[i] && px[i * 16 + 7] == rubi_bar_colours[i]);
    rubi_bars565(px, 4, 8, 8, 0); /* a stride narrower than the width: refused, nothing written */
    CHECK(px[0] == rubi_bar_colours[0] && px[8 * 16] == 0x1234);
    CHECK(rubi_bar_colours[0] == 0xFFFF && rubi_bar_colours[5] == 0xF800 && rubi_bar_colours[7] == 0x0000);
    DONE();
}
