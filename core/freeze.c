#include "../include/rubi_freeze.h"

/* a - b as a signed interval: the 32-bit clock wraps */
static int32_t since(uint32_t now, uint32_t then) { return (int32_t)(now - then); }

void rubi_fz_init(RubiFreeze *f)
{
    f->state = RUBI_FZ_IDLE;
    f->abort = f->reason = f->disabled = f->opened = 0;
    f->want_us = f->armed_us = f->frozen_us = f->ended_us = f->heartbeat_us = f->busy_until_us = 0;
    f->busy = 0;
    f->frozen_thread = -1;
    f->intr_skips = f->refused_waits = f->held_calls = f->freezes = 0;
}

int rubi_fz_want(RubiFreeze *f, uint32_t now)
{
    if (f->disabled || f->state != RUBI_FZ_IDLE)
        return 0;
    f->state = RUBI_FZ_LOADING;
    f->abort = f->opened = f->busy = 0;
    f->reason = RUBI_END_NONE;
    f->want_us = now;
    return 1;
}

uint32_t rubi_fz_settle_left(const RubiFreeze *f, uint32_t now)
{
    int32_t gone = since(now, f->want_us);
    return gone >= (int32_t)RUBI_FZ_SETTLE_US ? 0u : RUBI_FZ_SETTLE_US - (uint32_t)(gone < 0 ? 0 : gone);
}

int rubi_fz_arm(RubiFreeze *f, uint32_t now)
{
    if (f->state != RUBI_FZ_LOADING || rubi_fz_settle_left(f, now))
        return 0;
    f->state = RUBI_FZ_ARMED;
    f->armed_us = now;
    return 1;
}

int rubi_fz_display(RubiFreeze *f, int in_intr, int thread, uint32_t now)
{
    switch (f->state) {
    case RUBI_FZ_ARMED:
        if (in_intr)
            return RUBI_FZ_PASS; /* an interrupt handler cannot wait: the freeze waits for a thread's call */
        f->state = RUBI_FZ_FROZEN;
        f->frozen_us = now;
        f->heartbeat_us = now; /* a UI that never starts is released 2 s after the freeze */
        f->frozen_thread = thread;
        f->freezes++;
        return RUBI_FZ_FREEZE;
    case RUBI_FZ_FROZEN:
        if (in_intr) {
            f->intr_skips++;
            return RUBI_FZ_SKIP; /* nothing may flip the display under the overlay */
        }
        f->held_calls++;
        return RUBI_FZ_HOLD;
    default:
        return RUBI_FZ_PASS;
    }
}

int rubi_fz_waited(RubiFreeze *f, int how, int claimed, int thread)
{
    if (how == RUBI_WAIT_RELEASED)
        return RUBI_FZ_WAIT_DONE;
    if (how == RUBI_WAIT_TIMEOUT)
        return f->state == RUBI_FZ_FROZEN ? RUBI_FZ_WAIT_AGAIN : RUBI_FZ_WAIT_DONE;
    /* refused (SCE_KERNEL_ERROR_CAN_NOT_WAIT, _ILLEGAL_CONTEXT, any other error): the call passes through */
    f->refused_waits++;
    if (claimed && f->state == RUBI_FZ_FROZEN && f->frozen_thread == thread && !f->opened) {
        f->state = RUBI_FZ_ARMED; /* the freeze did not happen; RubiUi checks again at its next vblank */
        f->frozen_thread = -1;
    }
    return RUBI_FZ_WAIT_DONE;
}

void rubi_fz_heartbeat(RubiFreeze *f, uint32_t now) { f->heartbeat_us = now; }

void rubi_fz_busy(RubiFreeze *f, uint32_t now, uint32_t us)
{
    f->heartbeat_us = now;
    f->busy = us != 0;
    f->busy_until_us = now + us;
}

int rubi_fz_may_draw(const RubiFreeze *f) { return f->state == RUBI_FZ_FROZEN && !f->abort; }

int rubi_fz_end(RubiFreeze *f, int reason, uint32_t now)
{
    int from = f->state;
    if (from != RUBI_FZ_LOADING && from != RUBI_FZ_ARMED && from != RUBI_FZ_FROZEN)
        return -1;
    f->state = RUBI_FZ_RELEASED;
    f->reason = reason;
    f->ended_us = now;
    f->busy = 0;
    if (reason != RUBI_END_CLOSE)
        f->abort = 1;
    if (reason == RUBI_END_WATCHDOG || reason == RUBI_END_UI_GONE)
        f->disabled = 1; /* the overlay is off for the session, and L and R pass straight through */
    return from;
}

