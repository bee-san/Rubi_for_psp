/* The resident module's allocation wrappers: every block, thread and module load of plugin/ goes through here and
 * the ledger (AGENTS.md, memory rule 5; tools/check_ledger.py fails the gate on a reference elsewhere). Each ledger
 * call runs with interrupts suspended, so threads can share the ledger. */
#include <pspkernel.h>
#include <pspintrman.h>
#include <pspthreadman_kernel.h>
#include "rubi.h"
#include "../include/rubi_ledger_budget.h"

extern char __executable_start[], _end[];

/* One item per budget row of the naming rule (include/rubi_ledger_budget.h); check_ledger.py checks the prefixes. */
static const RubiLedgerItem items[RUBI_RESIDENT_ITEMS] = {
    [RUBI_ITEM_RESIDENT_MODULE] = {"resident module", RUBI_POOL_KERNEL, RUBI_BUDGET_K_MODULE},
    [RUBI_ITEM_RESIDENT_STACK] = {"RubiMain stack", RUBI_POOL_KERNEL, RUBI_BUDGET_K_MAIN_STACK},
    [RUBI_ITEM_HOOK_BLOCK] = {"hook block", RUBI_POOL_GAME, RUBI_BUDGET_G_HOOK_BLOCK},
};

static int take(int item, uint32_t bytes)
{
    unsigned int s = sceKernelCpuSuspendIntr();
    int rc = rubi_ledger_take(&g_rubi.ledger, item, bytes);
    sceKernelCpuResumeIntr(s);
    return rc;
}

static void give(int item, uint32_t bytes)
{
    unsigned int s = sceKernelCpuSuspendIntr();
    rubi_ledger_give(&g_rubi.ledger, item, bytes);
    sceKernelCpuResumeIntr(s);
}

void rubi_mem_init(void)
{
    /* text + data + bss rounded to 256 B, as the firmware rounds the block; the checker also counts the PRX file's size
     * (the load peak), which the module cannot see at run time, so the two figures can differ by the file's excess. */
    uint32_t pages = rubi_alloc_rounded((uint32_t)(_end - __executable_start));
    rubi_ledger_init(&g_rubi.ledger, items, RUBI_RESIDENT_ITEMS);
    rubi_ledger_set_limit(&g_rubi.ledger, RUBI_POOL_KERNEL, RUBI_LIMIT_KERNEL);
    rubi_ledger_set_limit(&g_rubi.ledger, RUBI_POOL_GAME, RUBI_LIMIT_GAME);
    if (take(RUBI_ITEM_RESIDENT_MODULE, pages) != RUBI_LEDGER_OK)
        rubi_log("ledger: the module's %u B are over its %u B budget", (unsigned)pages, (unsigned)RUBI_BUDGET_K_MODULE);
}

SceUID rubi_thread_create(int item, const char *name, SceKernelThreadEntry entry, int prio, int stack)
{
    SceUID th;
    uint32_t counted = rubi_alloc_rounded((uint32_t)stack);
    int rc = take(item, counted);
    if (rc != RUBI_LEDGER_OK) {
        rubi_log("ledger: %s refused (%d), %u B", name, rc, (unsigned)counted);
        return rc;
    }
    th = sceKernelCreateThread(name, entry, prio, stack, 0, NULL);
    if (th < 0)
        give(item, counted);
    return th;
}

int rubi_thread_delete(int item, SceUID thid, int stack)
{
    int rc;
    sceKernelTerminateThread(thid); /* fails harmlessly for a thread that is not running */
    rc = sceKernelDeleteThread(thid);
    if (rc >= 0)
        give(item, rubi_alloc_rounded((uint32_t)stack));
    return rc;
}
