/* core/partition.c: which partitions each pool may use, the extra pool's candidate check on a PSP (design §3.4 step
 * 1), the partition of an address, and the probe's compact line (no free-size call for a missing partition). */
#include <string.h>
#include "check.h"
#include "rubi_ledger.h"
#include "rubi_partition.h"

typedef struct {
    RubiPartInfo p[RUBI_PART_IDS]; /* rc 0 = exists */
    int has_query;
    int free_calls_on_missing, free_calls;
} Fake;

static int q(void *c, int pid, uint32_t *start, uint32_t *size, uint32_t *attr)
{
    Fake *f = c;
    if (!f->has_query)
        return (int)0x8002013A;
    if (pid < 1 || pid >= RUBI_PART_IDS || f->p[pid].rc < 0)
        return (int)0x800200D6;
    *start = f->p[pid].start;
    *size = f->p[pid].size;
    *attr = f->p[pid].attr;
    return 0;
}

static int32_t tf(void *c, int pid)
{
    Fake *f = c;
    f->free_calls++;
    if (pid < 1 || pid >= RUBI_PART_IDS || f->p[pid].rc < 0 || f->p[pid].size == 0) {
        f->free_calls_on_missing++;
        return (int32_t)0x800200D2;
    }
    return (int32_t)(f->p[pid].size / 2);
}

static int32_t mf(void *c, int pid) { return tf(c, pid) - 256; }

static void ln(void *c, const char *t)
{
    (void)c;
    (void)t;
}

static void set(Fake *f, int pid, uint32_t start, uint32_t size, uint32_t attr)
{
    f->p[pid].rc = 0;
    f->p[pid].start = start;
    f->p[pid].size = size;
    f->p[pid].attr = attr;
}

/* A 64 MB PSP under ARK-4: P1 3 MiB, P2 24 MiB, P8 1 MiB at 0x0BB00000, P9 24 MiB at 0x0A000000, P11 4 MiB at
 * 0x0BC00000, the extra ones in the kernel segment [cited: design §2]. */
static void psp64(Fake *f)
{
    int i;
    memset(f, 0, sizeof(*f));
    for (i = 0; i < RUBI_PART_IDS; i++)
        f->p[i].rc = -1;
    f->has_query = 1;
    set(f, 1, 0x88000000u, 3u << 20, 15);
    set(f, 2, 0x08800000u, 24u << 20, 15);
    set(f, 4, 0x88300000u, 1u << 20, 15);
    set(f, 5, 0x08400000u, 4u << 20, 15);
    set(f, 8, 0x8BB00000u, 1u << 20, 12);
    set(f, 9, 0x8A000000u, 24u << 20, 12);
    set(f, 11, 0x8BC00000u, 4u << 20, 12);
}

