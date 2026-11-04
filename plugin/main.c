/* rubi.prx: the resident module (docs/design.md §3.1). It identifies the game and the platform, runs the boot guard,
 * logs the partitions' free sizes, hooks the game's display and controller calls, and keeps RubiMain, which loads,
 * freezes for, watches and unloads the overlay (plugin/overlay.c). */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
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

#ifdef RUBI_SELFTEST
/* Self-test builds only (never released): selftest.ini's script (core/selftest.c), read at start. */
static char script_text[2048];
static void read_script(void)
{
    char path[RUBI_PATH_MAX + 16];
    int n;
    rubi_path(path, sizeof(path), "selftest.ini");
    n = rubi_io_read(path, script_text, sizeof(script_text));
    if (n <= 0)
        return;
    rubi_selftest_parse(script_text, n, &g_rubi.script);
    rubi_log("selftest.ini: %d steps, %d refused (line %d), hang_ui %d; frame 0 is vcount %u",
             g_rubi.script.n, g_rubi.script.errors, g_rubi.script.first_bad, g_rubi.script.hang_ui,
             (unsigned)g_rubi.vcount0);
}
#endif

static int rubi_main(SceSize args, void *argp)
{
    uint32_t start = rubi_now_us(), last = start;
#ifdef RUBI_SELFTEST
    int probed = 0;
#endif
    (void)args;
    (void)argp;
    for (;;) {
        uint32_t now;
#ifdef RUBI_DEBUG
        sceKernelDelayThread(RUBI_FZ_SLICE_US); /* no overlay in the debug build: nothing wakes RubiMain early */
#else
        u32 bits = 0;
        SceUInt timeout = RUBI_FZ_SLICE_US;
        sceKernelWaitEventFlag(g_rubi.evf_main, RUBI_EV_WANT | RUBI_EV_WAKE, PSP_EVENT_WAITOR | PSP_EVENT_WAITCLEAR,
                               &bits, &timeout);
#endif
        if (g_rubi.rebooting) { /* the reboot phase: no new file or module call */
            sceKernelDelayThread(1000000);
            continue;
        }
        now = rubi_now_us();
        if (g_rubi.resumed) { /* a suspend: its gap does not count for the watchdog (design §6.1) */
            unsigned s = rubi_lock();
            g_rubi.resumed = 0;
            rubi_fz_gap(&g_rubi.fz, now - last);
            rubi_unlock(s);
        }
        last = now;
#ifndef RUBI_DEBUG
        rubi_overlay_step();
#endif
#ifdef RUBI_SELFTEST
        /* the probe again while the game runs, and RubiMain's free stack (PPSSPP shows only our share: its firmware
         * calls do not run on the guest stack) */
        if (!probed && now - start >= 10u * 1000u * 1000u && g_rubi.fz.state == RUBI_FZ_IDLE) {
            int free_bytes = sceKernelGetThreadStackFreeSize(0); /* an error code under PPSSPP, which lacks the call */
            probed = 1;
            rubi_probe_log("10s");
            if (free_bytes < 0)
                rubi_log("RubiMain stack free: not available here (0x%08x)", (unsigned)free_bytes);
            else
                rubi_log("RubiMain stack free: %d of %u B", free_bytes, (unsigned)RUBI_STACK_RESIDENT);
            rubi_log_flush();
        }
#else
        (void)start;
#endif
#ifdef RUBI_DEBUG
        rubi_debug_step(); /* the memory probe: one step at a time (the debug build has no overlay) */
#endif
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
    rubi_probe_p2(&g_rubi.p2_start, &g_rubi.p2_size);
    g_rubi.vcount0 = (uint32_t)sceDisplayGetVcount();
#ifdef RUBI_SELFTEST
    read_script();
#endif
#ifndef RUBI_DEBUG
    rubi_session_start(); /* open=1 left by the last session keeps the overlay off this time */
    g_rubi.evf_freeze = sceKernelCreateEventFlag("RubiFreeze", PSP_EVENT_WAITMULTIPLE, 0, NULL);
    g_rubi.evf_main = sceKernelCreateEventFlag("RubiMain", PSP_EVENT_WAITMULTIPLE, 0, NULL);
    rubi_pad_init(&g_rubi.pad, RUBI_BTN_L | RUBI_BTN_R, 0); /* toggle_button = l+r (the settings part reads the key) */
    rubi_overlay_init();
    if (g_rubi.evf_freeze < 0 || g_rubi.evf_main < 0) {
        rubi_log("event flags not created: 0x%08x, 0x%08x", (unsigned)g_rubi.evf_freeze, (unsigned)g_rubi.evf_main);
        return inert("no event flags: Rubi stays off for this game session");
    }
#endif
    th = rubi_thread_create(RUBI_ITEM_RESIDENT_STACK, "RubiMain", rubi_main, RUBI_PRIO_MAIN, RUBI_STACK_RESIDENT);
    if (th < 0) {
        /* Without its thread the module cannot work: unload complete, so a memory shortage costs no safe start. */
        rubi_log("RubiMain not created: 0x%08x", (unsigned)th);
        return inert("no thread: Rubi stays off for this game session");
    }
    main_thread = th;
    g_rubi.main_thread = th;
#ifndef RUBI_DEBUG
    if (g_rubi.overlay_off)
        g_rubi.pad.enabled = 0; /* L and R pass straight through */
    if (rubi_hooks_install() < 0 && !g_rubi.overlay_off) {
        g_rubi.overlay_off = 1;
        g_rubi.overlay_off_why = "the hooks are not all in place";
        g_rubi.pad.enabled = 0;
    }
    if (g_rubi.overlay_off)
        rubi_log("overlay: off for this session (%s)", g_rubi.overlay_off_why);
    rubi_sysevent_install();
    /* Stage 2: the hooks are in (design §12). The first close or the exit writes ok. A write at start. */
    rubi_boot_mark(2);
#else
    /* The debug build installs no hook (part 1's memory probe build): its start is complete once module_start has
     * run, as before the display part; its probe guards its own steps (probe.txt). A write at start. */
    rubi_boot_mark(4);
#endif
    sceKernelStartThread(th, 0, NULL);
    rubi_log("ledger: kernel %u B (module %u, stack %u), game %u B",
             (unsigned)rubi_ledger_pool_current(&g_rubi.ledger, RUBI_POOL_KERNEL),
             (unsigned)rubi_ledger_current(&g_rubi.ledger, RUBI_ITEM_RESIDENT_MODULE),
             (unsigned)rubi_ledger_current(&g_rubi.ledger, RUBI_ITEM_RESIDENT_STACK),
             (unsigned)rubi_ledger_pool_current(&g_rubi.ledger, RUBI_POOL_GAME));
    rubi_log_flush();
    g_rubi.started = 1; /* the log is RubiMain's from here */
    return 0;
}

/* The firmware's reboot phase (design §12, ADR-0011): every exit (the game's sceKernelExitGame, the HOME menu, ARK-4's
 * exit chords) ends in LoadExec, which calls each started kernel module's module_reboot_phase with phase 3, then 2,
 * on its own 32 KiB thread, with the module manager's lock held [cited: uOFW loadexec.c:1489-1506, rebootModule.c:26,
 * :128-152]. Phase 3 writes ok, open=0 and the note in place; no module-manager call. */
int module_reboot_phase(int phase, void *argp, int a3, int a4)
{
    (void)argp;
    (void)a3;
    (void)a4;
    if (phase == 3)
        rubi_exit_marks();
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    /* On a PSP, leaving a game reboots the kernel and this does not run (ADR-0011); a CFW that unloads plugins
     * finds the game released, the hooks given back and no thread of ours left running in unloaded code. The UI
     * module, if one is loaded, stays (RubiMain unloads it only after RubiUi exits). */
    if (main_thread >= 0) {
#ifndef RUBI_DEBUG
        rubi_hooks_uninstall();
        rubi_sysevent_uninstall();
#endif
        rubi_thread_delete(RUBI_ITEM_RESIDENT_STACK, main_thread, RUBI_STACK_RESIDENT);
    }
    main_thread = -1;
    return 0;
}
