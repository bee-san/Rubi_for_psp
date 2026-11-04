/* The overlay's input (ui/nav.h). */
#include "nav.h"

#include <string.h>

#include "utf.h" /* Rubi for Vita core/utf.h */

/* ---- the box drawer */
#define BOX_REPEAT_MS 300u      /* the d-pad's first repeat */
#define BOX_SLOW_MS 500u        /* then this long at BOX_SLOW px/s */
#define BOX_SLOW 30u
#define BOX_FAST 400u           /* then BOX_FAST px/s */
#define BOX_HOLD_MAX_US 60000000u
#define BOX_STICK_SLOW 15u      /* px/s at the dead zone's edge */
#define BOX_STICK_FAST 300u     /* at full push */
#define BOX_STICK_RAMP_US 600000u /* held this long, twice that */
#define BOX_MAX_STEP_US 50000u  /* a frame counts at most this: a stalled frame never jumps */

static int clamp_px(int v, int size)
{
    return v < 0 ? 0 : v >= size ? size - 1 : v;
}

static int32_t clamp_q8(int32_t v, int size)
{
    return v < 0 ? 0 : v > (size << 8) - 1 ? (size << 8) - 1 : v;
}

void rubi_box_begin(RubiBoxDraw *b, int once, uint64_t now_us)
{
    memset(b, 0, sizeof(*b));
    b->once = once;
    b->x = (RUBI_BOX_W / 2) << 8 | 128;
    b->y = (RUBI_BOX_H / 2) << 8 | 128;
    b->last_us = now_us;
}

/* The pixels a d-pad direction has moved after being held us: one at the press, then the two speeds. */
static uint32_t box_pad_px(uint32_t us)
{
    uint32_t ms = us / 1000u, n = 1;
    if (ms > BOX_REPEAT_MS) {
        uint32_t t = ms - BOX_REPEAT_MS;
        n += (t < BOX_SLOW_MS ? t : BOX_SLOW_MS) * BOX_SLOW / 1000u;
        if (t > BOX_SLOW_MS)
            n += (t - BOX_SLOW_MS) * BOX_FAST / 1000u;
    }
    return n;
}

/* One nub axis's move in 1/256 px for dt_us held: nothing within the dead zone, then a speed growing with the square
 * of the push beyond it, up to twice that once held BOX_STICK_RAMP_US. */
static int32_t box_nub(int v, int dead, uint32_t held_us, uint32_t dt_us)
{
    int d = v - 128, push = d < 0 ? -d : d, range = 127 - dead;
    uint32_t t, speed, boost;
    if (push <= dead)
        return 0;
    if (range < 1)
        range = 1;
    push -= dead;
    if (push > range)
        push = range;
    t = (uint32_t)push * 256u / (uint32_t)range;                                 /* 0..256 */
    speed = BOX_STICK_SLOW * 256u + (BOX_STICK_FAST - BOX_STICK_SLOW) * t * t / 256u; /* px/s, 1/256: <= 76,800 */
    boost = held_us >= BOX_STICK_RAMP_US ? 256u : held_us / (BOX_STICK_RAMP_US / 256u);
    speed += speed * (boost * t / 256u) / 256u;                                  /* <= 153,600 */
    /* in 16 us units (a frame counts at most 3,125 of them): speed * dt16 <= 480,000,000, in 32 bits with no 64-bit
     * division (a kernel module has no libgcc); 62,500 of them make a second */
    return (int32_t)(speed * (dt_us / 16u) / 62500u) * (d < 0 ? -1 : 1);
}

