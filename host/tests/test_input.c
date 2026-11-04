/* The game's buttons (core/input.c, design §7): Rubi's chord window with its timing, the mask from the chord to the
 * drain, ARK-4's exit chords with L + R pressed first, the latch the game reads, and the driver's intercept saved and
 * given back bit by bit. */
#include <string.h>
#include "check.h"
#include "rubi_input.h"

#define MS 1000
#define L RUBI_BTN_L
#define R RUBI_BTN_R
#define LR (RUBI_BTN_L | RUBI_BTN_R)

static RubiPad pad;
static int64_t now;
static int ev;

static uint32_t step(uint32_t raw, int ms)
{
    now += (int64_t)ms * MS;
    return rubi_pad_sample(&pad, raw, now, &ev);
}

/* A fake sceCtrl intercept with the driver's own semantics [cited: uOFW src/kd/ctrl/ctrl.c:1115-1160]. */
static uint32_t support = 0xFFFFFFFFu, apply_bits;
static uint32_t fake_get(void *c, uint32_t b)
{
    (void)c;
    if (!(support & b))
        return RUBI_MASK_IGNORE;
    return (apply_bits & b) ? RUBI_MASK_APPLY : RUBI_MASK_NO_MASK;
}
static uint32_t fake_set(void *c, uint32_t b, uint32_t mode)
{
    uint32_t prev = fake_get(c, b);
    if (mode == RUBI_MASK_IGNORE) {
        support &= ~b;
        apply_bits &= ~b;
    } else if (mode == RUBI_MASK_APPLY) {
        support |= b;
        apply_bits |= b;
    } else {
        support |= b;
        apply_bits &= ~b;
    }
    return prev;
}

