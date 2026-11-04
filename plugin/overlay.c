/* RubiMain's side of the overlay (design §3.4, §4, §6.1, §6.5): on the hotkey, the preflight and the UI module's load
 * and start while the game runs; the arm; from the arm to the release the watchdog, with RubiMain at 0x2F above RubiUi
 * (0x30); after the release, the unload once RubiUi has exited, and the leak check. No module-manager call is made
 * while a game thread is held: the load happens before the arm, the unload after the release [cited: uOFW
 * modulemgr.c:1376-1405, one lock for every load and unload]. Also the RubiHost the UI module works through. */
#include <pspkernel.h>
#include <pspthreadman.h>
#include <pspsysmem_kernel.h>
#include <string.h>
#include "rubi.h"
#include "../include/rubi_preflight.h"
#include "../include/rubi_session.h"

#define E_NOT_DORMANT 0x800201A4u /* SCE_KERNEL_ERROR_NOT_DORMANT: the thread still runs */
#define E_NO_FILE 0x80010002u     /* SCE_ERROR_ERRNO_ENOENT: sceIoOpen's, which the loader returns [cited: uOFW
                                   * src/kd/modulemgr/loadModule.c:64-67] */
#define E_NO_FILE_PPSSPP 0x8002012Fu /* SCE_KERNEL_ERROR_NOFILE: PPSSPP's [cited: PPSSPP sceKernelModule.cpp:1905] */
#define READY_WAIT_US 3000000u    /* RubiUi takes its base buffers [estimate: a few ms; 3 s covers a slow PSP] */

static RubiHost host; /* initialised below, with its callbacks */
static SceUID ui_mod = -1;
static int32_t free_before = -1;
static uint32_t t_chord, t_loaded, t_armed;
static int frozen_seen, prio_warned;

/* ---- the platform's side of a release (core/freeze.c calls these in the design's order) */

static unsigned op_lock(void *c)
{
    (void)c;
    return rubi_lock();
}
static void op_unlock(void *c, unsigned s)
{
    (void)c;
    rubi_unlock(s);
}
static int op_ui_alive(void *c)
{
    (void)c;
    if (!host.ui || host.ui->thread <= 0)
        return 0; /* the UI module's start did not get as far as RubiUi */
    return (uint32_t)sceKernelGetThreadExitStatus(host.ui->thread) == E_NOT_DORMANT;
}
static void prio(const char *who, int thread, int p)
{
    int rc = sceKernelChangeThreadPriority(thread, p);
#ifdef RUBI_SELFTEST
    rubi_log("priority: %s to 0x%02x (0x%08x)", who, (unsigned)p, (unsigned)rc); /* the tests check the order */
#else
    (void)who;
#endif
    if (rc < 0 && !prio_warned) {
        prio_warned = 1; /* PPSSPP 1.20.4's ThreadManForKernel lacks the call [cited: PPSSPP sceKernel.cpp:894-960] */
        rubi_log("thread priorities: not available here (0x%08x)", (unsigned)rc);
    }
}
static void op_ui_priority(void *c, int p)
{
    (void)c;
    if (host.ui && host.ui->thread > 0)
        prio("RubiUi", host.ui->thread, p);
}
static void op_main_priority(void *c, int p)
{
    (void)c;
    prio("RubiMain", g_rubi.main_thread, p);
}
static void op_release(void *c)
{
    (void)c;
#ifdef RUBI_SELFTEST
    rubi_log("release: the game goes on");
#endif
    sceKernelSetEventFlag(g_rubi.evf_freeze, RUBI_EV_RELEASE);
}
static void op_input(void *c, int drain)
{
    (void)c;
    rubi_pad_release(drain);
}
static const RubiFreezeOps ops = {op_lock, op_unlock, op_ui_alive, op_ui_priority, op_main_priority, op_release,
                                  op_input, NULL};

/* ---- RubiHost, called by RubiUi */

static void *h_alloc(const char *name, uint32_t bytes, int *uid) { return rubi_mem_extra_alloc(name, bytes, uid); }
static void h_free(int uid) { rubi_mem_extra_free(uid); }
static int h_input(RubiInput *in)
{
    in->buttons = rubi_raw_buttons(&in->lx, &in->ly);
    in->time_us = rubi_now_us();
    return 0;
}
static void h_log(const char *line) { rubi_log("%s", line); }

