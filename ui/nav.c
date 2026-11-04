/* The overlay's input (ui/nav.h). */
#include "nav.h"

#include <string.h>

#include "utf.h" /* Rubi for Vita core/utf.h */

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
        if (ev != RUBI_BOX_NONE || before.x != n->box.x || before.y != n->box.y)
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
