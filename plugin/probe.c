/* The memory probe's lines through core/probe.c (design §2, §17): read-only calls, and no free-size call for a
 * partition the query does not show (on hardware those calls crash for a missing partition). */
#include <pspkernel.h>
#include <pspsysmem_kernel.h>
#include "rubi.h"
#include "../include/rubi_probe.h"

static int query(void *ctx, int pid, uint32_t *start, uint32_t *size, uint32_t *attr)
{
    PspSysmemPartitionInfo info;
    int rc;
    (void)ctx;
    info.size = sizeof(info);
    info.startaddr = info.memsize = info.attr = 0;
    rc = sceKernelQueryMemoryPartitionInfo(pid, &info);
    *start = info.startaddr;
    *size = info.memsize;
    *attr = info.attr;
    return rc;
}

static int32_t total_free(void *ctx, int pid)
{
    (void)ctx;
    return (int32_t)sceKernelPartitionTotalFreeMemSize(pid);
}

static int32_t max_free(void *ctx, int pid)
{
    (void)ctx;
    return (int32_t)sceKernelPartitionMaxFreeMemSize(pid);
}

static void line(void *ctx, const char *text)
{
    (void)ctx;
    rubi_log("%s", text);
}

static const RubiProbeOps ops = {query, total_free, max_free, line, 0};

int rubi_probe_detect_ppsspp(int args) { return rubi_probe_is_ppsspp(&ops, args); }

void rubi_probe_log(const char *when) { rubi_probe(&ops, g_rubi.ppsspp, when); }

#ifdef RUBI_DEBUG
const RubiProbeOps *rubi_probe_ops(void) { return &ops; }
#endif