/* A write for RubiUi: only while the game is held by an open that was not aborted and the game is not ending; counted
 * in io_busy, which the reboot phase waits for (design §12). */
static int frozen_write_begin(void)
{
    unsigned s = rubi_lock();
    int ok = g_rubi.fz.state == RUBI_FZ_FROZEN && !g_rubi.fz.abort && !g_rubi.rebooting;
    if (ok)
        g_rubi.io_busy++;
    rubi_unlock(s);
    return ok;
}
static void write_end(void)
{
    unsigned s = rubi_lock();
    if (g_rubi.io_busy > 0)
        g_rubi.io_busy--;
    rubi_unlock(s);
}
static int h_io_begin(void)
{
    unsigned s = rubi_lock();
    int ok = !g_rubi.rebooting;
    if (ok)
        g_rubi.io_busy++;
    rubi_unlock(s);
    return ok;
}
static void h_io_end(void)
{
    unsigned s = rubi_lock();
    if (g_rubi.io_busy > 0)
        g_rubi.io_busy--;
    rubi_unlock(s);
}
static int h_log_flush(void)
{
    int rc;
    if (!frozen_write_begin())
        return 0; /* the game runs again: no write during play (design §11) */
    rc = rubi_log_flush();
    write_end();
    return rc;
}
static int h_state(void) { return g_rubi.fz.state; }
static void h_ready(int how) { sceKernelSetEventFlag(g_rubi.evf_main, how == RUBI_READY_OK ? RUBI_EV_READY : RUBI_EV_NOMEM); }
static int h_may_draw(void) { return rubi_fz_may_draw(&g_rubi.fz); }
static void h_heartbeat(void)
{
    unsigned s = rubi_lock();
    rubi_fz_heartbeat(&g_rubi.fz, rubi_now_us());
    rubi_unlock(s);
}
static void h_busy(uint32_t ms)
{
    unsigned s = rubi_lock();
    rubi_fz_busy(&g_rubi.fz, rubi_now_us(), ms * 1000u);
    rubi_unlock(s);
}
/* The frame is validated and drawn (while frozen): open=1; the note it said is cleared with the same write. */
static void h_opened(void)
{
    if (!frozen_write_begin())
        return; /* released meanwhile (the watchdog) or ending: no open=1 */
    g_rubi.fz.opened = 1;
    g_rubi.note = RUBI_NOTE_NONE;
    rubi_session_mark(1);
    write_end();
}
static int h_close_request(void) { return g_rubi.close_request; }
/* The UI ends the open. write_marks: open=0 and ok while still frozen (not for a suspend, not after an abort). */
static void h_end(int reason, int write_marks)
{
    if (g_rubi.fz.opened && !write_marks)
        rubi_session_forget_open(); /* a suspend's close writes nothing: open=0 goes with the next write */
    if (write_marks && frozen_write_begin()) {
        if (g_rubi.fz.opened) {
            rubi_session_close_marks();
            rubi_log("close: boot.txt open=0, stage 4 (ok)");
        }
        rubi_log_flush(); /* the last write while the game is frozen */
        write_end();
    }
    rubi_fz_close(&g_rubi.fz, reason, rubi_now_us(), &ops);
    sceKernelSetEventFlag(g_rubi.evf_main, RUBI_EV_WAKE);
}

/* RubiHost's constant fields, as data (the module's row has little room for code) */
static RubiHost host = {
    .size = sizeof(RubiHost),
    .api = RUBI_API_VERSION,
    .data_dir = g_rubi.dir,
    .disc_id = g_rubi.disc_id,
    .alloc = h_alloc,
    .free = h_free,
    .input = h_input,
    .log = h_log,
    .log_flush = h_log_flush,
    .io_begin = h_io_begin,
    .io_end = h_io_end,
    .state = h_state,
    .ready = h_ready,
    .may_draw = h_may_draw,
    .heartbeat = h_heartbeat,
    .busy = h_busy,
    .opened = h_opened,
    .close_request = h_close_request,
    .end = h_end,
};

