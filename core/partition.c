#include "../include/rubi_partition.h"
#include "../include/rubi_fmt.h"
#include "../include/rubi_ledger.h"

#define PHYS(a) ((a) & 0x1FFFFFFFu)
#define PHYS_END 0x20000000u /* the physical space; a range past it is not believed */

int rubi_partition_ok_for_pool(int pool, int pid, int ppsspp)
{
    switch (pool) {
    case RUBI_POOL_KERNEL: return pid == 1;
    case RUBI_POOL_GAME: return pid == 2;
    case RUBI_POOL_EXTRA: return ppsspp ? pid == 1 : (pid == 9 || pid == 11 || pid == 8);
    default: return 0;
    }
}

int rubi_extra_candidates(int ppsspp, int out[3])
{
    if (ppsspp) {
        out[0] = 1;
        return 1;
    }
    out[0] = 9;
    out[1] = 11;
    out[2] = 8;
    return 3;
}

/* The physical range of a queried partition, or 0 when the figures cannot be a range. */
static int range(const RubiPartInfo *p, uint32_t *lo, uint32_t *hi)
{
    uint32_t a = PHYS(p->start);
    if (p->size == 0 || p->size > PHYS_END - a)
        return 0;
    *lo = a;
    *hi = a + p->size;
    return 1;
}

int rubi_partition_check(const RubiProbeOps *ops, int pid, const RubiPartInfo *p2, RubiPartInfo *info)
{
    uint32_t lo, hi, lo2, hi2;
    info->start = info->size = info->attr = 0;
    info->rc = ops->query(ops->ctx, pid, &info->start, &info->size, &info->attr);
    if (info->rc < 0)
        return RUBI_PART_E_QUERY;
    if (info->size == 0)
        return RUBI_PART_E_EMPTY;
    if (info->attr != 12u)
        return RUBI_PART_E_ATTR;
    if (!p2 || p2->rc < 0 || !range(p2, &lo2, &hi2))
        return RUBI_PART_E_NO_P2;
    if (!range(info, &lo, &hi))
        return RUBI_PART_E_RANGE;
    if (lo < hi2 && lo2 < hi)
        return RUBI_PART_E_IN_P2;
    return RUBI_PART_OK;
}

const char *rubi_partition_reason(int code)
{
    switch (code) {
    case RUBI_PART_OK: return "ok";
    case RUBI_PART_E_QUERY: return "the query does not show it";
    case RUBI_PART_E_EMPTY: return "its size is 0";
    case RUBI_PART_E_ATTR: return "its attribute is not 12 (no kernel module there)";
    case RUBI_PART_E_IN_P2: return "its range meets P2's (the game's memory)";
    case RUBI_PART_E_NO_P2: return "P2's range is unknown";
    case RUBI_PART_E_RANGE: return "its start and size are not a physical range";
    default: return "?";
    }
}

int rubi_partition_of(const RubiPartInfo table[RUBI_PART_IDS], uint32_t addr)
{
    uint32_t a = PHYS(addr), lo, hi;
    int i;
    for (i = 0; i < RUBI_PROBE_PARTITIONS; i++) {
        int p = rubi_probe_partitions[i];
        if (table[p].rc >= 0 && range(&table[p], &lo, &hi) && a >= lo && a < hi)
            return p;
    }
    return 0;
}

int rubi_probe_compact(const RubiProbeOps *o, int ppsspp, const char *when, char *out, int cap)
{
    int i, n;
    n = rubi_fmt(out, cap, "memprobe %s:", when);
    for (i = 0; i < RUBI_PROBE_PARTITIONS && n < cap - 1; i++) {
        int p = rubi_probe_partitions[i];
        int32_t total, largest;
        if (!ppsspp) {
            uint32_t start = 0, size = 0, attr = 0;
            if (o->query(o->ctx, p, &start, &size, &attr) < 0 || size == 0) {
                n += rubi_fmt(out + n, cap - n, " p%d -", p);
                continue;
            }
        }
        total = o->total_free(o->ctx, p);
        if (total < 0) {
            n += rubi_fmt(out + n, cap - n, " p%d -", p);
            continue;
        }
        largest = o->max_free(o->ctx, p);
        n += rubi_fmt(out + n, cap - n, " p%d %d/%d", p, (int)total, (int)largest);
    }
    return n;
}