int rubi_box_update(RubiBoxDraw *b, uint32_t held, uint32_t pressed, uint32_t enter, uint32_t cancel, uint8_t lx,
                    uint8_t ly, int dead, uint64_t now_us, RubiRect *box)
{
    static const uint32_t dirs[4] = {RUBI_BTN_UP, RUBI_BTN_RIGHT, RUBI_BTN_DOWN, RUBI_BTN_LEFT};
    uint64_t step = now_us > b->last_us ? now_us - b->last_us : 0;
    uint32_t dt = step > BOX_MAX_STEP_US ? BOX_MAX_STEP_US : (uint32_t)step;
    int dx, dy;
    RubiRect r;
    b->last_us = now_us;
    dead = dead < 0 ? 0 : dead > 120 ? 120 : dead;
    for (int i = 0; i < 4; i++) {
        uint32_t bit = dirs[i], px;
        if (!(held & bit)) {
            b->pad_on &= ~bit;
            continue;
        }
        if (pressed & bit) {
            b->pad_on |= bit;
            b->pad_us[i] = 0;
            b->pad_steps[i] = 0;
        } else if (b->pad_on & bit) {
            if (b->pad_us[i] < BOX_HOLD_MAX_US)
                b->pad_us[i] += dt;
        } else {
            continue; /* held since before the drawer opened */
        }
        px = box_pad_px(b->pad_us[i]);
        if (px != b->pad_steps[i]) {
            int d = (int)(px - b->pad_steps[i]) * (i == 0 || i == 3 ? -1 : 1);
            b->pad_steps[i] = px;
            if (i & 1)
                b->x = clamp_px((b->x >> 8) + d, RUBI_BOX_W) << 8 | 128;
            else
                b->y = clamp_px((b->y >> 8) + d, RUBI_BOX_H) << 8 | 128;
        }
    }
    dx = (int)lx - 128;
    dy = (int)ly - 128;
    if ((dx < 0 ? -dx : dx) <= dead && (dy < 0 ? -dy : dy) <= dead) {
        b->stick_us = 0;
    } else {
        b->stick_us = b->stick_us + dt > BOX_STICK_RAMP_US ? BOX_STICK_RAMP_US : b->stick_us + dt;
        b->x = clamp_q8(b->x + box_nub(lx, dead, b->stick_us, dt), RUBI_BOX_W);
        b->y = clamp_q8(b->y + box_nub(ly, dead, b->stick_us, dt), RUBI_BOX_H);
    }
    if (pressed & cancel) {
        if (!b->anchored)
            return RUBI_BOX_LEAVE;
        b->anchored = 0;
        b->refused_w = b->refused_h = 0;
        return RUBI_BOX_BACK;
    }
    if (pressed & enter) {
        if (!b->anchored) {
            b->anchored = 1;
            b->ax = b->x >> 8;
            b->ay = b->y >> 8;
            return RUBI_BOX_CORNER;
        }
        rubi_box_rect(b, &r);
        if (r.w < RUBI_BOX_MIN || r.h < RUBI_BOX_MIN) {
            b->refused_w = r.w;
            b->refused_h = r.h;
            return RUBI_BOX_SMALL;
        }
        if (box)
            *box = r;
        return RUBI_BOX_DONE;
    }
    return RUBI_BOX_NONE;
}

void rubi_box_cursor(const RubiBoxDraw *b, int *x, int *y)
{
    *x = b->x >> 8;
    *y = b->y >> 8;
}

int rubi_box_rect(const RubiBoxDraw *b, RubiRect *r)
{
    int cx = b->x >> 8, cy = b->y >> 8;
    if (!b->anchored)
        return 0;
    r->x = cx < b->ax ? cx : b->ax;
    r->y = cy < b->ay ? cy : b->ay;
    r->w = (cx < b->ax ? b->ax - cx : cx - b->ax) + 1;
    r->h = (cy < b->ay ? b->ay - cy : cy - b->ay) + 1;
    return 1;
}

int rubi_box_refused(const RubiBoxDraw *b)
{
    RubiRect r;
    return rubi_box_rect(b, &r) && b->refused_w && r.w == b->refused_w && r.h == b->refused_h;
}

/* ---- the overlay's buttons and the cursor */
void rubi_nav_begin(RubiNav *n, const RubiNavConfig *cfg, uint32_t held, uint64_t now_us)
{
    memset(n, 0, sizeof(*n));
    n->cfg = *cfg;
    n->ignore = held;
    n->stick.rest_us = (cfg->stick_lookup_ms > 1000u ? 1000u : cfg->stick_lookup_ms) * 1000u;
    n->stick.last_us = (uint32_t)now_us;
    vjo_stick_cursor_latch(&n->stick); /* a nub pushed as the overlay opens moves nothing until let go */
}

void rubi_nav_text(RubiNav *n, const char *text, size_t len, size_t cursor, int in_history)
{
    n->rows.words.count = 0;
    n->rows.goal.at = 0;
    vjo_stick_cursor_new_text(&n->stick);
    n->in_history = in_history;
    n->arrow_repeat_us = 0;
    if (!text || !len)
        n->cursor = 0;
    else
        n->cursor = n->cfg.japanese_only ? vjo_utf8_japanese_cursor_step(text, len, cursor, 0)
                                         : vjo_utf8_cursor_step(text, len, cursor, 0);
}

