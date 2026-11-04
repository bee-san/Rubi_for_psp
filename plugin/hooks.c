/* The display and controller hooks (design §6.1, §7, §14).
 *
 * On a CFW: sctrlHENFindFunction finds each user export and sctrlHENPatchSyscall points its syscall-table entries here
 * [cited: ARK-4 common/include/systemctrl.h:400, :499; core/systemctrl/src/sctrl_hen.c:113-134], so every user-mode
 * call of the game (and of its utility dialogs) comes through, while kernel callers (RubiUi, the firmware) go straight
 * to the driver. ARK-4 hooks the controller functions themselves (HIJACK_FUNCTION on sceCtrl_driver [cited: ARK-4
 * core/systemctrl/src/exitgame.c:297-310]), so the original we call here runs ARK-4's exit-chord check on the driver's
 * output before this file filters it.
 *
 * Under PPSSPP (no SystemControl): the game module's import stubs are rewritten to jump here, and the stub's two words
 * become the trampoline that calls the original. That path jumps from user code into kernel memory, which only PPSSPP
 * allows, so it runs only when the start detected PPSSPP (core/probe.c). PPSSPP has neither sceKernelIsIntrContext nor
 * sceCtrlSetButtonIntercept [measured: review round 2, ctxprobe]: there the context test is skipped (its own waits
 * refuse in an interrupt) and the buttons are hidden here only.
 *
 * Everything below runs on the game's threads: bounded work with address checks, no allocation, no file I/O, no
 * locks (the critical section is interrupts suspended for a few loads and stores), no call into the UI module. Only
 * the display hook waits, and only while the overlay is open; the exit hook (PPSSPP) writes boot.txt as the game ends.
 * check_psp.py holds every hook_* function and what it calls to a 256 B frame. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspctrl_kernel.h>
#include <pspdisplay.h>
#include <pspthreadman.h>
#include <pspintrman.h>
#include <psploadcore.h>
#include <pspmodulemgr.h>
#include <psputilsforkernel.h>
#include <string.h>
#include "rubi.h"

/* SystemControl (ARK-4, PRO, ME): declared here to keep its header's types out */
unsigned int sctrlHENFindFunction(char *modname, char *libname, unsigned int nid);
void sctrlHENPatchSyscall(void *addr, void *newaddr);
int sctrlKernelQuerySystemCall(void *func_addr);
int sceKernelIsIntrContext(void);

#define E_NOT_LINKED 0x8002013Au   /* SCE_KERNEL_ERROR_LIBRARY_NOT_YET_LINKED: the import has no export */
#define E_WAIT_TIMEOUT 0x800201A8u /* SCE_KERNEL_ERROR_WAIT_TIMEOUT */

/* ---- the originals (a CFW: the driver's export; PPSSPP: the trampoline) */
static int (*o_setfb)(void *, int, int, int);
static int (*o_wvs)(void), (*o_wvscb)(void), (*o_wv)(void), (*o_wvcb)(void);
static int (*o_wvm)(int), (*o_wvmcb)(int);
static int (*o_peek_pos)(SceCtrlData *, int), (*o_peek_neg)(SceCtrlData *, int);
static int (*o_read_pos)(SceCtrlData *, int), (*o_read_neg)(SceCtrlData *, int);
static int (*o_peek_pos2)(int, void *, int), (*o_peek_neg2)(int, void *, int);
static int (*o_read_pos2)(int, void *, int), (*o_read_neg2)(int, void *, int);
static int (*o_peek_latch)(SceCtrlLatch *), (*o_read_latch)(SceCtrlLatch *);
static void (*o_exit)(void);
static void (*o_exit_status)(int);

/* ---- the freeze at a display call (design §6.1 steps 3-4) */

static void intercept_apply(void);

/* On entry: what to do with this call. *thread: the caller's UID (0 in an interrupt). */
static int display_enter(int *thread, int call)
{
    int intr, act;
    unsigned s;
    if (g_rubi.fz.state != RUBI_FZ_ARMED && g_rubi.fz.state != RUBI_FZ_FROZEN)
        return RUBI_FZ_PASS; /* the overlay is closed: nothing to do, no kernel call */
    intr = g_rubi.ppsspp ? 0 : sceKernelIsIntrContext() != 0;
    *thread = intr ? 0 : sceKernelGetThreadId();
    s = rubi_lock();
    act = rubi_fz_display(&g_rubi.fz, intr, *thread, rubi_now_us());
    if (act == RUBI_FZ_FREEZE) {
        rubi_pad_masked(&g_rubi.pad);
        g_rubi.frozen_call = call;
        /* in the same critical section as the freeze: no release and no drain can come between them (the driver's
         * intercept calls only suspend interrupts themselves, which nests) */
        intercept_apply();
    }
    rubi_unlock(s);
    return act;
}

