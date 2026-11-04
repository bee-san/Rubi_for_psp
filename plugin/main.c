/* rubi.prx: the resident module (docs/design.md §3.1). This skeleton identifies the game, runs the boot guard,
 * logs the partitions' free sizes and keeps one low-priority thread that marks the start complete. The hooks, the
 * freeze and the overlay come with their own pull requests. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <string.h>
#include "rubi.h"
#include "../include/rubi_ledger_budget.h"

PSP_MODULE_INFO("rubi", PSP_MODULE_KERNEL, 0, 1);

RubiState g_rubi;

/* The start is complete (stage OK) after this long of the game running: design §12 [estimate of a long enough
 * time for a game to crash at its start, if it crashes because of us]. */
#define RUBI_OK_DELAY_US (10u * 1000u * 1000u)
#define RUBI_MAIN_PRIO 0x6F

static void find_dir(SceSize args, void *argp)
{
    int i;
    if (rubi_dir_from_argp((int)args, (const char *)argp, g_rubi.dir, sizeof(g_rubi.dir)))
        return;
    for (i = 0; i < RUBI_DIR_CANDIDATES; i++) {
        char probe[RUBI_PATH_MAX + 16];
        int n = (int)strlen(rubi_dir_candidates[i]);
        memcpy(probe, rubi_dir_candidates[i], (size_t)n);
        memcpy(probe + n, "config.ini", 11);
        if (rubi_io_exists(probe)) {
            memcpy(g_rubi.dir, rubi_dir_candidates[i], (size_t)n + 1);
            return;
        }
    }
    memcpy(g_rubi.dir, rubi_dir_candidates[0], strlen(rubi_dir_candidates[0]) + 1);
}

static int held_l(void)
{
    SceCtrlData pad;
    memset(&pad, 0, sizeof(pad));
    if (sceCtrlPeekBufferPositive(&pad, 1) < 0)
        return 0;
    return (pad.Buttons & PSP_CTRL_LTRIGGER) && !(pad.Buttons & PSP_CTRL_RTRIGGER);
}

static int rubi_main(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    rubi_boot_mark(3); /* the thread runs */
    sceKernelDelayThread(RUBI_OK_DELAY_US);
    rubi_boot_mark(4); /* ok: the one Memory Stick write during play (design §12) */
#ifdef RUBI_SELFTEST
    rubi_probe_log("ok");
    rubi_log_flush();
#endif
    for (;;)
        sceKernelSleepThread();
    return 0;
}

int module_start(SceSize args, void *argp)
{
    SceUID th;
    find_dir(args, argp);
    /* The boot guard runs first: before any hook, thread or allocation (AGENTS.md, memory rule 7). */
    g_rubi.safe = rubi_boot_init();
    rubi_log_trim_at_start();
    rubi_discid_read(g_rubi.disc_id);
    rubi_log("Rubi for PSP %s (%s) started: game %s, data %s", RUBI_VERSION, RUBI_BUILD,
             g_rubi.disc_id[0] ? g_rubi.disc_id : "unknown", g_rubi.dir);
    if (g_rubi.safe) {
        rubi_log("safe start: the last start did not complete; nothing is installed this time (boot.txt)");
        rubi_boot_inert();
        rubi_log_flush();
        return 1; /* SCE_KERNEL_NO_RESIDENT: unloaded at once */
    }
    if (held_l()) {
        rubi_log("L held at start: Rubi is off for this game session");
        rubi_boot_inert();
        rubi_log_flush();
        return 1;
    }
    rubi_mem_init();
    rubi_probe_log("start");
    th = rubi_thread_create(RUBI_ITEM_RESIDENT_STACK, "RubiMain", rubi_main, RUBI_MAIN_PRIO, RUBI_STACK_RESIDENT);
    if (th < 0)
        rubi_log("RubiMain not created: 0x%08x", (unsigned)th);
    else
        sceKernelStartThread(th, 0, NULL);
    rubi_log("ledger: kernel %u B (module %u, stack %u), game %u B",
             (unsigned)rubi_ledger_pool_current(&g_rubi.ledger, RUBI_POOL_KERNEL),
             (unsigned)rubi_ledger_current(&g_rubi.ledger, RUBI_ITEM_RESIDENT_MODULE),
             (unsigned)rubi_ledger_current(&g_rubi.ledger, RUBI_ITEM_RESIDENT_STACK),
             (unsigned)rubi_ledger_pool_current(&g_rubi.ledger, RUBI_POOL_GAME));
    rubi_log_flush();
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    return 0;
}
