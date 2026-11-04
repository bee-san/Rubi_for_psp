/* The memory probe's lines (design §2, §17): each existing partition's size and free and largest block.
 * Platform-neutral: plugin/probe.c gives the PSP's calls, the host tests a fake firmware.
 *
 * The firmware's free-size calls dereference the partition without a NULL check, with interrupts suspended, so for a
 * partition that does not exist (P7 and P10 on every 64 MB PSP; P8, P9 and P11 too on a PSP-1000) they crash it
 * [cited: uOFW src/kd/sysmem/partition.c:250-254, :323-326]. On hardware a partition's free sizes are therefore read
 * only after sceKernelQueryMemoryPartitionInfo shows it exists. PPSSPP does not implement that query (it returns
 * 0x8002013A) and returns an error code from the free-size calls instead, so there they are called directly. */
#ifndef RUBI_PROBE_H
#define RUBI_PROBE_H
#include <stdint.h>

/* The distinct partitions (3 aliases 1, 6 aliases 2, 12 aliases 8 or 1; 7 and 10 never exist on a 64 MB PSP). */
#define RUBI_PROBE_PARTITIONS 7
extern const int rubi_probe_partitions[RUBI_PROBE_PARTITIONS];

typedef struct {
    /* 0 and the partition's start, size and attribute, or a negative error. */
    int (*query)(void *ctx, int pid, uint32_t *start, uint32_t *size, uint32_t *attr);
    int32_t (*total_free)(void *ctx, int pid);
    int32_t (*max_free)(void *ctx, int pid);
    void (*line)(void *ctx, const char *text);
    void *ctx;
} RubiProbeOps;

/* One line per partition of rubi_probe_partitions. ppsspp: the platform has no query (see above). */
void rubi_probe(const RubiProbeOps *ops, int ppsspp, const char *when);
/* 1 when the platform is PPSSPP: no argp, and the query fails for P1, which exists on every PSP. */
int rubi_probe_is_ppsspp(const RubiProbeOps *ops, int args);
#endif
