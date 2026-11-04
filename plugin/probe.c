/* The memory probe's lines: every partition's free total and largest block (design §2, §17). Read-only calls. */
#include <pspkernel.h>
#include <pspsysmem_kernel.h>
#include "rubi.h"

void rubi_probe_log(const char *when)
{
    int p;
    for (p = 1; p <= 12; p++) {
        SceSize total = sceKernelPartitionTotalFreeMemSize(p);
        SceSize largest = sceKernelPartitionMaxFreeMemSize(p);
        if ((int)total < 0)
            rubi_log("memprobe %s p%d: none (0x%08x)", when, p, (unsigned)total);
        else
            rubi_log("memprobe %s p%d: free %u, largest %u", when, p, (unsigned)total, (unsigned)largest);
    }
}
