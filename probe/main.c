/* rubi_probe.prx: the debug build's test module (design §17 item 2; include/rubi_probe_mod.h). RubiMain loads it into
 * P9, P11 and P8 in turn (P1 under PPSSPP), starts, stops and unloads it; it reports where it landed and does nothing
 * else: no allocation, no thread, no file. Shipped in the -debug zip only. */
#include <pspkernel.h>
#include <pspthreadman_kernel.h>
#include "../include/rubi_probe_mod.h"

PSP_MODULE_INFO("rubi_probe", PSP_MODULE_KERNEL, 0, 1);

/* module_start's and module_stop's threads: priority 0x77 and the 4 KiB stack the UI module will declare (design §6.1
 * step 2; the budget's RUBI_BUDGET_XP_START_STACK), read by the module manager from these syslib exports [cited: uOFW
 * modulemgr.c:1470-1474, :1716-1725; loadcore.c:2035-2040]. Their stacks go to the module's own partition [cited: uOFW
 * modulemgr.c:1277, :1743]. */
const unsigned int module_start_thread_parameter[4] __attribute__((used)) = {3, 0x77, 4096, 0};
const unsigned int module_stop_thread_parameter[4] __attribute__((used)) = {3, 0x77, 4096, 0};

static volatile unsigned char big[RUBI_PROBE_MOD_BSS]; /* most of the module's load peak */
static RubiProbeOut *out;

int module_start(SceSize args, void *argp)
{
    volatile unsigned int here = 0;
    const RubiProbeReq *r = (const RubiProbeReq *)argp;
    if (args < sizeof(*r) || !r || r->magic != RUBI_PROBE_MOD_MAGIC || !r->out)
        return 0;
    out = r->out;
    big[0] = 1; /* the module manager has zeroed the bss: its pages are the module's */
    big[sizeof(big) - 1] = 1;
    out->text = (uint32_t)module_start;
    out->bss = (uint32_t)big;
    out->bss_end = (uint32_t)(big + sizeof(big));
    out->start_sp = (uint32_t)&here;
    out->start_stack_free = sceKernelGetThreadStackFreeSize(0);
    out->magic = RUBI_PROBE_MOD_MAGIC;
    return 0; /* resident until RubiMain stops and unloads it */
}

int module_stop(SceSize args, void *argp)
{
    volatile unsigned int here = 0;
    (void)args;
    (void)argp;
    if (out) {
        out->stop_sp = (uint32_t)&here;
        out->stop_stack_free = sceKernelGetThreadStackFreeSize(0);
    }
    return 0;
}
