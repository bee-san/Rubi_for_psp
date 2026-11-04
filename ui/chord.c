#include "chord.h"

void rubi_close_init(RubiCloseRule *c, uint32_t mask, uint32_t held_now)
{
    int b;
    c->mask = mask & 0xFFFFu;
    c->down = held_now & c->mask;
    for (b = 0; b < 16; b++)
        c->pressed_at[b] = 0; /* nothing fresh: a button held at the open must be released first */
}

int rubi_close_step(RubiCloseRule *c, uint32_t buttons, uint32_t now_us)
{
    uint32_t now_down = buttons & c->mask, first = 0, last = 0;
    int b, all_fresh = 1, any = 0;
    if (!c->mask)
        return 0;
    for (b = 0; b < 16; b++) {
        uint32_t bit = 1u << b;
        if (!(c->mask & bit))
            continue;
        if ((now_down & bit) && !(c->down & bit))
            c->pressed_at[b] = now_us | 1u; /* never 0: 0 means "not fresh" */
        else if (!(now_down & bit))
            c->pressed_at[b] = 0;
        if (!c->pressed_at[b]) {
            all_fresh = 0;
            continue;
        }
        if (!any || (int32_t)(c->pressed_at[b] - first) < 0)
            first = c->pressed_at[b];
        if (!any || (int32_t)(c->pressed_at[b] - last) > 0)
            last = c->pressed_at[b];
        any = 1;
    }
    c->down = now_down;
    if (now_down != c->mask || !all_fresh || last - first > RUBI_CLOSE_WINDOW_US)
        return 0;
    for (b = 0; b < 16; b++)
        c->pressed_at[b] = 0; /* fires once: the buttons must be released and pressed again */
    return 1;
}
