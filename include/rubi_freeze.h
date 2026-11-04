/* The freeze (design §6.1, ADR-0002): stop the game at a frame boundary while the overlay is open, and give it back.
 * One RubiFreeze lives in the resident module. The display hooks (on the game's threads) decide with it what to do
 * with each display call; RubiMain arms it after the UI module is loaded and runs the watchdog from the arm to the
 * release; RubiUi (through RubiHost) reads it, ticks its heartbeat and ends the open. Platform-neutral and host-tested:
 * every call is made inside the platform's critical section (interrupts suspended on a PSP), so the changes are atomic
 * with respect to each other; the hooks' waits and the event flag are the platform's.
 *
 * Times are microseconds of the system clock as 32-bit values, compared through signed differences: they wrap after
 * 71 minutes, and every interval here is seconds. */
#ifndef RUBI_FREEZE_H
#define RUBI_FREEZE_H
#include <stdint.h>

enum {
    RUBI_FZ_IDLE = 0, /* nothing pending */
    RUBI_FZ_LOADING,  /* the chord fired: RubiMain runs the preflight and loads the UI module while the game runs */
    RUBI_FZ_ARMED,    /* the next display call from a game thread in thread context freezes the game */
    RUBI_FZ_FROZEN,   /* a game thread waits inside its display call; RubiUi works */
    RUBI_FZ_RELEASED, /* the game runs again; RubiMain waits for RubiUi to exit, then unloads the UI module */
};

/* What a display hook does with its call (rubi_fz_display). */
enum {
    RUBI_FZ_PASS = 0, /* call the original and return */
    RUBI_FZ_FREEZE,   /* this call freezes the game: call the original, then wait for the release */
    RUBI_FZ_HOLD,     /* the game is frozen by another call: wait for the release, then call the original */
    RUBI_FZ_SKIP,     /* frozen, and this call comes from an interrupt handler, which cannot wait: return 0 */
};

/* How one wait slice of a display hook ended, and what the hook does next (rubi_fz_waited). */
enum { RUBI_WAIT_RELEASED = 0, RUBI_WAIT_TIMEOUT, RUBI_WAIT_REFUSED };
enum { RUBI_FZ_WAIT_AGAIN = 0, RUBI_FZ_WAIT_DONE };

/* Why an open ended (RubiFreeze.reason). */
enum {
    RUBI_END_NONE = 0,
    RUBI_END_CLOSE,      /* the overlay closed: L + R, HOME, a suspend, the game's exit */
    RUBI_END_BUSY,       /* no display call within 500 ms of the arm (design §6.1 step 5) */
    RUBI_END_GE,         /* the GE was still drawing after 100 ms */
    RUBI_END_FRAME,      /* the shown framebuffer failed its checks */
    RUBI_END_MEMORY,     /* the UI module could not take its buffers */
    RUBI_END_LOAD,       /* the UI module did not load, start or get ready */
    RUBI_END_EXIT_CHORD, /* ARK-4's exit chord cancelled a pending open */
    RUBI_END_WATCHDOG,   /* RubiUi missed its heartbeat and every step it announced */
    RUBI_END_UI_GONE,    /* RubiUi's thread ended without ending the open */
    RUBI_END_REASONS
};

/* The watchdog's verdict (rubi_fz_watchdog). */
enum { RUBI_WD_OK = 0, RUBI_WD_CANCEL_BUSY, RUBI_WD_CANCEL_GONE, RUBI_WD_RELEASE_HANG, RUBI_WD_RELEASE_GONE };

#define RUBI_FZ_SETTLE_US 300000u     /* the arm waits for the chord window to pass after the chord, so ARK-4's exit
                                       * chords (L + R first, then START or SELECT + DOWN) still cancel the open
                                       * (review round 4, ux 35); Rubi's COMBO_DELAY_US */
#define RUBI_FZ_BUSY_US 500000u       /* armed without a display call: the open is cancelled [design §6.1] */
#define RUBI_FZ_HEARTBEAT_US 2000000u /* frozen, no heartbeat and past busy_until: the game is released [design §6.1] */
#define RUBI_FZ_SLICE_US 100000u      /* a display hook's wait slice and the watchdog's period [design §6.1] */

/* Thread priorities around a release (design §4, §6.1; lower runs first). */
#define RUBI_PRIO_MAIN 0x77          /* RubiMain while nothing is open: the lowest user priority */
#define RUBI_PRIO_WATCHDOG 0x2F      /* RubiMain from the arm to the release: above RubiUi */
#define RUBI_PRIO_UI 0x30            /* RubiUi */
#define RUBI_PRIO_UI_DROPPED 0x77    /* RubiUi after a watchdog release: idle time only */
#define RUBI_PRIO_MAIN_AFTER_WD 0x76 /* RubiMain after a watchdog release, for the session: one above the dropped UI */

