/* The preflight (core/preflight.c, design §3.4): which partition and tier, for ARK-4's normal layout, its high-memory
 * mode with the ISO cache, a PSP-1000 and PPSSPP; and never a free-size call for a partition the query did not pass
 * (on hardware that call crashes the firmware for a missing partition). */
#include <string.h>
#include "check.h"
#include "rubi_preflight.h"
#include "rubi_ledger_budget.h"

#define MIB (1024u * 1024u)

typedef struct {
    int exists[13];
    uint32_t start[13], size[13], attr[13];
    int32_t free_total[13], largest[13];
    int has_query; /* 0: PPSSPP */
    int free_calls, free_calls_unchecked;
    int queried[13];
} Fw;

static int q(void *c, int pid, uint32_t *start, uint32_t *size, uint32_t *attr)
{
    Fw *f = c;
    if (!f->has_query)
        return (int)0x8002013A;
    if (pid < 1 || pid > 12 || !f->exists[pid])
        return (int)0x800200D6;
    f->queried[pid] = 1;
    *start = f->start[pid];
    *size = f->size[pid];
    *attr = f->attr[pid];
    return 0;
}

static int32_t tf(void *c, int pid)
{
    Fw *f = c;
    f->free_calls++;
    if (f->has_query && (!f->queried[pid] || !f->exists[pid] || !f->size[pid]))
        f->free_calls_unchecked++; /* on hardware: a crash for a missing partition */
    return pid >= 1 && pid <= 12 && f->exists[pid] ? f->free_total[pid] : (int32_t)0x800200D2;
}

static int32_t mf(void *c, int pid)
{
    Fw *f = c;
    tf(c, pid);
    return pid >= 1 && pid <= 12 && f->exists[pid] ? f->largest[pid] : (int32_t)0x800200D2;
}

static void part(Fw *f, int pid, uint32_t start, uint32_t size, uint32_t attr, int32_t freeb)
{
    f->exists[pid] = 1;
    f->start[pid] = start;
    f->size[pid] = size;
    f->attr[pid] = attr;
    f->free_total[pid] = f->largest[pid] = freeb;
}

/* A 64 MB PSP under ARK-4: P1 3 MiB, P2 24 MiB, P8 1 MiB at 0x0BB00000 and P11 4 MiB at 0x0BC00000 (ARK-4 moves
 * them), P9 24 MiB at 0x0A000000; sysmem keeps P8-P11's start in the kernel segment [cited: design §2]. */
static void ark_normal(Fw *f)
{
    memset(f, 0, sizeof(*f));
    f->has_query = 1;
    part(f, 1, 0x88000000u, 3 * MIB, 15, 2 * MIB);
    part(f, 2, 0x08800000u, 24 * MIB, 15, 4 * MIB);
    part(f, 8, 0x8BB00000u, 1 * MIB, 12, 1 * MIB);
    part(f, 9, 0x8A000000u, 24 * MIB, 12, 24 * MIB);
    part(f, 11, 0x8BC00000u, 4 * MIB, 12, 4 * MIB);
}

