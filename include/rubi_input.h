/* The game's buttons: Rubi's chord window while the overlay is closed, every button hidden while an open is pending,
 * open, and after it until every button is released, and the latch the game reads (design §7, ADR-0008). Platform-
 * neutral and host-tested. The controller hooks call it on the game's threads, inside the platform's critical section,
 * with each sample the original call returned; RubiMain and RubiUi move it between modes. Rubi for Vita's
 * kernel/triggers.c, compiled from the submodule unchanged, decides the chord window: a lone part of the chord is hidden
 * for up to 300 ms, a tap released inside the window is replayed, and the chord fires in any order. */
#ifndef RUBI_INPUT_H
#define RUBI_INPUT_H
#include <stdint.h>
#include "triggers.h"

#define RUBI_PAD_GAME_BUTTONS 0xFFFFu /* the bits a game sees; above them are status and kernel-only bits [cited: uOFW
                                       * include/ctrl.h:814-823] */
#define RUBI_PAD_CHORD_US 300000      /* Rubi's COMBO_DELAY_US [cited: Rubi kernel/input.c:239] */

/* PSP_CTRL_* (pspctrl.h), restated so the core needs no SDK header */
#define RUBI_BTN_SELECT 0x000001u
#define RUBI_BTN_START 0x000008u
#define RUBI_BTN_UP 0x000010u
#define RUBI_BTN_RIGHT 0x000020u
#define RUBI_BTN_DOWN 0x000040u
#define RUBI_BTN_LEFT 0x000080u
#define RUBI_BTN_L 0x000100u
#define RUBI_BTN_R 0x000200u
#define RUBI_BTN_TRIANGLE 0x001000u
#define RUBI_BTN_CIRCLE 0x002000u
#define RUBI_BTN_CROSS 0x004000u
#define RUBI_BTN_SQUARE 0x008000u
#define RUBI_BTN_HOME 0x010000u
#define RUBI_BTN_HOLD 0x020000u
#define RUBI_BTN_NOTE 0x800000u

enum {
    RUBI_PAD_IDLE = 0, /* the chord window (or straight through when the overlay is off for the session) */
    RUBI_PAD_PENDING,  /* the chord fired, the open is under way: every game button hidden by the hooks */
    RUBI_PAD_MASKED,   /* the game is frozen under the overlay: hidden (and, on a CFW, by the driver's intercept) */
    RUBI_PAD_DRAIN,    /* the open ended: hidden until every game button is released */
    RUBI_PAD_PASS,     /* ARK-4's exit chord cancelled a pending open: everything passes until L and R are released */
};

/* What a sample tells the platform (rubi_pad_sample's *ev). */
enum {
    RUBI_PAD_EV_NONE = 0,
    RUBI_PAD_EV_CHORD,      /* the hotkey: RubiMain starts an open */
    RUBI_PAD_EV_EXIT_CHORD, /* L, R and START or SELECT held while pending: cancel the open, show ARK-4 the chord */
    RUBI_PAD_EV_DRAINED,    /* every button released after an open: restore the driver's intercept modes */
};

typedef struct {
    uint32_t make, brk, press, release; /* SceCtrlLatch's fields, in order */
} RubiLatch;

typedef struct {
    TrigConfig cfg;
    TrigHold hold[TRIG_COUNT];
    TrigEdge edge[TRIG_COUNT];
    int enabled;         /* 0: the overlay cannot open this session; no chord window, every button straight through */
    int mode;            /* RUBI_PAD_* */
    uint32_t mask;       /* the toggle's buttons (L | R by default) */
    uint32_t latch_seen; /* the game's buttons as of its last latch read */
    uint32_t latch_synth;/* the bits whose latch was made up at the last read (made up once more, from latch_seen) */
    uint32_t first_us, chord_us; /* the chord's first press and its completion, for the log's L-to-R gap */
    int first_seen;
} RubiPad;

/* toggle: the toggle_button's buttons (RUBI_BTN_L | RUBI_BTN_R); single: a single-button trigger (select, start),
 * which Rubi always hides from the game. */
void rubi_pad_init(RubiPad *p, uint32_t toggle, int single);
void rubi_pad_enable(RubiPad *p, int on);
/* One sample of the game's pad, positive logic, any bits: the buttons the game gets (bits above 0xFFFF untouched). */
uint32_t rubi_pad_sample(RubiPad *p, uint32_t raw, int64_t now_us, int *ev);
/* The platform must sample the raw pad (the kernel buffer) for this call: the user data hides what the mode needs. */
int rubi_pad_needs_raw(const RubiPad *p);
/* The game's buttons are hidden now (the hooks also centre the nub then). */
int rubi_pad_hiding(const RubiPad *p);
/* A latch read: in is what the driver gave for the interval, cur the game's buttons now (rubi_pad_sample of a fresh raw
 * sample). Bits the pad changes (hidden, held back or replayed) get a latch made from the game's view, as the
 * difference from the previous read; the others pass unchanged. */
void rubi_pad_latch(RubiPad *p, const RubiLatch *in, uint32_t cur, RubiLatch *out);
/* The game is frozen: PENDING -> MASKED. */
void rubi_pad_masked(RubiPad *p);
/* The open ended: drain (hidden until every game button is released) or, for the exit chord, through at once. */
void rubi_pad_close(RubiPad *p, int drain);
/* The chord's L-to-R gap in microseconds (the first press to the completion), -1 if unknown. */
int32_t rubi_pad_chord_gap(const RubiPad *p);

/* The driver's intercept (design §7): every game button IGNOREd from the freeze until the drain, each bit's previous
 * mode saved with sceCtrlGetButtonIntercept and given back, never a blanket NO_MASK (it would undo another module's
 * intercept and start reporting bits above 0xFFFF [cited: uOFW ctrl.c:1153-1157]). */
#define RUBI_MASK_NO_MASK 0u /* SCE_CTRL_MASK_NO_MASK */
#define RUBI_MASK_IGNORE 1u  /* SCE_CTRL_MASK_IGNORE_BUTTONS */
#define RUBI_MASK_APPLY 2u   /* SCE_CTRL_MASK_APPLY_BUTTONS */
typedef struct {
    uint32_t (*get)(void *ctx, uint32_t buttons);              /* sceCtrlGetButtonIntercept */
    uint32_t (*set)(void *ctx, uint32_t buttons, uint32_t mode); /* sceCtrlSetButtonIntercept */
    void *ctx;
} RubiInterceptOps;
typedef struct {
    uint8_t mode[16];
    int applied;
} RubiIntercept;
void rubi_intercept_apply(RubiIntercept *s, const RubiInterceptOps *o);
void rubi_intercept_restore(RubiIntercept *s, const RubiInterceptOps *o);
#endif