void rubi_fz_done(RubiFreeze *f)
{
    if (f->state == RUBI_FZ_RELEASED)
        f->state = RUBI_FZ_IDLE;
    f->frozen_thread = -1;
}

int rubi_fz_verdict(const RubiFreeze *f, uint32_t now, int ui_alive)
{
    if (f->state == RUBI_FZ_ARMED) {
        if (!ui_alive)
            return RUBI_WD_CANCEL_GONE;
        if (since(now, f->armed_us) >= (int32_t)RUBI_FZ_BUSY_US)
            return RUBI_WD_CANCEL_BUSY;
        return RUBI_WD_OK;
    }
    if (f->state != RUBI_FZ_FROZEN)
        return RUBI_WD_OK;
    if (!ui_alive)
        return RUBI_WD_RELEASE_GONE;
    if (since(now, f->heartbeat_us) >= (int32_t)RUBI_FZ_HEARTBEAT_US && (!f->busy || since(now, f->busy_until_us) >= 0))
        return RUBI_WD_RELEASE_HANG;
    return RUBI_WD_OK;
}

static unsigned fz_lock(const RubiFreezeOps *o) { return o && o->lock ? o->lock(o->ctx) : 0; }
static void fz_unlock(const RubiFreezeOps *o, unsigned st)
{
    if (o && o->unlock)
        o->unlock(o->ctx, st);
}

int rubi_fz_watchdog(RubiFreeze *f, uint32_t now, const RubiFreezeOps *o)
{
    int alive = o && o->ui_alive ? o->ui_alive(o->ctx) : 1, v, from;
    unsigned st = fz_lock(o);
    v = rubi_fz_verdict(f, now, alive);
    fz_unlock(o, st);
    switch (v) {
    case RUBI_WD_CANCEL_BUSY:
    case RUBI_WD_CANCEL_GONE:
        rubi_fz_close(f, v == RUBI_WD_CANCEL_BUSY ? RUBI_END_BUSY : RUBI_END_UI_GONE, now, o);
        break;
    case RUBI_WD_RELEASE_HANG:
    case RUBI_WD_RELEASE_GONE:
        /* design §6.1: the UI first loses the CPU to every game thread, then the abort and the release */
        if (o && o->ui_priority && v == RUBI_WD_RELEASE_HANG)
            o->ui_priority(o->ctx, RUBI_PRIO_UI_DROPPED);
        st = fz_lock(o);
        from = rubi_fz_end(f, v == RUBI_WD_RELEASE_HANG ? RUBI_END_WATCHDOG : RUBI_END_UI_GONE, now);
        fz_unlock(o, st);
        if (from < 0)
            break; /* the UI ended the open meanwhile */
        if (from == RUBI_FZ_FROZEN && o && o->release_event)
            o->release_event(o->ctx);
        if (o && o->input_release)
            o->input_release(o->ctx, 1);
        if (o && o->main_priority)
            o->main_priority(o->ctx, RUBI_PRIO_MAIN_AFTER_WD);
        break;
    default:
        break;
    }
    return v;
}

int rubi_fz_close(RubiFreeze *f, int reason, uint32_t now, const RubiFreezeOps *o)
{
    unsigned st = fz_lock(o);
    int from = rubi_fz_end(f, reason, now);
    fz_unlock(o, st);
    if (from < 0)
        return from;
    if (from == RUBI_FZ_FROZEN && o && o->release_event)
        o->release_event(o->ctx);
    if (o && o->input_release)
        o->input_release(o->ctx, reason != RUBI_END_EXIT_CHORD);
    if (o && o->main_priority && from != RUBI_FZ_LOADING)
        o->main_priority(o->ctx, f->disabled ? RUBI_PRIO_MAIN_AFTER_WD : RUBI_PRIO_MAIN);
    return from;
}

void rubi_fz_gap(RubiFreeze *f, uint32_t gap_us)
{
    f->want_us += gap_us;
    f->armed_us += gap_us;
    f->frozen_us += gap_us;
    f->heartbeat_us += gap_us;
    if (f->busy)
        f->busy_until_us += gap_us;
}

const char *rubi_fz_reason_name(int reason)
{
    static const char *const names[RUBI_END_REASONS] = {
        "none", "close", "busy game", "GE busy", "framebuffer", "memory", "UI module", "exit chord", "watchdog",
        "UI ended",
    };
    return reason >= 0 && reason < RUBI_END_REASONS ? names[reason] : "?";
}