typedef struct {
    volatile int state;    /* RUBI_FZ_* */
    volatile int abort;    /* RubiUi must stop: no framebuffer write and no restore (every end but CLOSE sets it) */
    volatile int reason;   /* RUBI_END_* of the last end */
    volatile int disabled; /* the overlay is off for the session (a watchdog release; the platform may set it too) */
    volatile int opened;   /* RubiUi drew over the frozen frame (open=1 was written) */
    uint32_t want_us, armed_us, frozen_us, ended_us;
    uint32_t heartbeat_us;  /* RubiUi's last heartbeat (the freeze counts as one) */
    uint32_t busy_until_us; /* the end of the step RubiUi announced, valid while busy is set */
    int busy;
    int frozen_thread;      /* the game thread whose display call froze the game */
    uint32_t intr_skips;    /* display calls from interrupt handlers that returned 0 while frozen */
    uint32_t refused_waits; /* waits the firmware refused (those calls passed through) */
    uint32_t held_calls;    /* display calls that waited before calling the original */
    uint32_t freezes;       /* freezes so far in the session */
} RubiFreeze;

/* The platform's side of a release, called by the core in the order the design gives (rubi_fz_watchdog, rubi_fz_close).
 * The core changes its state between lock and unlock (the platform's critical section) and makes every other call
 * outside it: they are kernel calls that may wait or reschedule. Any pointer may be NULL. */
typedef struct {
    unsigned (*lock)(void *ctx);               /* sceKernelCpuSuspendIntr */
    void (*unlock)(void *ctx, unsigned state); /* sceKernelCpuResumeIntr */
    int (*ui_alive)(void *ctx);                /* RubiUi's thread exists and has not ended */
    void (*ui_priority)(void *ctx, int prio);  /* sceKernelChangeThreadPriority(RubiUi, prio) */
    void (*main_priority)(void *ctx, int prio); /* sceKernelChangeThreadPriority(RubiMain, prio) */
    void (*release_event)(void *ctx);          /* set the event flag the display hooks wait on */
    void (*input_release)(void *ctx, int drain); /* the pad: hidden until every button is released (drain), or at once */
    void *ctx;
} RubiFreezeOps;

void rubi_fz_init(RubiFreeze *f);
/* The chord fired: IDLE -> LOADING. Returns 0 when an open is under way or the overlay is off for the session. */
int rubi_fz_want(RubiFreeze *f, uint32_t now);
/* Microseconds until the arm is allowed (RUBI_FZ_SETTLE_US after the chord), 0 once it is. */
uint32_t rubi_fz_settle_left(const RubiFreeze *f, uint32_t now);
/* RubiMain: the UI module is loaded and RubiUi is ready: LOADING -> ARMED. Returns 0 from any other state, and while
 * the chord window has not passed (rubi_fz_settle_left). */
int rubi_fz_arm(RubiFreeze *f, uint32_t now);
/* A display hook on entry. in_intr: the call comes from an interrupt handler; thread: the caller's thread UID. */
int rubi_fz_display(RubiFreeze *f, int in_intr, int thread, uint32_t now);
/* A display hook after one wait slice (how: RUBI_WAIT_*). claimed: this call froze the game (RUBI_FZ_FREEZE). A refused
 * wait of the freezing call undoes the freeze (ARMED again: another call may freeze) and passes the call through. */
int rubi_fz_waited(RubiFreeze *f, int how, int claimed, int thread);
/* RubiUi: alive now; and the step it starts may take us microseconds (0 ends the announcement). */
void rubi_fz_heartbeat(RubiFreeze *f, uint32_t now);
void rubi_fz_busy(RubiFreeze *f, uint32_t now, uint32_t us);
/* RubiUi before each framebuffer write: 1 while the game is held and the open was not aborted. */
int rubi_fz_may_draw(const RubiFreeze *f);
/* The open ends with reason: LOADING, ARMED or FROZEN -> RELEASED (abort set unless reason is CLOSE; a watchdog or a
 * vanished UI also turns the overlay off for the session). Returns the state it ended from, or -1 when nothing was
 * open (a late end after a release changes nothing). */
int rubi_fz_end(RubiFreeze *f, int reason, uint32_t now);
/* RubiMain once RubiUi has exited and the UI module is unloaded (or never loaded): RELEASED -> IDLE. */
void rubi_fz_done(RubiFreeze *f);
/* RubiMain every slice from the arm to the release: the verdict, without acting on it. */
int rubi_fz_verdict(const RubiFreeze *f, uint32_t now, int ui_alive);
/* RubiMain every slice: the verdict, and the release in the design's order: RubiUi dropped to 0x77 first, then the
 * abort and the event flag, then the pad drains, then RubiMain to 0x76 for the session. A cancel before the freeze
 * needs no priority change. Returns the verdict. */
int rubi_fz_watchdog(RubiFreeze *f, uint32_t now, const RubiFreezeOps *ops);
/* A normal end from RubiUi (reason CLOSE, GE, FRAME, MEMORY) or the platform (BUSY, LOAD, EXIT_CHORD): end, set the
 * event flag if the game was held, give the buttons back (drain unless the exit chord passes through), RubiMain back
 * to 0x77. Returns what rubi_fz_end returned. */
int rubi_fz_close(RubiFreeze *f, int reason, uint32_t now, const RubiFreezeOps *ops);
/* A suspend took gap_us: shift the clocks so that it does not count (design §6.1). */
void rubi_fz_gap(RubiFreeze *f, uint32_t gap_us);
const char *rubi_fz_reason_name(int reason);
#endif
