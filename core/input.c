#include "../include/rubi_input.h"

#define GAME RUBI_PAD_GAME_BUTTONS
#define EXIT_EXTRA (RUBI_BTN_START | RUBI_BTN_SELECT) /* ARK-4's exit chords: L + R + START/SELECT + DOWN [cited:
                                                       * ARK-4 core/systemctrl/src/exitgame.c:31-32] */

static void clear_bytes(void *p, unsigned n)
{
    unsigned char *b = p;
    while (n--)
        *b++ = 0;
}

/* A fresh chord window: no press held back, no replay, and a chord still held does not fire again. */
static void reset_window(RubiPad *p, uint32_t game)
{
    int k;
    clear_bytes(p->hold, sizeof(p->hold));
    for (k = 0; k < TRIG_COUNT; k++) {
        p->edge[k].prev_pressed = p->cfg.mask[k] && (game & p->cfg.mask[k]) == p->cfg.mask[k];
        p->edge[k].superset_seen = 0;
    }
    p->first_seen = 0;
}

void rubi_pad_init(RubiPad *p, uint32_t toggle, int single)
{
    clear_bytes(p, sizeof(*p));
    p->mask = toggle & GAME;
    p->cfg.mask[TRIG_TOGGLE] = p->mask;
    p->cfg.single[TRIG_TOGGLE] = single;
    p->cfg.mask[TRIG_SUBTITLE] = 0; /* no subtitle strip on the PSP: Rubi's select+r would delay every SELECT tap */
    p->cfg.delay_us = RUBI_PAD_CHORD_US;
    p->enabled = 1;
    p->mode = RUBI_PAD_IDLE;
}

void rubi_pad_enable(RubiPad *p, int on)
{
    p->enabled = on;
    if (!on && p->mode == RUBI_PAD_IDLE)
        reset_window(p, 0);
}

static void track_gap(RubiPad *p, uint32_t game, int64_t now)
{
    if (!(game & p->mask))
        p->first_seen = 0;
    else if (!p->first_seen) {
        p->first_seen = 1;
        p->first_us = (uint32_t)now;
    }
}

uint32_t rubi_pad_sample(RubiPad *p, uint32_t raw, int64_t now, int *ev)
{
    uint32_t game = raw & GAME, rest = raw & ~GAME, out;
    *ev = RUBI_PAD_EV_NONE;
    switch (p->mode) {
    case RUBI_PAD_IDLE:
        if (!p->enabled)
            return raw;
        track_gap(p, game, now);
        out = trig_filter(&p->cfg, p->hold, game, now);
        /* the chord, unless START or SELECT is held besides the trigger's own buttons (ARK-4's exit chords); trig_edge
         * still sees the press, so a chord completed under START does not fire when START is let go */
        if (trig_edge(&p->edge[TRIG_TOGGLE], p->mask, 0, game) && !(game & EXIT_EXTRA & ~p->mask)) {
            p->mode = RUBI_PAD_PENDING;
            p->chord_us = (uint32_t)now;
            *ev = RUBI_PAD_EV_CHORD;
            return rest; /* every game button hidden from this sample on */
        }
        return out | rest;
    case RUBI_PAD_PENDING:
        if ((game & RUBI_BTN_L) && (game & RUBI_BTN_R) && (game & EXIT_EXTRA)) {
            p->mode = RUBI_PAD_PASS; /* the game's next read shows ARK-4 its chord */
            *ev = RUBI_PAD_EV_EXIT_CHORD;
            return raw;
        }
        return rest;
    case RUBI_PAD_MASKED:
        return rest;
    case RUBI_PAD_DRAIN:
        if (game)
            return rest;
        reset_window(p, 0);
        p->mode = RUBI_PAD_IDLE;
        *ev = RUBI_PAD_EV_DRAINED;
        return raw;
    case RUBI_PAD_PASS:
    default:
        if (!(game & (RUBI_BTN_L | RUBI_BTN_R | p->mask))) {
            reset_window(p, game);
            p->mode = RUBI_PAD_IDLE;
        }
        return raw;
    }
}

int rubi_pad_needs_raw(const RubiPad *p) { return p->mode != RUBI_PAD_IDLE; }

int rubi_pad_hiding(const RubiPad *p)
{
    return p->mode == RUBI_PAD_PENDING || p->mode == RUBI_PAD_MASKED || p->mode == RUBI_PAD_DRAIN;
}

void rubi_pad_latch(RubiPad *p, const RubiLatch *in, uint32_t cur, RubiLatch *out)
{
    uint32_t now_synth = 0, synth;
    const TrigHold *h = &p->hold[TRIG_TOGGLE];
    cur &= GAME;
    if (rubi_pad_hiding(p))
        now_synth = GAME;
    else if (p->mode == RUBI_PAD_IDLE && p->enabled && (h->start_us || h->replay || p->cfg.single[TRIG_TOGGLE]))
        now_synth = p->mask; /* the chord's buttons are held back or replayed */
    synth = now_synth | p->latch_synth;
    out->make = (in->make & ~synth) | (cur & ~p->latch_seen & synth);
    out->brk = (in->brk & ~synth) | (p->latch_seen & ~cur & synth);
    out->press = (in->press & ~synth) | (cur & synth);
    out->release = (in->release & ~synth) | (~cur & synth);
    p->latch_seen = cur;
    p->latch_synth = now_synth;
}

void rubi_pad_masked(RubiPad *p)
{
    if (p->mode == RUBI_PAD_PENDING)
        p->mode = RUBI_PAD_MASKED;
}

void rubi_pad_close(RubiPad *p, int drain)
{
    if (p->mode == RUBI_PAD_PASS || p->mode == RUBI_PAD_IDLE)
        return; /* the exit chord already let everything through, or nothing was hidden */
    p->mode = drain ? RUBI_PAD_DRAIN : RUBI_PAD_PASS;
}

int32_t rubi_pad_chord_gap(const RubiPad *p)
{
    return p->chord_us && p->first_us ? (int32_t)(p->chord_us - p->first_us) : -1;
}

void rubi_intercept_apply(RubiIntercept *s, const RubiInterceptOps *o)
{
    int b;
    if (s->applied || !o)
        return;
    for (b = 0; b < 16; b++)
        s->mode[b] = (uint8_t)o->get(o->ctx, 1u << b);
    o->set(o->ctx, GAME, RUBI_MASK_IGNORE);
    s->applied = 1;
}

void rubi_intercept_restore(RubiIntercept *s, const RubiInterceptOps *o)
{
    int b;
    if (!s->applied || !o)
        return;
    for (b = 0; b < 16; b++)
        o->set(o->ctx, 1u << b, s->mode[b]); /* each bit to its own previous mode */
    s->applied = 0;
}