/* Waits (not CB: the frozen thread's callbacks do not run; HOME and suspend close the overlay first) in 100 ms slices
 * until the release; a refused wait passes the call through. */
static void display_wait(int claimed, int thread)
{
    for (;;) {
        u32 bits = 0;
        SceUInt timeout = RUBI_FZ_SLICE_US;
        uint32_t k1 = rubi_k1_set(0);
        int rc = sceKernelWaitEventFlag(g_rubi.evf_freeze, RUBI_EV_RELEASE, PSP_EVENT_WAITOR, &bits, &timeout), how, r;
        unsigned s;
        rubi_k1_restore(k1);
        how = rc >= 0 ? RUBI_WAIT_RELEASED : (uint32_t)rc == E_WAIT_TIMEOUT ? RUBI_WAIT_TIMEOUT : RUBI_WAIT_REFUSED;
        s = rubi_lock();
        r = rubi_fz_waited(&g_rubi.fz, how, claimed, thread);
        rubi_unlock(s);
        if (r == RUBI_FZ_WAIT_DONE)
            return;
    }
}

#define DISPLAY_BODY(id, call)                                                                                         \
    int thread = 0, act = display_enter(&thread, id), rc;                                                              \
    if (act == RUBI_FZ_SKIP)                                                                                           \
        return 0; /* an interrupt handler while frozen: nothing may flip the display under the overlay */            \
    if (act == RUBI_FZ_HOLD)                                                                                           \
        display_wait(0, thread);                                                                                       \
    rc = call;                                                                                                         \
    if (act == RUBI_FZ_FREEZE)                                                                                         \
        display_wait(1, thread);                                                                                       \
    return rc

static int hook_setfb(void *top, int stride, int fmt, int sync)
{
    DISPLAY_BODY(sync == PSP_DISPLAY_SETBUF_NEXTFRAME ? RUBI_CALL_SETFB_NEXT : RUBI_CALL_SETFB, o_setfb(top, stride, fmt, sync));
}
static int hook_wvs(void) { DISPLAY_BODY(RUBI_CALL_WAIT_START, o_wvs()); }
static int hook_wvscb(void) { DISPLAY_BODY(RUBI_CALL_WAIT_START, o_wvscb()); }
static int hook_wv(void) { DISPLAY_BODY(RUBI_CALL_WAIT, o_wv()); }
static int hook_wvcb(void) { DISPLAY_BODY(RUBI_CALL_WAIT, o_wvcb()); }
static int hook_wvm(int n) { DISPLAY_BODY(RUBI_CALL_WAIT_MULTI, o_wvm(n)); }
static int hook_wvmcb(int n) { DISPLAY_BODY(RUBI_CALL_WAIT_MULTI, o_wvmcb(n)); }

/* ---- the controller (design §7) */

#ifdef RUBI_SELFTEST
static uint32_t script_frame(void) { return (uint32_t)sceDisplayGetVcount() - g_rubi.vcount0; }
#endif

/* Self-test builds: from its first step on, the script stands in for the pad. */
static int script_on(void)
{
#ifdef RUBI_SELFTEST
    int active = 0;
    if (g_rubi.script.n)
        rubi_selftest_buttons(&g_rubi.script, script_frame(), &active);
    g_rubi.script_active = active;
    return active;
#else
    return 0;
#endif
}

uint32_t rubi_raw_buttons(uint8_t *lx, uint8_t *ly)
{
    SceCtrlData d;
    uint32_t k1;
    int r;
#ifdef RUBI_SELFTEST
    if (g_rubi.script.n) {
        int active;
        uint32_t b = rubi_selftest_buttons(&g_rubi.script, script_frame(), &active);
        if (active) {
            *lx = *ly = 128;
            return b;
        }
    }
#endif
    d.Buttons = 0;
    d.Lx = d.Ly = 128;
    k1 = rubi_k1_set(0); /* the kernel buffer: what the player holds, HOME included */
    r = sceCtrlPeekBufferPositive(&d, 1);
    rubi_k1_restore(k1);
    *lx = d.Lx;
    *ly = d.Ly;
    return r > 0 ? d.Buttons : 0;
}

