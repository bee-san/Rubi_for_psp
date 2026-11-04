/* The freeze state machine (core/freeze.c, design §6.1): the display hooks' decisions, refused waits, interrupt context,
 * the busy game, the GE, slow, dead and looping UIs, a release followed by a late finish from the UI, a suspend gap,
 * and the order of the watchdog's steps. Threads are simulated by calling the core in the order a PSP would. */
#include <string.h>
#include "check.h"
#include "rubi_freeze.h"

#define MS 1000u
#define GAME_THREAD 0x100
#define OTHER_THREAD 0x200

/* A fake platform that records what the core asks for, in order. */
typedef struct {
    int alive, locked, called_locked;
    char log[512];
    int ui_prio, main_prio, releases, drains, passes;
} Fake;

static void note(Fake *f, const char *s)
{
    if (f->locked)
        f->called_locked++; /* a kernel call inside the critical section */
    size_t n = strlen(f->log);
    if (n + strlen(s) + 2 < sizeof(f->log)) {
        strcat(f->log, s);
        strcat(f->log, " ");
    }
}
static unsigned lock(void *c)
{
    ((Fake *)c)->locked++;
    return 7;
}
static void unlock(void *c, unsigned st)
{
    ((Fake *)c)->locked -= st == 7;
}
static int alive(void *c) { return ((Fake *)c)->alive; }
static void ui_prio(void *c, int p) { ((Fake *)c)->ui_prio = p; note(c, "ui_prio"); }
static void main_prio(void *c, int p) { ((Fake *)c)->main_prio = p; note(c, "main_prio"); }
static void release(void *c) { ((Fake *)c)->releases++; note(c, "release"); }
static void input(void *c, int drain)
{
    if (drain)
        ((Fake *)c)->drains++;
    else
        ((Fake *)c)->passes++;
    note(c, drain ? "drain" : "pass");
}

static RubiFreezeOps ops(Fake *f)
{
    RubiFreezeOps o = {lock, unlock, alive, ui_prio, main_prio, release, input, f};
    memset(f, 0, sizeof(*f));
    f->alive = 1;
    return o;
}

/* the chord 300 ms before t, the load, the arm at t, and a game thread's display call at t + 16 ms freezes the game */
static void to_armed(RubiFreeze *f, uint32_t t)
{
    rubi_fz_init(f);
    CHECK(rubi_fz_want(f, t - RUBI_FZ_SETTLE_US) == 1 && f->state == RUBI_FZ_LOADING);
    CHECK(rubi_fz_arm(f, t) == 1 && f->state == RUBI_FZ_ARMED);
}

static void to_frozen(RubiFreeze *f, uint32_t t)
{
    to_armed(f, t);
    CHECK(rubi_fz_display(f, 0, GAME_THREAD, t + 16 * MS) == RUBI_FZ_FREEZE && f->state == RUBI_FZ_FROZEN);
}

