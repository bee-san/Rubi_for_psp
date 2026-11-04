/* core/probe.c never reads a missing partition's free size on a PSP (the firmware would crash: design §2), and
 * detects PPSSPP only when both signs are there. */
#include <string.h>
#include "check.h"
#include "rubi_probe.h"

typedef struct {
    int exists[13];      /* partitions the fake firmware has */
    int has_query;       /* 0: PPSSPP (no sceKernelQueryMemoryPartitionInfo) */
    int free_calls_on_missing;
    int free_calls;
    int lines;
    char last[200];
} Fake;

static int q(void *c, int pid, uint32_t *start, uint32_t *size, uint32_t *attr)
{
    Fake *f = c;
    if (!f->has_query)
        return (int)0x8002013A;
    if (pid < 1 || pid > 12 || !f->exists[pid])
        return (int)0x800200D6;
    *start = 0x08000000u + (uint32_t)pid * 0x100000u;
    *size = 0x100000u;
    *attr = pid >= 8 ? 12u : 15u;
    return 0;
}

static int32_t tf(void *c, int pid)
{
    Fake *f = c;
    f->free_calls++;
    if (pid < 1 || pid > 12 || !f->exists[pid]) {
        f->free_calls_on_missing++;
        return f->has_query ? 0 : (int32_t)0x800200D2; /* hardware would crash here; PPSSPP returns an error */
    }
    return 0x80000;
}

static int32_t mf(void *c, int pid) { return tf(c, pid); }

static void ln(void *c, const char *t)
{
    Fake *f = c;
    f->lines++;
    strncpy(f->last, t, sizeof(f->last) - 1);
}

int main(void)
{
    Fake f;
    RubiProbeOps o = {q, tf, mf, ln, &f};
    int i;
    /* a 64 MB PSP: 1-6, 8, 9, 11, 12 exist; 7 and 10 do not */
    memset(&f, 0, sizeof(f));
    f.has_query = 1;
    for (i = 1; i <= 12; i++)
        f.exists[i] = i != 7 && i != 10;
    CHECK(!rubi_probe_is_ppsspp(&o, 0));
    CHECK(!rubi_probe_is_ppsspp(&o, 29));
    rubi_probe(&o, 0, "start");
    CHECK(f.free_calls_on_missing == 0 && f.lines == RUBI_PROBE_PARTITIONS);
    CHECK(f.free_calls == 2 * RUBI_PROBE_PARTITIONS);
    /* a PSP-1000: 8, 9 and 11 are missing too */
    memset(&f, 0, sizeof(f));
    f.has_query = 1;
    for (i = 1; i <= 6; i++)
        f.exists[i] = 1;
    rubi_probe(&o, 0, "start");
    CHECK(f.free_calls_on_missing == 0 && f.lines == RUBI_PROBE_PARTITIONS);
    CHECK(f.free_calls == 2 * 4); /* 1, 2, 4, 5 only */
    CHECK(strstr(f.last, "p11: none") != NULL);
    /* PPSSPP: no query, no argp: detected, and the free-size calls (which return errors there) are used */
    memset(&f, 0, sizeof(f));
    for (i = 1; i <= 6; i++)
        f.exists[i] = 1;
    f.exists[8] = 1;
    CHECK(rubi_probe_is_ppsspp(&o, 0));
    CHECK(!rubi_probe_is_ppsspp(&o, 30)); /* a CFW passes its path: never PPSSPP */
    rubi_probe(&o, 1, "start");
    CHECK(f.lines == RUBI_PROBE_PARTITIONS && strstr(f.last, "p11: none (0x800200d2)") != NULL);
    /* the distinct partitions only */
    CHECK(rubi_probe_partitions[0] == 1 && rubi_probe_partitions[RUBI_PROBE_PARTITIONS - 1] == 11);
    for (i = 0; i < RUBI_PROBE_PARTITIONS; i++)
        CHECK(rubi_probe_partitions[i] != 7 && rubi_probe_partitions[i] != 10 && rubi_probe_partitions[i] != 12);
    DONE();
}
