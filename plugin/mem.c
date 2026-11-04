/* The resident module's allocation wrappers: every block, thread and module load of plugin/ goes through here
 * and the ledger (AGENTS.md, memory rule 5; tools/check_ledger.py fails the gate on a call elsewhere). */
#include <pspkernel.h>
#include <pspthreadman_kernel.h>
#include "rubi.h"
#include "../include/rubi_ledger_budget.h"

extern char __executable_start[], _end[];

static const RubiLedgerItem items[RUBI_RESIDENT_ITEMS] = {
    [RUBI_ITEM_RESIDENT_MODULE] = {"resident module", RUBI_POOL_KERNEL, RUBI_BUDGET_RESIDENT_MODULE},
    [RUBI_ITEM_RESIDENT_STACK] = {"RubiMain stack", RUBI_POOL_KERNEL, RUBI_BUDGET_RESIDENT_STACK},
    [RUBI_ITEM_HOOK_BLOCK] = {"hook block", RUBI_POOL_GAME, RUBI_BUDGET_HOOK_BLOCK},
};

void rubi_mem_init(void)
{
    uint32_t pages = ((uint32_t)(_end - __executable_start) + RUBI_PAGE - 1u) & ~(RUBI_PAGE - 1u);
    rubi_ledger_init(&g_rubi.ledger, items, RUBI_RESIDENT_ITEMS);
    if (rubi_ledger_take(&g_rubi.ledger, RUBI_ITEM_RESIDENT_MODULE, pages) != RUBI_LEDGER_OK)
        rubi_log("ledger: the module's %u B are over its %u B budget", (unsigned)pages, (unsigned)RUBI_BUDGET_RESIDENT_MODULE);
}

SceUID rubi_thread_create(int item, const char *name, SceKernelThreadEntry entry, int prio, int stack)
{
    SceUID th;
    int rc = rubi_ledger_take(&g_rubi.ledger, item, (uint32_t)stack);
    if (rc != RUBI_LEDGER_OK) {
        rubi_log("ledger: %s refused (%d), %d B", name, rc, stack);
        return rc;
    }
    th = sceKernelCreateThread(name, entry, prio, stack, 0, NULL);
    if (th < 0)
        rubi_ledger_give(&g_rubi.ledger, item, (uint32_t)stack);
    return th;
}

int rubi_thread_delete(int item, SceUID thid, int stack)
{
    int rc = sceKernelDeleteThread(thid);
    if (rc >= 0)
        rubi_ledger_give(&g_rubi.ledger, item, (uint32_t)stack);
    return rc;
}
