/* The resident module's allocation wrappers: every block, thread and module load of plugin/ goes through here and
 * the ledger (AGENTS.md, memory rule 5; tools/check_ledger.py fails the gate on a reference elsewhere). Each ledger
 * call runs with interrupts suspended, so threads can share the ledger. */
#include <pspkernel.h>
#include <pspintrman.h>
#include <pspthreadman_kernel.h>
#include "rubi.h"
#include "../include/rubi_ledger_budget.h"
#ifdef RUBI_DEBUG
#include <pspmodulemgr.h>
#include <pspsysmem_kernel.h>
#include <string.h>
#include "../include/rubi_partition.h"
#endif

extern char __executable_start[], _end[];

/* One item per budget row of the naming rule (include/rubi_ledger_budget.h); check_ledger.py checks the prefixes. */
static const RubiLedgerItem items[RUBI_RESIDENT_ITEMS] = {
    [RUBI_ITEM_RESIDENT_MODULE] = {"resident module", RUBI_POOL_KERNEL, RUBI_BUDGET_K_MODULE},
    [RUBI_ITEM_RESIDENT_STACK] = {"RubiMain stack", RUBI_POOL_KERNEL, RUBI_BUDGET_K_MAIN_STACK},
    [RUBI_ITEM_HOOK_BLOCK] = {"hook block", RUBI_POOL_GAME, RUBI_BUDGET_G_HOOK_BLOCK},
#ifdef RUBI_DEBUG
    [RUBI_ITEM_LOAD_TMP] = {"module manager's load block", RUBI_POOL_KERNEL, RUBI_BUDGET_K_LOAD_TMP},
    [RUBI_ITEM_PROBE_MODULE] = {"probe module", RUBI_POOL_EXTRA, RUBI_BUDGET_XP_MODULE},
    [RUBI_ITEM_PROBE_ENTRY_STACK] = {"probe module's start/stop thread", RUBI_POOL_EXTRA, RUBI_BUDGET_XP_START_STACK},
    [RUBI_ITEM_PROBE_THREAD_STACK] = {"probe thread stack", RUBI_POOL_EXTRA, RUBI_BUDGET_XP_THREAD_STACK},
    [RUBI_ITEM_PROBE_READ_BUF] = {"probe read buffer", RUBI_POOL_EXTRA, RUBI_BUDGET_XP_READ_BUF},
    [RUBI_ITEM_PROBE_FRAME] = {"probe framebuffer", RUBI_POOL_EXTRA, RUBI_BUDGET_XP_FRAME},
#endif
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
    rubi_ledger_set_limit(&g_rubi.ledger, RUBI_POOL_EXTRA, RUBI_LIMIT_EXTRA);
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

#ifdef RUBI_DEBUG
/* The probe's wrappers (plugin/debug/dprobe.c is their only caller for now; the display part's UI module loader can
 * build on rubi_module_*). */

static int partition_ok(int item, int pid, const char *what)
{
    if (item >= 0 && item < RUBI_RESIDENT_ITEMS && rubi_partition_ok_for_pool(items[item].pool, pid, g_rubi.ppsspp))
        return 1;
    rubi_log("ledger: %s refused: partition %d is not one its pool may use", what, pid);
    return 0;
}

SceUID rubi_block_alloc(int item, int pid, const char *name, uint32_t bytes, void **addr)
{
    uint32_t counted = rubi_alloc_rounded(bytes);
    SceUID uid;
    int rc;
    *addr = NULL;
    if (!partition_ok(item, pid, name))
        return RUBI_MEM_E_PARTITION;
    rc = take(item, counted);
    if (rc != RUBI_LEDGER_OK) {
        rubi_log("ledger: %s refused (%d), %u B", name, rc, (unsigned)counted);
        return rc;
    }
    uid = sceKernelAllocPartitionMemory(pid, name, PSP_SMEM_Low, bytes, NULL);
    if (uid < 0) {
        give(item, counted);
        return uid;
    }
    *addr = sceKernelGetBlockHeadAddr(uid);
    return uid;
}

int rubi_block_free(int item, SceUID uid, uint32_t bytes)
{
    int rc = sceKernelFreePartitionMemory(uid);
    if (rc >= 0)
        give(item, rubi_alloc_rounded(bytes));
    return rc;
}

SceUID rubi_thread_create_in(int item, const char *name, SceKernelThreadEntry entry, int prio, int stack, int pid)
{
    SceKernelThreadOptParam opt;
    uint32_t counted = rubi_alloc_rounded((uint32_t)stack);
    SceUID th;
    int rc;
    if (!partition_ok(item, pid, name))
        return RUBI_MEM_E_PARTITION;
    rc = take(item, counted);
    if (rc != RUBI_LEDGER_OK) {
        rubi_log("ledger: %s refused (%d), %u B", name, rc, (unsigned)counted);
        return rc;
    }
    opt.size = sizeof(opt);
    opt.stackMpid = pid;
    th = sceKernelCreateThread(name, entry, prio, stack, 0, &opt);
    if (th < 0)
        give(item, counted);
    return th;
}

SceUID rubi_module_load(int item, const char *path, int pid)
{
    SceKernelLMOption opt;
    uint32_t bytes;
    SceUID uid;
    int rc;
    if (!partition_ok(item, pid, path))
        return RUBI_MEM_E_PARTITION;
    bytes = items[item].budget; /* the module's declared load peak: check_ledger.py checks the built module against it */
    rc = take(item, bytes);
    if (rc != RUBI_LEDGER_OK) {
        rubi_log("ledger: %s refused (%d), %u B", path, rc, (unsigned)bytes);
        return rc;
    }
    rc = take(RUBI_ITEM_LOAD_TMP, RUBI_BUDGET_K_LOAD_TMP);
    if (rc != RUBI_LEDGER_OK) {
        give(item, bytes);
        rubi_log("ledger: the load block for %s refused (%d)", path, rc);
        return rc;
    }
    memset(&opt, 0, sizeof(opt));
    opt.size = sizeof(opt);
    opt.mpidtext = pid;
    opt.mpiddata = pid;
    opt.position = PSP_SMEM_Low;
    opt.access = 1; /* SCE_KERNEL_LM_ACCESS_NOSEEK, as a load without options [cited: uOFW loadModule.c:2614] */
    uid = sceKernelLoadModule(path, 0, &opt);
    give(RUBI_ITEM_LOAD_TMP, RUBI_BUDGET_K_LOAD_TMP); /* freed before the load returns [cited: uOFW modulemgr.c:665-667] */
    if (uid < 0)
        give(item, bytes);
    return uid;
}

int rubi_module_start(int stack_item, SceUID uid, SceSize args, void *argp, int *status)
{
    uint32_t bytes = items[stack_item].budget;
    int rc = take(stack_item, bytes);
    if (rc != RUBI_LEDGER_OK)
        return rc;
    rc = sceKernelStartModule(uid, args, argp, status, NULL);
    give(stack_item, bytes); /* the start thread is deleted when module_start returns [cited: uOFW modulemgr.c:1192-1195] */
    return rc;
}

int rubi_module_stop(int stack_item, SceUID uid, int *status)
{
    uint32_t bytes = items[stack_item].budget;
    int rc = take(stack_item, bytes);
    if (rc != RUBI_LEDGER_OK)
        return rc;
    rc = sceKernelStopModule(uid, 0, NULL, status, NULL);
    give(stack_item, bytes);
    return rc;
}

int rubi_module_unload(int item, SceUID uid)
{
    int rc = sceKernelUnloadModule(uid);
    /* 0x8002012E SCE_KERNEL_ERROR_UNKNOWN_MODULE: a start that failed has unloaded it already [cited: uOFW
     * modulemgr.c:1205-1211] */
    if (rc >= 0 || rc == (int)0x8002012E)
        give(item, items[item].budget);
    return rc;
}
#endif