/* The game's buffer lies in user memory: P2, or P5 (the volatile 4 MiB a game may lock, 0x08400000). */
static int user_ok(const void *p, uint32_t len)
{
    uint32_t a = (uint32_t)p, phys = a & 0x1FFFFFFFu, start = g_rubi.p2_start & 0x1FFFFFFFu;
    if (a >= 0x80000000u || phys + len < phys)
        return 0;
    return (phys >= start && phys + len <= start + g_rubi.p2_size) ||
           (phys >= 0x08400000u && phys + len <= 0x08800000u);
}

static uint32_t ic_get(void *c, uint32_t b)
{
    (void)c;
    return (uint32_t)sceCtrlGetButtonIntercept(b);
}
static uint32_t ic_set(void *c, uint32_t b, uint32_t m)
{
    (void)c;
    return (uint32_t)sceCtrlSetButtonIntercept(b, m);
}
static const RubiInterceptOps ic_ops = {ic_get, ic_set, NULL};

/* The freezing display call (a game thread, interrupts suspended): every game button IGNOREd by the driver too, each
 * bit's mode saved. */
static void intercept_apply(void)
{
    uint32_t k1;
    if (!g_rubi.use_intercept || g_rubi.fz.state != RUBI_FZ_FROZEN)
        return;
    k1 = rubi_k1_set(0);
    rubi_intercept_apply(&g_rubi.intercept, &ic_ops);
    rubi_k1_restore(k1);
}

void rubi_hooks_intercept_restore(void)
{
    uint32_t k1 = rubi_k1_set(0);
    rubi_intercept_restore(&g_rubi.intercept, &ic_ops);
    rubi_k1_restore(k1);
}

void rubi_pad_release(int drain)
{
    unsigned s = rubi_lock();
    rubi_pad_close(&g_rubi.pad, drain);
    if (!drain && g_rubi.intercept.applied)
        rubi_hooks_intercept_restore(); /* everything passes at once */
    rubi_unlock(s);
}

static void pad_event(int ev)
{
    unsigned s;
    int ok;
    uint32_t k1;
    switch (ev) {
    case RUBI_PAD_EV_CHORD:
        s = rubi_lock();
        ok = rubi_fz_want(&g_rubi.fz, rubi_now_us());
        if (!ok)
            rubi_pad_close(&g_rubi.pad, 1); /* busy: the chord still never reaches the game */
        rubi_unlock(s);
        if (ok) {
            k1 = rubi_k1_set(0);
            sceKernelSetEventFlag(g_rubi.evf_main, RUBI_EV_WANT);
            rubi_k1_restore(k1);
        }
        break;
    case RUBI_PAD_EV_EXIT_CHORD:
        s = rubi_lock();
        rubi_fz_end(&g_rubi.fz, RUBI_END_EXIT_CHORD, rubi_now_us());
        rubi_unlock(s);
        k1 = rubi_k1_set(0);
        sceKernelSetEventFlag(g_rubi.evf_main, RUBI_EV_WAKE);
        rubi_k1_restore(k1);
        break;
    default: /* RUBI_PAD_EV_DRAINED: the intercept was given back where the drain was seen */
        break;
    }
}

/* The samples a buffer read returned: size 16 (SceCtrlData) or 48 (SceCtrlData2). */
static int ctrl_filter(int ret, void *data, int size, int negative)
{
    uint8_t *p = data, lx = 128, ly = 128;
    uint32_t raw = 0;
    int n, i, ev = RUBI_PAD_EV_NONE, use_raw, scripted;
    int64_t now;
    unsigned s;
    if (ret <= 0 || !data)
        return ret;
    scripted = script_on();
    if (!g_rubi.pad.enabled && g_rubi.pad.mode == RUBI_PAD_IDLE && !scripted)
        return ret; /* the overlay is off for the session: straight through */
    n = ret > 64 ? 64 : ret;
    if (!user_ok(data, (uint32_t)(n * size)))
        return ret;
    now = sceKernelGetSystemTimeWide();
    use_raw = rubi_pad_needs_raw(&g_rubi.pad) || scripted;
    if (use_raw)
        raw = rubi_raw_buttons(&lx, &ly);
    s = rubi_lock();
    for (i = 0; i < n; i++, p += size) {
        uint32_t b = *(uint32_t *)(p + 4), pos = negative ? ~b : b, out;
        int e;
        if (use_raw)
            pos = (pos & ~RUBI_PAD_GAME_BUTTONS) | (raw & RUBI_PAD_GAME_BUTTONS);
        out = rubi_pad_sample(&g_rubi.pad, pos, now, &e);
        if (e)
            ev = e;
        *(uint32_t *)(p + 4) = negative ? ~out : out;
        if (rubi_pad_hiding(&g_rubi.pad) || scripted) {
            p[8] = p[9] = 128; /* the nub centred while the buttons are hidden, as ARK-4's noanalog does */
            if (size > 16)
                p[10] = p[11] = 128;
        }
    }
    if (ev == RUBI_PAD_EV_DRAINED && g_rubi.intercept.applied)
        rubi_hooks_intercept_restore(); /* on the game's thread, in the drain's critical section */
    rubi_unlock(s);
    if (ev)
        pad_event(ev);
    return ret;
}