/* A nub axis inside the dead zone reads as at rest. */
static uint8_t nub(uint8_t v, int dead)
{
    int d = (int)v - 128;
    return (d < 0 ? -d : d) <= dead ? 128 : v;
}

/* △ or □: a press armed, then a hold at RUBI_NAV_HOLD_US or a release before it. Returns 1 for the hold, 2 for the
 * release, 0 otherwise. */
static int hold_or_tap(uint32_t bit, uint32_t held, uint32_t pressed, uint32_t released, uint64_t now, uint64_t *down,
                       int *armed)
{
    if (pressed & bit) {
        *down = now;
        *armed = 1;
    }
    if (*armed && (held & bit) && now - *down >= RUBI_NAV_HOLD_US) {
        *armed = 0;
        return 1;
    }
    if (*armed && (released & bit)) {
        *armed = 0;
        return 2;
    }
    if (!(held & bit))
        *armed = 0;
    return 0;
}

void rubi_nav_frame(RubiNav *n, const RubiInput *in, const char *text, size_t len, const VjoTextRows *rows,
                    size_t matched_end, RubiNavResult *out)
{
    uint64_t now = in->now_us;
    uint32_t held, pressed, released, enter, cancel, trig, toggle;
    int close = 0, dead = n->cfg.dead_zone < 0 ? 0 : n->cfg.dead_zone > 120 ? 120 : n->cfg.dead_zone;
    memset(out, 0, sizeof(*out));
    n->ignore &= in->buttons; /* a button held at the open counts once let go */
    held = in->buttons & ~n->ignore;
    pressed = held & ~n->prev;
    released = n->prev & ~held;
    n->prev = held;
    enter = n->cfg.enter_circle ? RUBI_BTN_CIRCLE : RUBI_BTN_CROSS;
    cancel = n->cfg.enter_circle ? RUBI_BTN_CROSS : RUBI_BTN_CIRCLE;
    toggle = n->cfg.toggle & 0xFFFFu ? n->cfg.toggle & 0xFFFFu : RUBI_BTN_L | RUBI_BTN_R;

    /* the toggle: all its buttons pressed from released, the last within 300 ms of each other's press; from anywhere */
    for (int b = 0; b < 16; b++)
        if (pressed & toggle & (1u << b))
            n->pressed_us[b] = now;
    if ((pressed & toggle) && (held & toggle) == toggle) {
        close = 1;
        for (int b = 0; b < 16; b++)
            if (toggle & (1u << b) && now - n->pressed_us[b] > RUBI_NAV_CHORD_US)
                close = 0;
    }
    out->cursor = n->cursor;
    if (close) {
        n->boxing = 0;
        out->actions = RUBI_ACT_CLOSE;
        return;
    }

    if (n->boxing) {
        RubiBoxDraw before = n->box;
        RubiRect box;
        int ev;
        if (hold_or_tap(RUBI_BTN_SQUARE, held, pressed, released, now, &n->sq_us, &n->sq_armed) == 1) {
            n->boxing = 0;
            out->actions = RUBI_ACT_FULL_SCREEN | RUBI_ACT_BOX_CHANGED;
            return;
        }
        ev = rubi_box_update(&n->box, held, pressed, enter, cancel, nub(in->lx, dead), nub(in->ly, dead), dead, now,
                             &box);
        if (ev == RUBI_BOX_DONE) {
            n->boxing = 0;
            out->actions = (n->box.once ? RUBI_ACT_BOX_READ : RUBI_ACT_BOX_SAVE) | RUBI_ACT_BOX_CHANGED;
            out->box = box;
            return;
        }
        if (ev == RUBI_BOX_LEAVE) {
            n->boxing = 0;
            out->actions = RUBI_ACT_BOX_LEAVE | RUBI_ACT_BOX_CHANGED;
            return;
        }
        if (ev != RUBI_BOX_NONE || (before.x >> 8) != (n->box.x >> 8) || (before.y >> 8) != (n->box.y >> 8))
            out->actions = RUBI_ACT_BOX_CHANGED;
        return;
    }

    switch (hold_or_tap(RUBI_BTN_TRIANGLE, held, pressed, released, now, &n->tri_us, &n->tri_armed)) {
    case 1: out->actions |= RUBI_ACT_WHOLE_SCREEN; break;
    case 2: out->actions |= RUBI_ACT_SOURCE; break;
    default: break;
    }
    switch (hold_or_tap(RUBI_BTN_SQUARE, held, pressed, released, now, &n->sq_us, &n->sq_armed)) {
    case 1: out->actions |= RUBI_ACT_FULL_SCREEN; break;
    case 2:
        out->actions |= RUBI_ACT_REGION;
        rubi_box_begin(&n->box, 0, now);
        n->boxing = 1;
        break;
    default: break;
    }
    if ((pressed & enter) && n->cfg.mining)
        out->actions |= RUBI_ACT_CARD;
    if ((pressed & cancel) && !n->boxing) {
        out->actions |= RUBI_ACT_BOX_ONCE;
        rubi_box_begin(&n->box, 1, now);
        n->boxing = 1;
    }
    if (n->boxing) { /* the drawer took the frame */
        n->arrow_repeat_us = 0;
        vjo_stick_cursor_latch(&n->stick);
        return;
    }

    /* L or R alone: the definition a line up or down, repeating while held */
    trig = held & (RUBI_BTN_L | RUBI_BTN_R);
    if (trig == RUBI_BTN_L || trig == RUBI_BTN_R) {
        int dir = trig == RUBI_BTN_L ? -1 : 1;
        if (pressed & trig) {
            out->scroll = dir;
            n->scroll_repeat_us = now + RUBI_NAV_REPEAT_FIRST_US;
        } else if (n->scroll_repeat_us && now >= n->scroll_repeat_us) {
            out->scroll = dir;
            n->scroll_repeat_us = now + RUBI_NAV_REPEAT_LR_US;
        }
        if (out->scroll)
            out->actions |= RUBI_ACT_SCROLL;
    } else {
        n->scroll_repeat_us = 0;
    }

    /* the cursor: Rubi's overlay frame (shell/overlay.cpp input_overlay and frame_body) */
    if (text && len && n->cursor < len) {
        uint32_t arrows = held & RUBI_BTN_ARROWS, step = pressed;
        int repeated = 0, direction, vertical, stick;
        if (!arrows || (arrows & (arrows - 1)))
            n->arrow_repeat_us = 0; /* none, or two at once: no repeat */
        else if (pressed & arrows)
            n->arrow_repeat_us = now + RUBI_NAV_REPEAT_FIRST_US;
        else if (n->arrow_repeat_us && now >= n->arrow_repeat_us) {
            step |= arrows;
            repeated = 1;
            n->arrow_repeat_us = now + (arrows & (RUBI_BTN_LEFT | RUBI_BTN_RIGHT) ? RUBI_NAV_REPEAT_LR_US
                                                                                  : RUBI_NAV_REPEAT_UD_US);
        }
        direction = step & RUBI_BTN_LEFT ? -1 : step & RUBI_BTN_RIGHT ? 1 : 0;
        vertical = step & RUBI_BTN_UP ? -1 : step & RUBI_BTN_DOWN ? 1 : 0;
        stick = vjo_stick_cursor_step(vjo_stick_cursor(&n->stick, nub(in->lx, dead), nub(in->ly, dead), now),
                                      &direction, &vertical);
        if (!n->cfg.highlight_word)
            n->rows.words.count = 0;
        if (direction || vertical) {
            size_t to = n->cursor;
            int rc = vjo_text_row_key(&n->rows, text, len, rows, n->cursor, n->cfg.highlight_word ? matched_end : 0,
                                      direction, vertical, n->cfg.japanese_only, stick != 0, &to);
            /* a held arrow stops at the text's ends: only a fresh press goes round a one-row text's */
            if (repeated && !stick && direction && (direction > 0 ? to < n->cursor : to > n->cursor))
                to = n->cursor;
            /* Up with no row above, Down with none below an earlier line: the line before or after (the d-pad's) */
            if (rc == VJO_ROW_STAY && !direction && !stick && (vertical < 0 || n->in_history))
                out->actions |= vertical < 0 ? RUBI_ACT_EARLIER : RUBI_ACT_LATER;
            if (stick)
                vjo_stick_cursor_moved(&n->stick, to != n->cursor, now);
            if (to != n->cursor) {
                n->cursor = to;
                out->actions |= RUBI_ACT_MOVED;
                if (!stick) { /* the d-pad looks up at once, and drops a word the nub left due */
                    n->stick.due = 0;
                    out->actions |= RUBI_ACT_LOOKUP;
                }
            }
        }
        if (vjo_stick_cursor_lookup(&n->stick, now))
            out->actions |= RUBI_ACT_LOOKUP;
    } else {
        vjo_stick_cursor_latch(&n->stick);
        n->arrow_repeat_us = 0;
    }
    out->cursor = n->cursor;
}