int main(void)
{
    Fw f;
    RubiProbeOps o = {q, tf, mf, NULL, &f};
    RubiPreflight p;

    /* ARK-4 normal: P9, full tier, its 1 MiB reserve */
    ark_normal(&f);
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(p.partition == 9 && p.tier == RUBI_OPEN_FULL && p.limit == RUBI_WORST_EXTRA && p.n == 3);
    CHECK(p.c[0].pid == 9 && p.c[1].pid == 11 && p.c[2].pid == 8 && p.c[0].reserve == RUBI_RESERVE_P9);
    CHECK(p.full_need == 3459403u && f.free_calls_unchecked == 0);

    /* ARK-4 normal with the ISO cache (8 MiB from P9's top): still full in P9, from its low end */
    ark_normal(&f);
    f.largest[9] = 16 * MIB;
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(p.partition == 9 && p.tier == RUBI_OPEN_FULL);

    /* ARK-4's high-memory mode with the ISO cache: P2 grows to 51 MiB (the cache comes from it), P9 is left with size 0;
     * P11 is outside P2 and free: full there */
    ark_normal(&f);
    f.size[9] = 0;
    f.free_total[9] = f.largest[9] = 0;
    rubi_preflight(&o, 0, 0x08800000u, 51 * MIB, &p);
    CHECK(p.partition == 11 && p.tier == RUBI_OPEN_FULL && !p.c[0].passed && !strcmp(p.c[0].why, "size 0"));
    CHECK(p.c[0].total_free == -1 && f.free_calls_unchecked == 0);
    CHECK(p.c[2].passed && p.c[2].tier == RUBI_OPEN_MESSAGE); /* P8's 1 MiB: 397,312 + 524,288 fits */

    /* a partition inside P2 (as PPSSPP's P8 is the game's memory) is refused, its free size never read */
    ark_normal(&f);
    f.start[11] = 0x89000000u; /* physical 0x09000000: inside P2 */
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(!p.c[1].passed && !strcmp(p.c[1].why, "inside P2") && p.c[1].total_free == -1);
    /* ... and a wrong attribute */
    ark_normal(&f);
    f.attr[9] = 15;
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(!p.c[0].passed && p.partition == 11);

    /* the best tier wins, then the order: P9 with room for the no-OCR tier only, P11 free: P11, full */
    ark_normal(&f);
    f.largest[9] = (int32_t)(RUBI_TIER_NO_OCR + RUBI_RESERVE_P9);
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(p.partition == 11 && p.tier == RUBI_OPEN_FULL && p.c[0].tier == RUBI_OPEN_NO_OCR);
    /* tier edges: exactly the need fits, a byte less does not */
    ark_normal(&f);
    f.largest[9] = (int32_t)(RUBI_WORST_EXTRA + RUBI_RESERVE_P9);
    f.exists[11] = f.exists[8] = 0;
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(p.tier == RUBI_OPEN_FULL);
    f.largest[9]--;
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(p.tier == RUBI_OPEN_NO_OCR && p.limit == RUBI_TIER_NO_OCR);
    f.largest[9] = (int32_t)(RUBI_TIER_MESSAGE_ONLY + RUBI_RESERVE_P9);
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(p.tier == RUBI_OPEN_MESSAGE && p.limit == 397312u);
    f.largest[9]--;
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(p.tier == RUBI_OPEN_LOG_ONLY && p.partition == -1 && p.limit == 0 && p.c[0].passed);
    CHECK(p.full_need == RUBI_WORST_EXTRA + RUBI_RESERVE_P9); /* for the log and the next open's message */
    /* a free size that is an error code (read as signed) does not pass */
    f.largest[9] = (int32_t)0x80000001u;
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(!p.c[0].passed && p.tier == RUBI_OPEN_LOG_ONLY);

    /* a PSP-1000: no P8, P9 or P11; nothing opens, and no free-size call is made at all */
    memset(&f, 0, sizeof(f));
    f.has_query = 1;
    part(&f, 1, 0x88000000u, 3 * MIB, 15, 2 * MIB);
    part(&f, 2, 0x08800000u, 24 * MIB, 15, 4 * MIB);
    rubi_preflight(&o, 0, 0x08800000u, 24 * MIB, &p);
    CHECK(p.tier == RUBI_OPEN_LOG_ONLY && p.partition == -1 && f.free_calls == 0);
    CHECK(!strcmp(p.c[0].why, "does not exist") && p.c[0].rc < 0 && p.full_need == 0);

    /* PPSSPP: P1 only, without a query; 3,784,704 B free at start [measured: PPSSPP 1.20.4, design §2] */
    memset(&f, 0, sizeof(f));
    part(&f, 1, 0x08000000u, 4 * MIB, 15, 3784704);
    rubi_preflight(&o, 1, 0, 0, &p);
    CHECK(p.n == 1 && p.partition == 1 && p.tier == RUBI_OPEN_FULL && p.c[0].reserve == RUBI_RESERVE_PPSSPP_P1);
    f.largest[1] = 2000000;
    rubi_preflight(&o, 1, 0, 0, &p);
    CHECK(p.tier == RUBI_OPEN_MESSAGE);
    CHECK(!strcmp(rubi_tier_name(RUBI_OPEN_NO_OCR), "no OCR") && rubi_tier_bytes(RUBI_OPEN_LOG_ONLY) == 0);
    DONE();
}
