/* Which partitions each pool may use, and whether a partition can hold the extra pool on a PSP (design §3.4 step 1).
 * Platform-neutral, host-tested; the debug build's probe uses it now, and the preflight can.
 *
 * A candidate must be shown by sceKernelQueryMemoryPartitionInfo with a size above 0 (ARK-4's high-memory mode leaves
 * P9 in place with size 0 [cited: ARK-4 core/compat/psp/high_mem.c:76-95]), have attribute 12 (the only one whose
 * mpidtext the module manager accepts for a kernel module [cited: uOFW modulemgr.c:849-861, :1622-1640]) and lie
 * outside P2, the game's memory, compared as physical addresses (sysmem keeps P8-P11's start in the kernel segment and
 * P2's without it [cited: uOFW sysmem.c:646-695]). Under PPSSPP, which has no query, P1 is the only candidate (a bench:
 * there P8 and P10 are the game's memory [measured: design §2]). */
#ifndef RUBI_PARTITION_H
#define RUBI_PARTITION_H
#include <stdint.h>
#include "rubi_probe.h"

#define RUBI_PART_IDS 13 /* partition IDs 0..12 */

/* A partition as the query shows it. rc is the query's return (0 when it exists). */
typedef struct {
    int rc;
    uint32_t start, size, attr;
} RubiPartInfo;

enum {
    RUBI_PART_OK = 0,
    RUBI_PART_E_QUERY, /* the query failed: the partition does not exist */
    RUBI_PART_E_EMPTY, /* it exists with size 0 */
    RUBI_PART_E_ATTR,  /* its attribute is not 12 */
    RUBI_PART_E_IN_P2, /* its range meets P2's */
    RUBI_PART_E_NO_P2, /* P2's range is unknown, so nothing can be compared with it (refused) */
    RUBI_PART_E_RANGE, /* its start and size are not a physical range */
};

/* 1 when pool (RUBI_POOL_*) may take a block, a thread stack or a module from partition pid: kernel P1, game P2, extra
 * P9, P11 or P8 on a PSP and P1 under PPSSPP. Never P2's aliases (P6), and under PPSSPP never P8 or P10. */
int rubi_partition_ok_for_pool(int pool, int pid, int ppsspp);

/* The extra pool's candidates in order of preference: P9, P11, P8 on a PSP; P1 under PPSSPP. Returns their count. */
int rubi_extra_candidates(int ppsspp, int out[3]);

/* Checks partition pid on a PSP (never called under PPSSPP): queries it through ops into *info (its rc, start, size,
 * attribute) and compares it with p2, P2's own query. Returns RUBI_PART_OK or a RUBI_PART_E_* reason. */
int rubi_partition_check(const RubiProbeOps *ops, int pid, const RubiPartInfo *p2, RubiPartInfo *info);
const char *rubi_partition_reason(int code);

/* The partition of rubi_probe_partitions whose queried range (table[pid], rc 0) holds addr, compared as physical
 * addresses; 0 when none does. */
int rubi_partition_of(const RubiPartInfo table[RUBI_PART_IDS], uint32_t addr);

/* One log line with every partition of rubi_probe_partitions, "memprobe <when>: p1 free/largest ... p9 -", where "-" is a
 * partition the query does not show (on a PSP no free-size call is made for it, core/probe.c's rule) or, under
 * PPSSPP, one whose free size is an error. Returns the line's length. */
int rubi_probe_compact(const RubiProbeOps *ops, int ppsspp, const char *when, char *out, int cap);
#endif
