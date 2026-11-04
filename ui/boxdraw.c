/* The box drawer (ui/boxdraw.h). */
#include "boxdraw.h"

#include <string.h>

/* The button bits it reads (nav.h's RUBI_BTN_*, pspctrl.h's PSP_CTRL_*). */
#define UP 0x0010u
#define RIGHT 0x0020u
#define DOWN 0x0040u
#define LEFT 0x0080u
#define HOLD_MAX_US 60000000u /* a minute of holding is the end of the curve */

void rubi_box_begin(RubiBoxDraw *b, int once, uint64_t now_us)
{
    memset(b, 0, sizeof(*b));
    b->once = once;
    b->x = RUBI_BOX_W / 2;
    b->y = RUBI_BOX_H / 2;
    b->last_us = now_us;
}

/* How far a held arrow has carried the cursor, in 1/1000 px, after it has been held ms (its press's pixel not
 * counted): nothing during the delay, then a speed rising from RUBI_BOX_START by RUBI_BOX_GAIN each second to
 * RUBI_BOX_TOP. In 1/1000 px and ms a speed of v px/s is v a ms, a gain of g px/s each second g/1000 a ms each ms:
 * distance = START * t + GAIN * t * t / 2000 while it rises. */
static uint32_t travel(uint32_t ms)
{
    const uint32_t rise_ms = (RUBI_BOX_TOP - RUBI_BOX_START) * 1000u / RUBI_BOX_GAIN; /* 962 */
    uint32_t t;
    if (ms <= RUBI_BOX_DELAY_MS)
        return 0;
    t = ms - RUBI_BOX_DELAY_MS;
    if (t <= rise_ms)
        return RUBI_BOX_START * t + RUBI_BOX_GAIN * t / 2000u * t; /* <= 14,430 + 185,000 */
    return RUBI_BOX_START * rise_ms + RUBI_BOX_GAIN * rise_ms / 2000u * rise_ms + RUBI_BOX_TOP * (t - rise_ms);
}

/* One axis's arrows for a frame (minus, plus: its two buttons): the whole pixels to move, signed. */
static int arrows(RubiBoxAxis *a, uint32_t held, uint32_t pressed, uint32_t minus, uint32_t plus, uint32_t dt_us)
{
    int dir = (held & (minus | plus)) == plus ? 1 : (held & (minus | plus)) == minus ? -1 : 0;
    uint32_t now, px;
    if (dir && (pressed & (dir > 0 ? plus : minus))) { /* a press: its pixel now, the hold's clock from zero */
        a->dir = (int8_t)dir;
        a->live = 1;
        a->held_us = 0;
        a->used = 0;
        return dir;
    }
    if (dir != a->dir) { /* let go, both held, or held from before the drawer: nothing until a press */
        a->dir = (int8_t)dir;
        a->live = 0;
        return 0;
    }
    if (!dir || !a->live)
        return 0;
    a->held_us = a->held_us + dt_us > HOLD_MAX_US ? HOLD_MAX_US : a->held_us + dt_us;
    now = travel(a->held_us / 1000u);
    px = (now - a->used) / 1000u;
    a->used += px * 1000u;
    return dir * (int)px;
}

/* The nub's speed on one axis in px/s for a push of v (0..255, 128 at rest) beyond the dead zone; 0 inside it. */
static uint32_t nub_speed(int v, int dead, int *sign)
{
    int off = v - 128, push = off < 0 ? -off : off, room = 127 - dead;
    uint32_t q;
    *sign = off < 0 ? -1 : 1;
    if (push <= dead)
        return 0;
    if (room < 1)
        room = 1;
    q = (uint32_t)(push - dead) * 1024u / (uint32_t)room; /* 0..1024 of a full push */
    if (q > 1024u)
        q = 1024u;
    if (q <= 512u)
        return RUBI_BOX_NUB_LOW + (RUBI_BOX_NUB_MID - RUBI_BOX_NUB_LOW) * q / 512u;
    return RUBI_BOX_NUB_MID + (RUBI_BOX_NUB_HIGH - RUBI_BOX_NUB_MID) * (q - 512u) / 512u;
}

