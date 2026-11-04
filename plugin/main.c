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

/* The buttons held as the game starts (kernel buffer). In self-test builds selftest.ini's "start_buttons = l+r" (any of
 * l, r) stands in for them, so the PPSSPP tests can hold keys at start; the release build never reads that file. */
static unsigned start_buttons(void)
{
    SceCtrlData pad;
#ifdef RUBI_SELFTEST
    char path[RUBI_PATH_MAX + 16], buf[128];
    int n, i;
    rubi_path(path, sizeof(path), "selftest.ini");
    n = rubi_io_read(path, buf, sizeof(buf) - 1);
    if (n > 0) {
        unsigned b = 0;
        buf[n] = 0;
        for (i = 0; buf[i]; i++)
            if (!memcmp(buf + i, "start_buttons", 13)) {
                int j;
                for (j = i + 13; buf[j] && buf[j] != '\n'; j++) {
                    if (buf[j] == 'l')
                        b |= RUBI_START_BTN_L;
                    if (buf[j] == 'r')
                        b |= RUBI_START_BTN_R;
                }
                return b;
            }
    }
#endif
    memset(&pad, 0, sizeof(pad));
    if (sceCtrlPeekBufferPositive(&pad, 1) < 0)
        return 0;
    return pad.Buttons;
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
        if (free_bytes < 0)
            rubi_log("RubiMain stack free: not available here (0x%08x)", (unsigned)free_bytes);
        else
            rubi_log("RubiMain stack free: %d of %u B", free_bytes, (unsigned)RUBI_STACK_RESIDENT);
    }
    rubi_log_flush();
#endif
#ifdef RUBI_DEBUG
    rubi_debug_main(); /* the memory probe: the nub, then a line every 10 s; it does not return */
#endif
    for (;;) {
        if (g_rubi.ppsspp) /* PPSSPP 1.20.4 lacks ThreadManForKernel's sceKernelSleepThread, which returns at once
                            * there: without this the thread spins [measured: PPSSPPHeadless's log, NID 0x9ACE131E] */
            sceKernelDelayThread(60u * 1000u * 1000u);
        else
            sceKernelSleepThread();
    }
    return 0;
}

int module_start(SceSize args, void *argp)
{
    SceUID th;
    int decision, reset = 0;
    unsigned buttons;
    find_dir(args, argp);
    /* The boot guard runs first: before any hook, thread or allocation (AGENTS.md, memory rule 7). */
    g_rubi.safe = rubi_boot_init();
    buttons = start_buttons();
    if (rubi_start_wants_reset(buttons)) {
        rubi_boot_reset(); /* L + R: a fresh record, and this start is a normal one (design §7, §12) */
        g_rubi.safe = 0;
        reset = 1;
    }
    rubi_log_trim_at_start();
    if (g_rubi.safe) { /* decided before any further read: no partition query, no disc read */
        rubi_log("Rubi for PSP %s (%s) started, data %s", RUBI_VERSION, RUBI_BUILD, g_rubi.dir);
        return inert(rubi_start_reason(RUBI_START_INERT_SAFE, rubi_boot_sticky()));
    }
    g_rubi.ppsspp = rubi_probe_detect_ppsspp((int)args);
    rubi_discid_read(g_rubi.disc_id);
    rubi_log("Rubi for PSP %s (%s) started: game %s, platform %s, data %s", RUBI_VERSION, RUBI_BUILD,
             g_rubi.disc_id[0] ? g_rubi.disc_id : "none", g_rubi.ppsspp ? "PPSSPP" : "PSP", g_rubi.dir);
    if (reset)
        rubi_log("L + R held at start: boot.txt was reset");
    decision = rubi_start_decide(0, g_rubi.disc_id[0] != 0, rubi_start_l_held(buttons));
    if (decision != RUBI_START_RUN)
        return inert(rubi_start_reason(decision, 0));
    rubi_mem_init();
    rubi_probe_log("start");
#ifdef RUBI_DEBUG
    rubi_debug_start(); /* the probe's record, frame test and read test: before the game runs */
#endif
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
    g_rubi.started = 1; /* the log is RubiMain's from here */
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