static int latch_filter(int ret, SceCtrlLatch *l)
{
    uint8_t lx, ly;
    uint32_t raw, cur;
    int ev = RUBI_PAD_EV_NONE;
    int64_t now;
    unsigned s;
    if (ret < 0 || !l || !user_ok(l, sizeof(*l)))
        return ret;
    if (!g_rubi.pad.enabled && g_rubi.pad.mode == RUBI_PAD_IDLE && !script_on())
        return ret;
    now = sceKernelGetSystemTimeWide();
    raw = rubi_raw_buttons(&lx, &ly); /* the latch alone does not say what is held now */
    s = rubi_lock();
    cur = rubi_pad_sample(&g_rubi.pad, raw, now, &ev);
    rubi_pad_latch(&g_rubi.pad, (const RubiLatch *)l, cur, (RubiLatch *)l);
    if (ev == RUBI_PAD_EV_DRAINED && g_rubi.intercept.applied)
        rubi_hooks_intercept_restore();
    rubi_unlock(s);
    if (ev)
        pad_event(ev);
    return ret;
}

static int hook_peek_pos(SceCtrlData *d, int n) { return ctrl_filter(o_peek_pos(d, n), d, 16, 0); }
static int hook_peek_neg(SceCtrlData *d, int n) { return ctrl_filter(o_peek_neg(d, n), d, 16, 1); }
static int hook_read_pos(SceCtrlData *d, int n) { return ctrl_filter(o_read_pos(d, n), d, 16, 0); }
static int hook_read_neg(SceCtrlData *d, int n) { return ctrl_filter(o_read_neg(d, n), d, 16, 1); }
static int hook_peek_pos2(int port, void *d, int n) { return ctrl_filter(o_peek_pos2(port, d, n), d, 48, 0); }
static int hook_peek_neg2(int port, void *d, int n) { return ctrl_filter(o_peek_neg2(port, d, n), d, 48, 1); }
static int hook_read_pos2(int port, void *d, int n) { return ctrl_filter(o_read_pos2(port, d, n), d, 48, 0); }
static int hook_read_neg2(int port, void *d, int n) { return ctrl_filter(o_read_neg2(port, d, n), d, 48, 1); }
static int hook_peek_latch(SceCtrlLatch *l) { return latch_filter(o_peek_latch(l), l); }
static int hook_read_latch(SceCtrlLatch *l) { return latch_filter(o_read_latch(l), l); }

/* PPSSPP runs no reboot phase [inference: design §12]: the game's own exit writes ok there. */
static void exit_game_hook(void)
{
    rubi_exit_marks();
    o_exit();
}
static void exit_game_status_hook(int status)
{
    rubi_exit_marks();
    o_exit_status(status);
}

/* ---- installing them */

enum { LIB_DISPLAY, LIB_CTRL, LIB_EXIT };
typedef struct {
    uint8_t lib;
    uint32_t nid;
    void *hook;
    void **orig;
} HookDef;

static const char *const lib_names[] = {"sceDisplay", "sceCtrl", "LoadExecForUser"};
static const char *const cfw_modules[] = {"sceDisplay_Service", "sceController_Service"};