/* One axis's nub movement for a frame: the whole pixels, signed. Speed in px/s times microseconds is 1/1,000,000 px:
 * at most 480 x 40,000, in 32 bits. */
static int nub(RubiBoxAxis *a, int v, int dead, uint32_t dt_us)
{
    int sign, px;
    uint32_t speed = nub_speed(v, dead, &sign);
    if (!speed || (a->nub_upx && (a->nub_upx < 0) != (sign < 0))) {
        a->nub_upx = 0; /* at rest, or turned round: no remainder carried */
        if (!speed)
            return 0;
    }
    a->nub_upx += sign * (int32_t)(speed * dt_us);
    px = (int)(a->nub_upx / 1000000);
    a->nub_upx -= (int32_t)px * 1000000;
    return px;
}

static int clamp(int v, int size)
{
    return v < 0 ? 0 : v > size - 1 ? size - 1 : v;
}

int rubi_box_rect(const RubiBoxDraw *b, RubiRect *r)
{
    int left = b->x < b->cx ? b->x : b->cx, right = b->x < b->cx ? b->cx : b->x;
    int top = b->y < b->cy ? b->y : b->cy, bottom = b->y < b->cy ? b->cy : b->y;
    if (!b->corner)
        return 0;
    r->x = left;
    r->y = top;
    r->w = right - left + 1;
    r->h = bottom - top + 1;
    return 1;
}

int rubi_box_refused(const RubiBoxDraw *b)
{
    RubiRect r;
    return b->refused_w && rubi_box_rect(b, &r) && r.w == b->refused_w && r.h == b->refused_h;
}

void rubi_box_cursor(const RubiBoxDraw *b, int *x, int *y)
{
    *x = b->x;
    *y = b->y;
}

int rubi_box_update(RubiBoxDraw *b, uint32_t held, uint32_t pressed, uint32_t enter, uint32_t cancel, uint8_t lx,
                    uint8_t ly, int dead_zone, uint64_t now_us, RubiRect *box)
{
    uint64_t gap = now_us > b->last_us ? now_us - b->last_us : 0;
    uint32_t dt = gap > RUBI_BOX_FRAME_MAX_US ? RUBI_BOX_FRAME_MAX_US : (uint32_t)gap;
    int dead = dead_zone < 0 ? 0 : dead_zone > 120 ? 120 : dead_zone;
    RubiRect r;
    b->last_us = now_us;
    /* the buttons first: they act on the box the user saw */
    if (pressed & cancel) {
        if (!b->corner)
            return RUBI_BOX_LEAVE;
        b->corner = 0;
        b->refused_w = b->refused_h = 0;
        return RUBI_BOX_BACK;
    }
    if (pressed & enter) {
        if (!b->corner) {
            b->corner = 1;
            b->cx = b->x;
            b->cy = b->y;
            return RUBI_BOX_CORNER;
        }
        rubi_box_rect(b, &r);
        if (r.w >= RUBI_BOX_MIN && r.h >= RUBI_BOX_MIN) {
            if (box)
                *box = r;
            return RUBI_BOX_DONE;
        }
        b->refused_w = r.w;
        b->refused_h = r.h;
        return RUBI_BOX_SMALL;
    }
    b->x = clamp(b->x + arrows(&b->axis[0], held, pressed, LEFT, RIGHT, dt) + nub(&b->axis[0], lx, dead, dt),
                 RUBI_BOX_W);
    b->y = clamp(b->y + arrows(&b->axis[1], held, pressed, UP, DOWN, dt) + nub(&b->axis[1], ly, dead, dt),
                 RUBI_BOX_H);
    return RUBI_BOX_NONE;
}