void rubi_overlay_init(void)
{
    rubi_fz_init(&g_rubi.fz);
    host.ppsspp = g_rubi.ppsspp;
#ifdef RUBI_SELFTEST
    host.selftest = 1;
    host.hang_ui = g_rubi.script.hang_ui;
#endif
    host.p2_start = g_rubi.p2_start;
    host.p2_size = g_rubi.p2_size;
}

/* ---- RubiMain's steps */

static uint32_t ms_since(uint32_t t) { return (rubi_now_us() - t) / 1000u; }

static void cancel(int reason)
{
    rubi_fz_close(&g_rubi.fz, reason, rubi_now_us(), &ops);
}

static void log_candidates(const RubiPreflight *pf)
{
    int i;
    for (i = 0; i < pf->n; i++) {
        const RubiCandidate *c = &pf->c[i];
        if (!c->passed)
            rubi_log("preflight p%d: not used (%s, query 0x%08x, size %u, attr %u)", c->pid, c->why, (unsigned)c->rc,
                     (unsigned)c->size, (unsigned)c->attr);
        else
            rubi_log("preflight p%d: free %d, largest %d, reserve %u: %s tier", c->pid, (int)c->total_free,
                     (int)c->largest, (unsigned)c->reserve, rubi_tier_name(c->tier));
    }
}

static void off_for_session(const char *why)
{
    g_rubi.overlay_off = 1;
    g_rubi.overlay_off_why = why;
    g_rubi.pad.enabled = 0;
}

