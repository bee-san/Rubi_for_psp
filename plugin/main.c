/* rubi.prx: the resident module (docs/design.md §3.1). This skeleton identifies the game and the platform, runs the
 * boot guard, logs the partitions' free sizes and keeps one low-priority thread. The hooks, the freeze and the overlay
 * come with their own pull requests. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <string.h>
#include "rubi.h"
#include "../include/rubi_ledger_budget.h"
#include "../include/rubi_start.h"

PSP_MODULE_INFO("rubi", PSP_MODULE_KERNEL, 0, 1);

/* module_start's own thread: priority, stack and attributes, read by the module manager from the syslib export
 * module_start_thread_parameter (exports.exp) [cited: uOFW modulemgr.c:1470-1474, :1716-1725]; its default stack is
 * 4 KiB, too little for file I/O with the firmware's frames on it (design §3.3). */
const unsigned int module_start_thread_parameter[4] __attribute__((used)) = {3, 0x20, RUBI_STACK_MODULE_START, 0};

RubiState g_rubi;
static SceUID main_thread = -1;

#define RUBI_MAIN_PRIO 0x77 /* the lowest user priority (design §4) */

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

static int inert(const char *why)
{
    rubi_log("%s", why);
    rubi_boot_inert();
    rubi_log_flush();
    return 1; /* SCE_KERNEL_NO_RESIDENT: unloaded at once [cited: uOFW include/common/module.h:130] */
}

static int rubi_main(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
#ifdef RUBI_SELFTEST
    /* Self-test builds only (never released): the probe again while the game runs, and the stack RubiMain has left
     * after its file writes (PPSSPP shows only our share: its firmware calls do not run on the guest stack). */
    sceKernelDelayThread(10u * 1000u * 1000u);
    rubi_probe_log("10s");
    rubi_log_flush();
    {
        int free_bytes = sceKernelGetThreadStackFreeSize(0); /* an error code under PPSSPP, which lacks the call */
        rubi_log("RubiMain stack free: %d of %u B%s", free_bytes, (unsigned)RUBI_STACK_RESIDENT,
                 free_bytes < 0 ? " (not available here)" : "");
    }
    rubi_log_flush();
#endif
    for (;;)
        sceKernelSleepThread();
    return 0;
}

int module_start(SceSize args, void *argp)
{
    SceUID th;
    int decision;
    find_dir(args, argp);
    /* The boot guard runs first: before any hook, thread or allocation (AGENTS.md, memory rule 7). */
    g_rubi.safe = rubi_boot_init();
    rubi_log_trim_at_start();
    g_rubi.ppsspp = rubi_probe_detect_ppsspp((int)args);
    rubi_discid_read(g_rubi.disc_id);
    rubi_log("Rubi for PSP %s (%s) started: game %s, platform %s, data %s", RUBI_VERSION, RUBI_BUILD,
             g_rubi.disc_id[0] ? g_rubi.disc_id : "none", g_rubi.ppsspp ? "PPSSPP" : "PSP", g_rubi.dir);
    decision = rubi_start_decide(g_rubi.safe, g_rubi.disc_id[0] != 0, !g_rubi.safe && g_rubi.disc_id[0] && held_l());
    if (decision != RUBI_START_RUN)
        return inert(rubi_start_reason(decision, rubi_boot_sticky()));
    rubi_mem_init();
    rubi_probe_log("start");
    th = rubi_thread_create(RUBI_ITEM_RESIDENT_STACK, "RubiMain", rubi_main, RUBI_MAIN_PRIO, RUBI_STACK_RESIDENT);
    if (th < 0) {
        /* Without its thread the module cannot work: unload complete, so a memory shortage costs no safe start. */
        rubi_log("RubiMain not created: 0x%08x", (unsigned)th);
        return inert("no thread: Rubi stays off for this game session");
    }
    main_thread = th;
    sceKernelStartThread(th, 0, NULL);
    rubi_log("ledger: kernel %u B (module %u, stack %u), game %u B",
             (unsigned)rubi_ledger_pool_current(&g_rubi.ledger, RUBI_POOL_KERNEL),
             (unsigned)rubi_ledger_current(&g_rubi.ledger, RUBI_ITEM_RESIDENT_MODULE),
             (unsigned)rubi_ledger_current(&g_rubi.ledger, RUBI_ITEM_RESIDENT_STACK),
             (unsigned)rubi_ledger_pool_current(&g_rubi.ledger, RUBI_POOL_GAME));
    /* The skeleton installs no hook and patches nothing, so its start is complete once module_start has run; the
     * display part moves "ok" to the exit hooks and the first overlay close (design §12). A write at start. */
    rubi_boot_mark(4);
    rubi_log_flush();
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    /* On a PSP, leaving a game reboots the kernel and this does not run (ADR-0011); a CFW that unloads plugins
     * still finds no thread of ours left running in unloaded code. */
    if (main_thread >= 0)
        rubi_thread_delete(RUBI_ITEM_RESIDENT_STACK, main_thread, RUBI_STACK_RESIDENT);
    main_thread = -1;
    return 0;
}