int main(void)
{
    uint32_t out;
    int i, presses;
    RubiLatch in, lat;

    /* a lone tap of L: hidden while it is held, then replayed after its release (late, once) */
    rubi_pad_init(&pad, LR, 0);
    now = 1000000;
    CHECK(step(0, 16) == 0);
    CHECK(step(L, 16) == 0 && ev == RUBI_PAD_EV_NONE); /* held back: R may follow */
    CHECK(step(L, 16) == 0);
    out = step(0, 16); /* released 32 ms after the press: replayed */
    CHECK(out == L);
    for (i = 0, presses = 0; i < 30; i++)
        if (step(0, 16) & L)
            presses++;
    CHECK(presses >= 1 && presses <= 19); /* replayed for at least 34 ms, at most the 300 ms window */
    CHECK(!(step(0, 16) & L));

    /* L held past 300 ms reaches the game (a held R skips), late */
    rubi_pad_init(&pad, LR, 0);
    now = 1000000;
    CHECK(step(R, 16) == 0);
    CHECK(step(R, 200) == 0);
    CHECK(step(R, 100) == R); /* 316 ms after the press */

    /* the chord in either order and with a gap inside the window: fires once, and every game button is hidden */
    rubi_pad_init(&pad, LR, 0);
    now = 1000000;
    CHECK(step(R, 16) == 0 && ev == RUBI_PAD_EV_NONE);
    out = step(LR, 120);
    CHECK(ev == RUBI_PAD_EV_CHORD && out == 0 && pad.mode == RUBI_PAD_PENDING);
    CHECK(rubi_pad_chord_gap(&pad) == 120 * MS);
    CHECK(step(LR | RUBI_BTN_CROSS, 16) == 0 && ev == RUBI_PAD_EV_NONE);           /* buttons during the load */
    CHECK(step(RUBI_BTN_CROSS | RUBI_BTN_HOME, 16) == RUBI_BTN_HOME);               /* bits above 0xFFFF untouched */
    CHECK(rubi_pad_hiding(&pad) && rubi_pad_needs_raw(&pad));
    rubi_pad_masked(&pad);
    CHECK(pad.mode == RUBI_PAD_MASKED && step(RUBI_BTN_UP, 16) == 0);
    /* the close: hidden until every button is released, then given back (the platform restores the intercept) */
    rubi_pad_close(&pad, 1);
    CHECK(step(LR, 16) == 0 && ev == RUBI_PAD_EV_NONE);
    CHECK(step(L, 16) == 0);
    out = step(0, 16);
    CHECK(out == 0 && ev == RUBI_PAD_EV_DRAINED && pad.mode == RUBI_PAD_IDLE);
    CHECK(step(RUBI_BTN_CROSS, 16) == RUBI_BTN_CROSS); /* the game has its buttons back */
    CHECK(step(0, 16) == 0);
    CHECK(step(L, 16) == 0 && step(LR, 16) == 0 && ev == RUBI_PAD_EV_CHORD); /* and the chord works again */

    /* not while START or SELECT is held besides L + R; and a chord completed under START does not fire when START is
     * let go */
    rubi_pad_init(&pad, LR, 0);
    now = 1000000;
    step(RUBI_BTN_START, 16);
    step(RUBI_BTN_START | L, 16);
    step(RUBI_BTN_START | LR, 16);
    CHECK(ev == RUBI_PAD_EV_NONE && pad.mode == RUBI_PAD_IDLE);
    step(LR, 16);
    CHECK(ev == RUBI_PAD_EV_NONE && pad.mode == RUBI_PAD_IDLE);

    /* ARK-4's exit chord with L + R pressed first (review round 4, ux 35): L, R, START, DOWN. The chord fires, the open
     * is pending; START arriving cancels it and lets everything through at once, so the game (and ARK-4's hooks) see
     * L + R + START + DOWN */
    rubi_pad_init(&pad, LR, 0);
    now = 1000000;
    step(L, 16);
    CHECK(step(LR, 30) == 0 && ev == RUBI_PAD_EV_CHORD);
    CHECK(step(LR, 16) == 0);
    out = step(LR | RUBI_BTN_START, 40);
    CHECK(ev == RUBI_PAD_EV_EXIT_CHORD && pad.mode == RUBI_PAD_PASS && out == (LR | RUBI_BTN_START));
    CHECK(step(LR | RUBI_BTN_START | RUBI_BTN_DOWN, 20) == (LR | RUBI_BTN_START | RUBI_BTN_DOWN));
    CHECK(step(R, 16) == R && pad.mode == RUBI_PAD_PASS); /* still through while a trigger is held */
    CHECK(step(0, 16) == 0 && pad.mode == RUBI_PAD_IDLE);
    /* SELECT too (L + R + SELECT + DOWN: to the XMB); and once the game is frozen the exit chord is an overlay's input */
    rubi_pad_init(&pad, LR, 0);
    now = 1000000;
    step(LR, 16);
    CHECK(ev == RUBI_PAD_EV_CHORD);
    step(LR | RUBI_BTN_SELECT, 16);
    CHECK(ev == RUBI_PAD_EV_EXIT_CHORD);
    rubi_pad_init(&pad, LR, 0);
    step(LR, 16);
    rubi_pad_masked(&pad);
    CHECK(step(LR | RUBI_BTN_START | RUBI_BTN_DOWN, 16) == 0 && ev == RUBI_PAD_EV_NONE);

    /* off for the session (watchdog, open=1 found): no window, L and R straight through, no chord */
    rubi_pad_init(&pad, LR, 0);
    rubi_pad_enable(&pad, 0);
    CHECK(step(L, 16) == L && step(LR, 16) == LR && ev == RUBI_PAD_EV_NONE);

    /* a single-button toggle (select) is always hidden, as Rubi hides it */
    rubi_pad_init(&pad, RUBI_BTN_SELECT, 1);
    CHECK(step(RUBI_BTN_SELECT, 16) == 0 && ev == RUBI_PAD_EV_CHORD);

    /* latches: outside the window they pass unchanged */
    rubi_pad_init(&pad, LR, 0);
    now = 1000000;
    memset(&in, 0, sizeof(in));
    in.make = in.press = RUBI_BTN_CROSS;
    in.release = 0xFFFF & ~RUBI_BTN_CROSS;
    out = step(RUBI_BTN_CROSS, 16);
    rubi_pad_latch(&pad, &in, out, &lat);
    CHECK(lat.make == RUBI_BTN_CROSS && lat.brk == 0 && lat.press == RUBI_BTN_CROSS && lat.release == in.release);
    /* a lone L tap: no make while it is held back, one make at the replay, one break after it */
    memset(&in, 0, sizeof(in));
    in.make = in.press = L | RUBI_BTN_CROSS;
    out = step(L | RUBI_BTN_CROSS, 16);
    rubi_pad_latch(&pad, &in, out, &lat);
    CHECK(!(lat.make & L) && !(lat.press & L) && (lat.release & L) && (lat.press & RUBI_BTN_CROSS));
    memset(&in, 0, sizeof(in));
    in.brk = in.release = L;
    out = step(0, 16);
    rubi_pad_latch(&pad, &in, out, &lat);
    CHECK((lat.make & L) && (lat.press & L) && !(lat.brk & L));
    for (i = 0, presses = 0; i < 30; i++) {
        memset(&in, 0, sizeof(in));
        in.release = 0xFFFF;
        out = step(0, 16);
        rubi_pad_latch(&pad, &in, out, &lat);
        presses += (lat.brk & L) != 0;
        CHECK(!(lat.make & L));
    }
    CHECK(presses == 1);
    /* while hidden, a press makes nothing; after the drain the game's view starts from released */
    rubi_pad_init(&pad, LR, 0);
    now = 1000000;
    step(LR, 16);
    memset(&in, 0, sizeof(in));
    in.make = in.press = LR | RUBI_BTN_CIRCLE;
    out = step(LR | RUBI_BTN_CIRCLE, 16);
    rubi_pad_latch(&pad, &in, out, &lat);
    CHECK(lat.make == 0 && lat.press == 0 && lat.release == 0xFFFF);
    rubi_pad_close(&pad, 1);
    memset(&in, 0, sizeof(in));
    out = step(0, 16);
    rubi_pad_latch(&pad, &in, out, &lat);
    CHECK(lat.make == 0 && lat.brk == 0 && ev == RUBI_PAD_EV_DRAINED);

    /* the intercept: each bit's own mode is saved and given back, never a blanket NO_MASK. Another module had
     * IGNOREd SQUARE and APPLYed NOTE-like bit 11 */
    {
        RubiInterceptOps io = {fake_get, fake_set, NULL};
        RubiIntercept s;
        uint32_t support0, apply0;
        memset(&s, 0, sizeof(s));
        fake_set(NULL, RUBI_BTN_SQUARE, RUBI_MASK_IGNORE);
        fake_set(NULL, 0x0800, RUBI_MASK_APPLY);
        support0 = support;
        apply0 = apply_bits;
        rubi_intercept_apply(&s, &io);
        CHECK((support & 0xFFFF) == 0 && s.applied);
        CHECK(s.mode[15] == RUBI_MASK_IGNORE && s.mode[11] == RUBI_MASK_APPLY && s.mode[8] == RUBI_MASK_NO_MASK);
        rubi_intercept_apply(&s, &io); /* twice: the saved modes are not overwritten with IGNORE */
        CHECK(s.mode[8] == RUBI_MASK_NO_MASK);
        rubi_intercept_restore(&s, &io);
        CHECK(support == support0 && apply_bits == apply0 && !s.applied);
        CHECK((support & RUBI_BTN_SQUARE) == 0); /* the other module's IGNORE survives */
        rubi_intercept_restore(&s, &io);       /* a second restore is a no-op */
        CHECK(support == support0 && apply_bits == apply0);
    }
    DONE();
}