static __attribute__((noinline)) void load_and_arm(void)
{
    RubiPreflight pf;
    char path[RUBI_PATH_MAX + 16];
    int status = 0, rc;
    u32 bits = 0;
    SceUInt timeout = READY_WAIT_US;
    const RubiProbeOps *po = rubi_probe_ops();
    unsigned s;
    if (g_rubi.rebooting)
        return;
    t_chord = rubi_now_us();
    frozen_seen = 0;
    rubi_log("open: L + R (%d ms between the first trigger and the chord)", (int)(rubi_pad_chord_gap(&g_rubi.pad) / 1000));
    rubi_preflight(po, g_rubi.ppsspp, g_rubi.p2_start, g_rubi.p2_size, &pf);
    log_candidates(&pf);
    if (pf.tier == RUBI_OPEN_LOG_ONLY) {
        rubi_log("open: not enough memory anywhere (full tier %u B): nothing opens", (unsigned)pf.full_need);
        g_rubi.note = RUBI_NOTE_MEMORY;
        cancel(RUBI_END_MEMORY);
        return;
    }
    host.partition = pf.partition;
    host.tier = pf.tier;
    host.limit = pf.limit;
    host.largest = pf.c[pf.chosen].largest;
    host.full_need = pf.full_need;
    host.reserve = pf.c[pf.chosen].reserve;
    host.note = g_rubi.note;
    host.ui = NULL;
    host.ui_api = 0;
    host.ui_status = 0;
    g_rubi.close_request = RUBI_CLOSE_NONE;
    free_before = po->total_free(po->ctx, pf.partition);
    rubi_mem_extra_set(pf.partition);
    rubi_path(path, sizeof(path), "rubi_ui.prx");
    sceKernelClearEventFlag(g_rubi.evf_main, ~(RUBI_EV_READY | RUBI_EV_NOMEM));
    ui_mod = rubi_mem_ui_load(path, pf.partition);
    if (ui_mod < 0) {
        if ((uint32_t)ui_mod == E_NO_FILE || (uint32_t)ui_mod == E_NO_FILE_PPSSPP) {
            rubi_log("open: %s is missing (0x%08x): overlay off for the session", path, (unsigned)ui_mod);
            g_rubi.note = RUBI_NOTE_UI;
            off_for_session("rubi_ui.prx is missing");
        } else { /* no room after all, or a busy loader: this open fails, the next may work (design §3.4) */
            rubi_log("open: %s did not load into p%d (0x%08x)", path, pf.partition, (unsigned)ui_mod);
            g_rubi.note = RUBI_NOTE_MEMORY;
        }
        cancel(RUBI_END_LOAD);
        return;
    }
    rc = rubi_mem_ui_start(ui_mod, &host, &status);
    t_loaded = rubi_now_us();
    if (rc < 0 || status != 0) {
        if (host.ui_api && host.ui_api != RUBI_API_VERSION)
            rubi_log("open: Reinstall Rubi: rubi.prx and rubi_ui.prx are from different builds (API %u and %u)",
                     (unsigned)RUBI_API_VERSION, (unsigned)host.ui_api);
        else
            rubi_log("open: rubi_ui.prx did not start (0x%08x, status %d, RubiUi 0x%08x)", (unsigned)rc, status,
                     (unsigned)host.ui_status);
        g_rubi.note = RUBI_NOTE_UI;
        off_for_session("rubi_ui.prx refused to start");
        cancel(RUBI_END_LOAD);
        return; /* the reap unloads it */
    }
    rubi_log("open: rubi_ui.prx loaded into p%d and started in %u ms (%s tier, %u B allowed)", pf.partition,
             (unsigned)((t_loaded - t_chord) / 1000u), rubi_tier_name(pf.tier), (unsigned)pf.limit);
    rc = sceKernelWaitEventFlag(g_rubi.evf_main, RUBI_EV_READY | RUBI_EV_NOMEM, PSP_EVENT_WAITOR | PSP_EVENT_WAITCLEAR,
                                &bits, &timeout);
    if (rc < 0 || !(bits & RUBI_EV_READY)) {
        rubi_log("open: RubiUi %s", rc < 0 ? "did not get ready" : "could not take its buffers");
        if (bits & RUBI_EV_NOMEM)
            g_rubi.note = RUBI_NOTE_MEMORY;
        cancel(rc < 0 ? RUBI_END_LOAD : RUBI_END_MEMORY);
        return;
    }
    /* the chord window passes first: until then ARK-4's exit chords can still cancel the open (the hooks hide the
     * buttons from the game, but not from ARK-4's hooks: docs/display.md) */
    for (;;) {
        uint32_t left = rubi_fz_settle_left(&g_rubi.fz, rubi_now_us());
        if (!left || g_rubi.fz.state != RUBI_FZ_LOADING)
            break;
        sceKernelDelayThread(left > 20000u ? 20000u : left);
    }
    /* the watchdog runs here from the arm to the release, above RubiUi (design §6.1) */
    op_main_priority(NULL, RUBI_PRIO_WATCHDOG);
    sceKernelClearEventFlag(g_rubi.evf_freeze, ~RUBI_EV_RELEASE);
    s = rubi_lock();
    rc = rubi_fz_arm(&g_rubi.fz, rubi_now_us());
    rubi_unlock(s);
    t_armed = rubi_now_us();
    if (!rc) {
        op_main_priority(NULL, RUBI_PRIO_MAIN); /* ended meanwhile (the exit chord) */
        rubi_log("open: cancelled before the arm (%s)", rubi_fz_reason_name(g_rubi.fz.reason));
        return;
    }
    rubi_log("open: armed %u ms after the chord", (unsigned)((t_armed - t_chord) / 1000u));
}

static __attribute__((noinline)) void watch(void)
{
    int v = rubi_fz_watchdog(&g_rubi.fz, rubi_now_us(), &ops);
    if (g_rubi.fz.state == RUBI_FZ_FROZEN && !frozen_seen) { /* logged, not written: RubiMain makes no file call
                                                                  * between the arm and the release (a write here could
                                                                  * wait behind RubiUi's own Memory Stick call) */
        frozen_seen = 1;
        static const char *const calls[] = {"?", "sceDisplaySetFrameBuf", "sceDisplaySetFrameBuf(NEXTFRAME)",
                                            "sceDisplayWaitVblankStart", "sceDisplayWaitVblank",
                                            "sceDisplayWaitVblankStartMulti"};
        rubi_log("frozen: in %s, %u ms after the arm (thread 0x%x); %u waits refused before",
                 calls[g_rubi.frozen_call <= RUBI_CALL_WAIT_MULTI ? g_rubi.frozen_call : 0],
                 (unsigned)((g_rubi.fz.frozen_us - t_armed) / 1000u), (unsigned)g_rubi.fz.frozen_thread,
                 (unsigned)g_rubi.fz.refused_waits);
    }
    switch (v) {
    case RUBI_WD_CANCEL_BUSY:
        g_rubi.note = RUBI_NOTE_BUSY;
        rubi_log("open: cancelled: no frame within 0.5 s of the arm (loading?)");
        break;
    case RUBI_WD_CANCEL_GONE:
        g_rubi.note = RUBI_NOTE_WATCHDOG;
        off_for_session("RubiUi ended before the freeze");
        rubi_log("open: cancelled: RubiUi ended before the freeze; overlay off for the session");
        break;
    case RUBI_WD_RELEASE_HANG:
    case RUBI_WD_RELEASE_GONE:
        /* kept in RAM: a write now could hang behind a UI stuck in a Memory Stick call (design §6.1); the exit writes
         * it, with the note */
        g_rubi.note = RUBI_NOTE_WATCHDOG;
        off_for_session("the watchdog released the game");
        rubi_log("watchdog: released the game %u ms after the freeze (%s); overlay off for the session",
                 (unsigned)((rubi_now_us() - g_rubi.fz.frozen_us) / 1000u),
                 v == RUBI_WD_RELEASE_HANG ? "no heartbeat for 2 s" : "RubiUi ended");
        break;
    default:
        break;
    }
}