/* NIDs of the user exports [cited: uOFW src/kd/display/exports.exp:15-26, src/kd/ctrl/exports.exp:12-32] */
static const HookDef defs[] = {
    {LIB_DISPLAY, 0x289D82FE, hook_setfb, (void **)&o_setfb},
    {LIB_DISPLAY, 0x984C27E7, hook_wvs, (void **)&o_wvs},
    {LIB_DISPLAY, 0x46F186C3, hook_wvscb, (void **)&o_wvscb},
    {LIB_DISPLAY, 0x36CDFADE, hook_wv, (void **)&o_wv},
    {LIB_DISPLAY, 0x8EB9EC49, hook_wvcb, (void **)&o_wvcb},
    {LIB_DISPLAY, 0x40F1469C, hook_wvm, (void **)&o_wvm},
    {LIB_DISPLAY, 0x77ED8B3A, hook_wvmcb, (void **)&o_wvmcb},
    {LIB_CTRL, 0x3A622550, hook_peek_pos, (void **)&o_peek_pos},
    {LIB_CTRL, 0xC152080A, hook_peek_neg, (void **)&o_peek_neg},
    {LIB_CTRL, 0x1F803938, hook_read_pos, (void **)&o_read_pos},
    {LIB_CTRL, 0x60B81F86, hook_read_neg, (void **)&o_read_neg},
    {LIB_CTRL, 0x5A36B1C2, hook_peek_pos2, (void **)&o_peek_pos2},
    {LIB_CTRL, 0x239A6BA7, hook_peek_neg2, (void **)&o_peek_neg2},
    {LIB_CTRL, 0x1098030B, hook_read_pos2, (void **)&o_read_pos2},
    {LIB_CTRL, 0x7C3675AB, hook_read_neg2, (void **)&o_read_neg2},
    {LIB_CTRL, 0xB1D0E5CD, hook_peek_latch, (void **)&o_peek_latch},
    {LIB_CTRL, 0x0B588501, hook_read_latch, (void **)&o_read_latch},
    {LIB_EXIT, 0x05572A5F, exit_game_hook, (void **)&o_exit},
    {LIB_EXIT, 0x2AC9954B, exit_game_status_hook, (void **)&o_exit_status},
};
#define NDEFS ((int)(sizeof(defs) / sizeof(defs[0])))

static int installed[3];

/* A kernel text address, not an error code that an unlinked SystemControl import returns (0x8002013A). */
static int kernel_text(uint32_t f) { return (f & 0xE0000000u) == 0x80000000u && (f & 0x1FFFFFFFu) >= 0x08000000u; }

static int patched[NDEFS];

static int install_cfw(void)
{
    int i, confirmed = 0, unknown = 0;
    for (i = 0; i < NDEFS; i++) {
        uint32_t f;
        int q;
        if (defs[i].lib == LIB_EXIT)
            continue; /* a CFW marks the exit in the reboot phase (module_reboot_phase) */
        f = sctrlHENFindFunction((char *)cfw_modules[defs[i].lib], (char *)lib_names[defs[i].lib], defs[i].nid);
        if (!kernel_text(f)) {
            rubi_log("hook %s 0x%08X: not found (0x%08x)", lib_names[defs[i].lib], (unsigned)defs[i].nid, (unsigned)f);
            continue;
        }
        *defs[i].orig = (void *)f; /* before the patch: a call may come at once */
        sctrlHENPatchSyscall((void *)f, defs[i].hook);
        patched[i] = 1;
        installed[defs[i].lib]++;
        /* the hook in the table now (a syscall number), or no entry: no user module imports the function, so no call
         * can come; an unlinked query (another CFW) tells nothing */
        q = sctrlKernelQuerySystemCall(defs[i].hook);
        if (q >= 0)
            confirmed++;
        else if ((uint32_t)q == E_NOT_LINKED)
            unknown++;
        else /* calls through it bypass the hook: no freeze there, buttons not hidden there (docs/display.md) */
            rubi_log("hook %s 0x%08X: no syscall entry (0x%08x)",
                     lib_names[defs[i].lib], (unsigned)defs[i].nid, (unsigned)q);
    }
    rubi_log("hooks: %d in the syscall table%s", confirmed, unknown ? " (the CFW cannot say for some)" : "");
    if (!confirmed && !unknown)
        return -1; /* the patch did nothing: the freeze could never happen */
    return installed[LIB_DISPLAY] > 0 && installed[LIB_CTRL] > 0 ? 0 : -1;
}

/* PPSSPP: the game module, the first user-mode module of the list (PPSSPP loads the game before the plugins). */
static SceModule *game_module(void)
{
    SceUID ids[32];
    int n = 0, i;
    if (sceKernelGetModuleIdList(ids, sizeof(ids), &n) < 0)
        return NULL;
    for (i = 0; i < n && i < 32; i++) {
        SceModule *m = sceKernelFindModuleByUID(ids[i]);
        if (m && !(m->attribute & 0x1000) && strcmp(m->modname, "rubi") != 0)
            return m;
    }
    return NULL;
}