int main(void)
{
    Fake f;
    RubiProbeOps o = {q, tf, mf, ln, &f};
    RubiPartInfo info, p2;
    int c[3], n;
    char line[200];

    /* the pools' partitions: never P2 for the kernel or extra pools, never P8/P10 under PPSSPP */
    CHECK(rubi_partition_ok_for_pool(RUBI_POOL_KERNEL, 1, 0) && !rubi_partition_ok_for_pool(RUBI_POOL_KERNEL, 2, 0));
    CHECK(rubi_partition_ok_for_pool(RUBI_POOL_GAME, 2, 0) && !rubi_partition_ok_for_pool(RUBI_POOL_GAME, 6, 0));
    CHECK(rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 9, 0) && rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 11, 0) &&
          rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 8, 0));
    CHECK(!rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 1, 0) && !rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 2, 0) &&
          !rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 6, 0) && !rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 10, 0));
    CHECK(rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 1, 1));
    CHECK(!rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 8, 1) && !rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 9, 1) &&
          !rubi_partition_ok_for_pool(RUBI_POOL_EXTRA, 10, 1));
    CHECK(!rubi_partition_ok_for_pool(7, 1, 0) && !rubi_partition_ok_for_pool(-1, 1, 1));

    n = rubi_extra_candidates(0, c);
    CHECK(n == 3 && c[0] == 9 && c[1] == 11 && c[2] == 8);
    n = rubi_extra_candidates(1, c);
    CHECK(n == 1 && c[0] == 1);

    /* the candidate check on a 64 MB PSP: P9, P11, P8 pass; P2's own memory and P1 (attribute 15) do not */
    psp64(&f);
    rubi_partition_check(&o, 2, NULL, &p2);
    CHECK(p2.rc == 0 && p2.size == (24u << 20));
    CHECK(rubi_partition_check(&o, 9, &p2, &info) == RUBI_PART_OK && info.attr == 12);
    CHECK(rubi_partition_check(&o, 11, &p2, &info) == RUBI_PART_OK);
    CHECK(rubi_partition_check(&o, 8, &p2, &info) == RUBI_PART_OK);
    CHECK(rubi_partition_check(&o, 1, &p2, &info) == RUBI_PART_E_ATTR);
    CHECK(rubi_partition_check(&o, 10, &p2, &info) == RUBI_PART_E_QUERY && info.rc < 0);
    CHECK(rubi_partition_check(&o, 9, NULL, &info) == RUBI_PART_E_NO_P2);
    /* ARK-4's high memory: P9 has size 0, and P2 grows to 51 MiB */
    set(&f, 9, 0x8A000000u, 0, 12);
    set(&f, 2, 0x08800000u, 51u << 20, 15);
    rubi_partition_check(&o, 2, NULL, &p2);
    CHECK(rubi_partition_check(&o, 9, &p2, &info) == RUBI_PART_E_EMPTY);
    /* a P8 aliasing the game's memory (attribute 12 but inside P2's range, compared physically) is refused */
    set(&f, 8, 0x89000000u, 1u << 20, 12);
    CHECK(rubi_partition_check(&o, 8, &p2, &info) == RUBI_PART_E_IN_P2);
    /* touching ranges do not overlap; a range past the physical space is refused */
    psp64(&f);
    rubi_partition_check(&o, 2, NULL, &p2);
    set(&f, 11, 0x8A000000u, 4u << 20, 12); /* starts where P2 ends (0x0A000000) */
    CHECK(rubi_partition_check(&o, 11, &p2, &info) == RUBI_PART_OK);
    set(&f, 11, 0x89C00000u, 4u << 20, 12); /* P2's last 4 MiB */
    CHECK(rubi_partition_check(&o, 11, &p2, &info) == RUBI_PART_E_IN_P2);
    set(&f, 11, 0x88800000u - 0x1000u, 0x2000u, 12); /* the last page before P2 and its first page */
    CHECK(rubi_partition_check(&o, 11, &p2, &info) == RUBI_PART_E_IN_P2);
    set(&f, 11, 0x88800000u - 0x1000u, 0x1000u, 12); /* only the page before P2 */
    CHECK(rubi_partition_check(&o, 11, &p2, &info) == RUBI_PART_OK);
    set(&f, 11, 0x9FF00000u, 0x00200000u, 12);
    CHECK(rubi_partition_check(&o, 11, &p2, &info) == RUBI_PART_E_RANGE);
    CHECK(strcmp(rubi_partition_reason(RUBI_PART_E_EMPTY), "its size is 0") == 0 &&
          rubi_partition_reason(99)[0] == '?');

    /* the partition of an address, physically: P9's kernel address and its physical form both say p9 */
    {
        RubiPartInfo t[RUBI_PART_IDS];
        int i;
        psp64(&f);
        for (i = 0; i < RUBI_PART_IDS; i++)
            t[i] = f.p[i];
        CHECK(rubi_partition_of(t, 0x8A001000u) == 9 && rubi_partition_of(t, 0x0A001000u) == 9);
        CHECK(rubi_partition_of(t, 0x88010000u) == 1 && rubi_partition_of(t, 0x8BC00000u) == 11);
        CHECK(rubi_partition_of(t, 0x8B800000u) == 0); /* between P9 and P8 under ARK-4: no partition */
        CHECK(rubi_partition_of(t, 0x08900000u) == 2);
    }

    /* the compact line: every distinct partition, no free-size call for a missing one on a PSP */
    psp64(&f);
    f.p[11].rc = -1; /* a PSP-1000-like gap */
    f.free_calls = f.free_calls_on_missing = 0;
    n = rubi_probe_compact(&o, 0, "10s", line, sizeof(line));
    CHECK(n == (int)strlen(line) && strncmp(line, "memprobe 10s: p1 ", 17) == 0);
    CHECK(strstr(line, " p11 -") != NULL && strstr(line, " p9 12582912/12582656") != NULL);
    CHECK(f.free_calls_on_missing == 0 && f.free_calls == 2 * 6);
    /* PPSSPP: no query; the free-size calls' errors give "-" */
    memset(&f, 0, sizeof(f));
    {
        int i;
        for (i = 0; i < RUBI_PART_IDS; i++)
            f.p[i].rc = -1;
    }
    set(&f, 1, 0x08000000u, 4u << 20, 0);
    set(&f, 2, 0x08800000u, 24u << 20, 0);
    rubi_probe_compact(&o, 1, "20s", line, sizeof(line));
    CHECK(strstr(line, "memprobe 20s: p1 2097152/2096896 p2 ") != NULL && strstr(line, " p9 -") != NULL);
    /* a short buffer truncates without overrun */
    n = rubi_probe_compact(&o, 1, "30s", line, 20);
    CHECK(n <= 19 && line[n] == 0);
    DONE();
}