static __attribute__((noinline)) void reap(void)
{
    const RubiProbeOps *po = rubi_probe_ops();
    uint32_t bytes = 0;
    int blocks, rc;
    int32_t after;
    unsigned s;
    if (ui_mod >= 0 && op_ui_alive(NULL))
        return; /* RubiUi still runs: the module and its pool stay until it exits */
    host.ui = NULL; /* it lives in the UI module */
    if (ui_mod >= 0) {
        rc = rubi_mem_ui_unload(ui_mod);
        ui_mod = -1;
        rubi_log("released: %s; %u calls held, %u in interrupts skipped; unloaded (0x%08x) %u ms after the chord",
                 rubi_fz_reason_name(g_rubi.fz.reason), (unsigned)g_rubi.fz.held_calls,
                 (unsigned)g_rubi.fz.intr_skips, (unsigned)rc, (unsigned)ms_since(t_chord));
    }
    blocks = rubi_mem_extra_outstanding(&bytes);
    if (blocks)
        rubi_mem_extra_free_all(); /* RubiUi left them: given back here, and logged as a leak below */
    after = host.partition > 0 && free_before >= 0 ? po->total_free(po->ctx, host.partition) : -1;
    if (free_before >= 0)
        rubi_log("extra pool after the close: %u B, %d blocks; p%d free %d B before, %d B after%s",
                 (unsigned)bytes, blocks, host.partition, (int)free_before, (int)after,
                 after == free_before && blocks == 0 ? "" : blocks ? " (a leak: freed now)" : " (a leak)");
    free_before = -1;
    host.ui = NULL;
    rubi_mem_extra_set(-1);
    /* back below every game thread (a cancel from the exit chord made no priority change) */
    op_main_priority(NULL, g_rubi.fz.disabled ? RUBI_PRIO_MAIN_AFTER_WD : RUBI_PRIO_MAIN);
    s = rubi_lock();
    rubi_fz_done(&g_rubi.fz);
    rubi_unlock(s);
}

void rubi_overlay_step(void)
{
    switch (g_rubi.fz.state) {
    case RUBI_FZ_LOADING:
        load_and_arm();
        break;
    case RUBI_FZ_ARMED:
    case RUBI_FZ_FROZEN:
        watch();
        break;
    case RUBI_FZ_RELEASED:
        if (!g_rubi.rebooting)
            reap();
        break;
    default:
        break;
    }
}

/* The suspend query (sysevent.c): close the overlay before the suspend is allowed, writing nothing (design §6.6). */
void rubi_overlay_suspend(void)
{
    int i;
    if (g_rubi.fz.state == RUBI_FZ_IDLE || g_rubi.fz.state == RUBI_FZ_RELEASED)
        return;
    g_rubi.close_request = RUBI_CLOSE_SUSPEND;
    for (i = 0; i < 30 && (g_rubi.fz.state == RUBI_FZ_FROZEN || g_rubi.fz.state == RUBI_FZ_ARMED); i++)
        if (sceKernelDelayThread(10000) < 0)
            break; /* this context cannot wait: the UI closes on its own */
}