typedef struct {
    const char *libname;
    uint8_t version[2];
    uint16_t attribute;
    uint8_t len; /* the entry's size in words */
    uint8_t vstubcount;
    uint16_t stubcount;
    uint32_t *nidtable;
    uint32_t *stubtable;
} StubEntry;

static uint32_t tramps[NDEFS][2] __attribute__((aligned(16)));

static uint32_t *stubs[NDEFS];

static int patch_stub(uint32_t *stub, int def)
{
    uint32_t h = (uint32_t)defs[def].hook;
    if (((uint32_t)stub & 0xF0000000u) != (h & 0xF0000000u))
        return -1; /* j cannot reach */
    tramps[def][0] = stub[0]; /* jr ra; syscall N: the original, called from here */
    tramps[def][1] = stub[1];
    stub[0] = 0x08000000u | ((h >> 2) & 0x03FFFFFFu); /* j hook */
    stub[1] = 0;                                       /* nop */
    sceKernelDcacheWritebackInvalidateRange(stub, 8);
    sceKernelIcacheInvalidateRange(stub, 8);
    sceKernelDcacheWritebackInvalidateRange(tramps[def], 8);
    sceKernelIcacheInvalidateRange(tramps[def], 8);
    *defs[def].orig = (void *)tramps[def];
    stubs[def] = stub;
    return 0;
}

static int install_ppsspp(void)
{
    SceModule *m = game_module();
    uint8_t *p, *end;
    if (!m) {
        rubi_log("hooks: no game module found");
        return -1;
    }
    p = (uint8_t *)m->stub_top;
    end = p + m->stub_size;
    rubi_log("hooks: game module %s, imports at 0x%08x (%u B)", m->modname, (unsigned)(uint32_t)p, (unsigned)m->stub_size);
    while (p + sizeof(StubEntry) <= end) {
        const StubEntry *e = (const StubEntry *)p;
        int k, d;
        if (e->len < 5)
            break;
        for (d = 0; d < NDEFS; d++) {
            if (!e->libname || strcmp(e->libname, lib_names[defs[d].lib]) != 0 || *defs[d].orig)
                continue;
            for (k = 0; k < e->stubcount; k++)
                if (e->nidtable[k] == defs[d].nid && patch_stub(e->stubtable + 2 * k, d) == 0)
                    installed[defs[d].lib]++;
        }
        p += e->len * 4u;
    }
    return installed[LIB_DISPLAY] > 0 && installed[LIB_CTRL] > 0 ? 0 : -1;
}

int rubi_hooks_install(void)
{
    int rc = g_rubi.ppsspp ? install_ppsspp() : install_cfw();
    g_rubi.use_intercept = !g_rubi.ppsspp;
    g_rubi.hooks_display = installed[LIB_DISPLAY];
    g_rubi.hooks_ctrl = installed[LIB_CTRL];
    rubi_log("hooks (%s): %d display, %d controller%s", g_rubi.ppsspp ? "PPSSPP import stubs" : "syscall table",
             installed[LIB_DISPLAY], installed[LIB_CTRL], installed[LIB_EXIT] ? ", the exit" : "");
    return rc;
}

/* module_stop (a CFW that unloads plugins; on a PSP a game's exit reboots instead): the game released, every syscall
 * entry and import stub given back, then a moment for a call still inside a hook to leave this module's code. */
void rubi_hooks_uninstall(void)
{
    int i;
    unsigned s = rubi_lock();
    rubi_fz_end(&g_rubi.fz, RUBI_END_CLOSE, rubi_now_us());
    rubi_pad_close(&g_rubi.pad, 0);
    if (g_rubi.intercept.applied)
        rubi_hooks_intercept_restore();
    rubi_unlock(s);
    if (g_rubi.evf_freeze >= 0)
        sceKernelSetEventFlag(g_rubi.evf_freeze, RUBI_EV_RELEASE);
    for (i = 0; i < NDEFS; i++) {
        if (patched[i])
            sctrlHENPatchSyscall(defs[i].hook, *defs[i].orig);
        if (stubs[i]) {
            stubs[i][0] = tramps[i][0];
            stubs[i][1] = tramps[i][1];
            sceKernelDcacheWritebackInvalidateRange(stubs[i], 8);
            sceKernelIcacheInvalidateRange(stubs[i], 8);
        }
        patched[i] = 0;
        stubs[i] = NULL;
    }
    sceKernelDelayThread(200000);
}