int main(void)
{
    RubiFreeze f;
    Fake fk;
    RubiFreezeOps o = ops(&fk);
    uint32_t t = 1000000u;

    /* a normal open: the freezing call waits in 100 ms slices; another thread's call waits before its original; the
     * UI's close releases both; then the unload */
    to_frozen(&f, t);
    CHECK(rubi_fz_waited(&f, RUBI_WAIT_TIMEOUT, 1, GAME_THREAD) == RUBI_FZ_WAIT_AGAIN);
    CHECK(rubi_fz_display(&f, 0, OTHER_THREAD, t + 50 * MS) == RUBI_FZ_HOLD && f.held_calls == 1);
    CHECK(rubi_fz_may_draw(&f));
    rubi_fz_heartbeat(&f, t + 1500 * MS);
    CHECK(rubi_fz_watchdog(&f, t + 3000 * MS, &o) == RUBI_WD_OK); /* 1.5 s since the heartbeat */
    CHECK(rubi_fz_close(&f, RUBI_END_CLOSE, t + 3100 * MS, &o) == RUBI_FZ_FROZEN);
    CHECK(f.state == RUBI_FZ_RELEASED && !f.abort && !f.disabled && fk.releases == 1 && fk.drains == 1);
    CHECK(fk.main_prio == RUBI_PRIO_MAIN && fk.ui_prio == 0);
    CHECK(rubi_fz_waited(&f, RUBI_WAIT_RELEASED, 1, GAME_THREAD) == RUBI_FZ_WAIT_DONE);
    CHECK(rubi_fz_waited(&f, RUBI_WAIT_TIMEOUT, 0, OTHER_THREAD) == RUBI_FZ_WAIT_DONE); /* not frozen any more */
    CHECK(rubi_fz_display(&f, 0, GAME_THREAD, t + 3200 * MS) == RUBI_FZ_PASS);         /* the game runs */
    rubi_fz_done(&f);
    CHECK(f.state == RUBI_FZ_IDLE && rubi_fz_want(&f, t) == 1);

    /* the arm waits for the chord window (ARK-4's exit chords may still come: L + R first, then START + DOWN) */
    rubi_fz_init(&f);
    CHECK(rubi_fz_want(&f, t) == 1 && rubi_fz_settle_left(&f, t + 100 * MS) == 200 * MS);
    CHECK(rubi_fz_arm(&f, t + 299 * MS) == 0 && f.state == RUBI_FZ_LOADING);
    CHECK(rubi_fz_display(&f, 0, GAME_THREAD, t + 299 * MS) == RUBI_FZ_PASS); /* not armed: the game runs */
    CHECK(rubi_fz_settle_left(&f, t + 300 * MS) == 0 && rubi_fz_arm(&f, t + 300 * MS) == 1);
    rubi_fz_init(&f);
    CHECK(rubi_fz_want(&f, 0xFFFFFFFFu - 100 * MS) == 1 && rubi_fz_arm(&f, 200 * MS) == 1); /* across the wrap */

    /* interrupt context: armed, an interrupt handler's call passes and does not freeze; frozen, it returns 0 at once */
    to_armed(&f, t);
    CHECK(rubi_fz_display(&f, 1, 0, t + MS) == RUBI_FZ_PASS && f.state == RUBI_FZ_ARMED);
    CHECK(rubi_fz_display(&f, 0, GAME_THREAD, t + 2 * MS) == RUBI_FZ_FREEZE);
    CHECK(rubi_fz_display(&f, 1, 0, t + 3 * MS) == RUBI_FZ_SKIP && rubi_fz_display(&f, 1, 0, t + 4 * MS) == RUBI_FZ_SKIP);
    CHECK(f.intr_skips == 2 && f.state == RUBI_FZ_FROZEN);

    /* refused waits: the freezing call's wait is refused (CAN_NOT_WAIT): it passes through, the freeze is undone, and
     * the next thread's call freezes; a holding call's refused wait passes through and leaves the freeze */
    to_armed(&f, t);
    CHECK(rubi_fz_display(&f, 0, GAME_THREAD, t + MS) == RUBI_FZ_FREEZE);
    CHECK(rubi_fz_waited(&f, RUBI_WAIT_REFUSED, 1, GAME_THREAD) == RUBI_FZ_WAIT_DONE);
    CHECK(f.state == RUBI_FZ_ARMED && f.refused_waits == 1 && !rubi_fz_may_draw(&f));
    CHECK(rubi_fz_display(&f, 0, OTHER_THREAD, t + 2 * MS) == RUBI_FZ_FREEZE && f.frozen_thread == OTHER_THREAD);
    CHECK(rubi_fz_display(&f, 0, GAME_THREAD, t + 3 * MS) == RUBI_FZ_HOLD);
    CHECK(rubi_fz_waited(&f, RUBI_WAIT_REFUSED, 0, GAME_THREAD) == RUBI_FZ_WAIT_DONE && f.state == RUBI_FZ_FROZEN);
    CHECK(rubi_fz_waited(&f, RUBI_WAIT_REFUSED, 1, GAME_THREAD) == RUBI_FZ_WAIT_DONE && f.state == RUBI_FZ_FROZEN);

    /* the busy game: armed, no display call within 500 ms: cancelled, the buttons drain, nothing to release */
    o = ops(&fk);
    to_armed(&f, t);
    CHECK(rubi_fz_watchdog(&f, t + 400 * MS, &o) == RUBI_WD_OK && f.state == RUBI_FZ_ARMED);
    CHECK(rubi_fz_watchdog(&f, t + 500 * MS, &o) == RUBI_WD_CANCEL_BUSY);
    CHECK(f.state == RUBI_FZ_RELEASED && f.reason == RUBI_END_BUSY && f.abort && !f.disabled);
    CHECK(fk.releases == 0 && fk.drains == 1 && fk.main_prio == RUBI_PRIO_MAIN);
    CHECK(rubi_fz_display(&f, 0, GAME_THREAD, t + 600 * MS) == RUBI_FZ_PASS); /* a late call does not freeze */
    CHECK(rubi_fz_want(&f, t) == 0); /* not before the unload */
    rubi_fz_done(&f);
    CHECK(rubi_fz_want(&f, t) == 1); /* the next L + R tries again */

    /* the UI ends before the freeze (it exited while armed): cancelled, off for the session */
    o = ops(&fk);
    to_armed(&f, t);
    fk.alive = 0;
    CHECK(rubi_fz_watchdog(&f, t + 100 * MS, &o) == RUBI_WD_CANCEL_GONE && f.disabled && fk.releases == 0);

    /* the GE still busy after 100 ms: the UI ends the open; the game is released and the frame left alone */
    o = ops(&fk);
    to_frozen(&f, t);
    CHECK(rubi_fz_close(&f, RUBI_END_GE, t + 120 * MS, &o) == RUBI_FZ_FROZEN);
    CHECK(f.abort && !rubi_fz_may_draw(&f) && fk.releases == 1 && f.reason == RUBI_END_GE && !f.disabled);

    /* a slow UI: heartbeats under 2 s apart, then a long step it announced (an OCR line: 10 s), are never released */
    o = ops(&fk);
    to_frozen(&f, t);
    rubi_fz_heartbeat(&f, t + 1900 * MS);
    CHECK(rubi_fz_watchdog(&f, t + 3800 * MS, &o) == RUBI_WD_OK);
    rubi_fz_busy(&f, t + 3800 * MS, 10000 * MS);
    CHECK(rubi_fz_watchdog(&f, t + 13700 * MS, &o) == RUBI_WD_OK); /* 9.9 s into the 10 s step */
    CHECK(rubi_fz_watchdog(&f, t + 13800 * MS, &o) == RUBI_WD_RELEASE_HANG); /* past both */
    CHECK(f.reason == RUBI_END_WATCHDOG && f.disabled && f.abort);

    /* a looping UI (no heartbeat since the freeze): released 2 s after the freeze, in the design's order: the UI loses
     * the CPU first (0x77), then the event flag, then the buttons drain, then RubiMain stays at 0x76 */
    o = ops(&fk);
    to_frozen(&f, t);
    CHECK(rubi_fz_watchdog(&f, t + 16 * MS + 1999 * MS, &o) == RUBI_WD_OK);
    CHECK(rubi_fz_watchdog(&f, t + 16 * MS + 2000 * MS, &o) == RUBI_WD_RELEASE_HANG);
    CHECK(!strcmp(fk.log, "ui_prio release drain main_prio "));
    CHECK(fk.called_locked == 0 && fk.locked == 0); /* the platform's calls run outside the critical section */
    CHECK(fk.ui_prio == RUBI_PRIO_UI_DROPPED && fk.main_prio == RUBI_PRIO_MAIN_AFTER_WD);
    CHECK(fk.main_prio < fk.ui_prio && fk.main_prio > 0x75); /* one above the dropped UI, below every game thread */
    /* ... and it keeps looping after the release: nothing more happens, the overlay stays off for the session */
    CHECK(rubi_fz_watchdog(&f, t + 10000 * MS, &o) == RUBI_WD_OK && fk.releases == 1);
    CHECK(rubi_fz_want(&f, t) == 0);
    rubi_fz_done(&f);
    CHECK(rubi_fz_want(&f, t) == 0 && f.state == RUBI_FZ_IDLE);

    /* release, then a late finish: the UI's later draws are refused, its close changes nothing and releases nothing */
    o = ops(&fk);
    to_frozen(&f, t);
    rubi_fz_watchdog(&f, t + 2100 * MS, &o);
    CHECK(!rubi_fz_may_draw(&f) && f.abort);
    CHECK(rubi_fz_close(&f, RUBI_END_CLOSE, t + 5000 * MS, &o) == -1);
    CHECK(fk.releases == 1 && f.reason == RUBI_END_WATCHDOG && f.state == RUBI_FZ_RELEASED);
    rubi_fz_heartbeat(&f, t + 5000 * MS); /* a heartbeat after the release revives nothing */
    CHECK(rubi_fz_watchdog(&f, t + 9000 * MS, &o) == RUBI_WD_OK && !rubi_fz_may_draw(&f));

    /* a dead UI (its thread ended while the game is frozen): released at once, without the priority drop */
    o = ops(&fk);
    to_frozen(&f, t);
    fk.alive = 0;
    CHECK(rubi_fz_watchdog(&f, t + 100 * MS, &o) == RUBI_WD_RELEASE_GONE);
    CHECK(f.reason == RUBI_END_UI_GONE && fk.releases == 1 && fk.ui_prio == 0 && f.disabled);

    /* a suspend while frozen: its gap is not counted */
    o = ops(&fk);
    to_frozen(&f, t);
    rubi_fz_heartbeat(&f, t + 1000 * MS);
    rubi_fz_gap(&f, 30000 * MS);
    CHECK(rubi_fz_watchdog(&f, t + 32500 * MS, &o) == RUBI_WD_OK);
    CHECK(rubi_fz_watchdog(&f, t + 33000 * MS, &o) == RUBI_WD_RELEASE_HANG);

    /* the clock wraps (32-bit microseconds) */
    o = ops(&fk);
    to_frozen(&f, 0xFFFFFFFFu - 500 * MS);
    CHECK(rubi_fz_watchdog(&f, 0xFFFFFFFFu - 500 * MS + 1900 * MS, &o) == RUBI_WD_OK);
    CHECK(rubi_fz_watchdog(&f, 0xFFFFFFFFu - 500 * MS + 2100 * MS, &o) == RUBI_WD_RELEASE_HANG);

    /* a cancel while loading (the exit chord, a failed load): nothing to release, nothing to raise or lower */
    o = ops(&fk);
    rubi_fz_init(&f);
    rubi_fz_want(&f, t);
    CHECK(rubi_fz_close(&f, RUBI_END_EXIT_CHORD, t, &o) == RUBI_FZ_LOADING);
    CHECK(fk.passes == 1 && fk.drains == 0 && fk.releases == 0 && fk.main_prio == 0 && f.abort);
    CHECK(rubi_fz_arm(&f, t) == 0 && rubi_fz_display(&f, 0, GAME_THREAD, t) == RUBI_FZ_PASS);
    CHECK(rubi_fz_close(&f, RUBI_END_CLOSE, t, &o) == -1); /* nothing open */
    CHECK(!strcmp(rubi_fz_reason_name(RUBI_END_WATCHDOG), "watchdog") && !strcmp(rubi_fz_reason_name(99), "?"));
    DONE();
}
