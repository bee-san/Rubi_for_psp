/* The overlay's renderer (ui/render.h). */
#include "render.h"

#include <string.h>

int rubi_fb_ok(const RubiFb *fb)
{
    return fb && fb->pixels && fb->width >= 1 && fb->height >= 1 && fb->stride >= fb->width &&
           fb->stride <= RUBI_FB_MAX_SIDE && fb->height <= RUBI_FB_MAX_SIDE && fb->format >= RUBI_PIX_565 &&
           fb->format <= RUBI_PIX_8888 && (uintptr_t)fb->pixels % (uintptr_t)rubi_fb_bytes_per_pixel(fb->format) == 0;
}

RubiRect rubi_rect_and(RubiRect r, RubiRect s)
{
    /* 64-bit ends: no overflow whatever the rectangles hold */
    int64_t x0 = r.x > s.x ? r.x : s.x, y0 = r.y > s.y ? r.y : s.y;
    int64_t rx1 = (int64_t)r.x + (r.w > 0 ? r.w : 0), sx1 = (int64_t)s.x + (s.w > 0 ? s.w : 0);
    int64_t ry1 = (int64_t)r.y + (r.h > 0 ? r.h : 0), sy1 = (int64_t)s.y + (s.h > 0 ? s.h : 0);
    int64_t x1 = rx1 < sx1 ? rx1 : sx1, y1 = ry1 < sy1 ? ry1 : sy1;
    RubiRect o = {0, 0, 0, 0};
    if (x1 > x0 && y1 > y0) {
        o.x = (int)x0;
        o.y = (int)y0;
        o.w = (int)(x1 - x0);
        o.h = (int)(y1 - y0);
    }
    return o;
}

void rubi_canvas_init(RubiCanvas *c, const RubiFb *fb)
{
    RubiRect none = {0, 0, 0, 0};
    c->fb = *fb;
    c->clip = none;
    if (rubi_fb_ok(fb)) {
        c->clip.w = fb->width;
        c->clip.h = fb->height;
    }
}

void rubi_canvas_clip(RubiCanvas *c, RubiRect r)
{
    c->clip = rubi_rect_and(c->clip, r);
}

/* r inside the canvas: its clip and its framebuffer. 0 when nothing is left (or the framebuffer is not usable). */
static int area(const RubiCanvas *c, RubiRect *r)
{
    RubiRect all = {0, 0, 0, 0};
    if (!c || !rubi_fb_ok(&c->fb))
        return 0;
    all.w = c->fb.width;
    all.h = c->fb.height;
    *r = rubi_rect_and(rubi_rect_and(*r, c->clip), all);
    return !rubi_rect_empty(*r);
}

static uint8_t *at(const RubiFb *fb, int x, int y)
{
    return (uint8_t *)fb->pixels +
           ((size_t)y * (size_t)fb->stride + (size_t)x) * (size_t)rubi_fb_bytes_per_pixel(fb->format);
}

uint32_t rubi_pixel(int format, uint32_t rgb)
{
    uint32_t r = rgb >> 16 & 255u, g = rgb >> 8 & 255u, b = rgb & 255u;
    switch (format) {
    case RUBI_PIX_565:
        return r >> 3 | (g >> 2) << 5 | (b >> 3) << 11;
    case RUBI_PIX_5551:
        return r >> 3 | (g >> 3) << 5 | (b >> 3) << 10 | 0x8000u;
    case RUBI_PIX_4444:
        return r >> 4 | (g >> 4) << 4 | (b >> 4) << 8 | 0xF000u;
    default:
        return r | g << 8 | b << 16 | 0xFF000000u;
    }
}

static uint32_t widen(uint32_t v, int bits)
{
    return bits == 6 ? (v << 2 | v >> 4) : bits == 5 ? (v << 3 | v >> 2) : (v << 4 | v);
}

uint32_t rubi_pixel_rgb(int format, uint32_t p)
{
    uint32_t r, g, b;
    switch (format) {
    case RUBI_PIX_565:
        r = widen(p & 31u, 5), g = widen(p >> 5 & 63u, 6), b = widen(p >> 11 & 31u, 5);
        break;
    case RUBI_PIX_5551:
        r = widen(p & 31u, 5), g = widen(p >> 5 & 31u, 5), b = widen(p >> 10 & 31u, 5);
        break;
    case RUBI_PIX_4444:
        r = widen(p & 15u, 4), g = widen(p >> 4 & 15u, 4), b = widen(p >> 8 & 15u, 4);
        break;
    default:
        r = p & 255u, g = p >> 8 & 255u, b = p >> 16 & 255u;
        break;
    }
    return r << 16 | g << 8 | b;
}

uint32_t rubi_get_pixel(const RubiFb *fb, int x, int y)
{
    if (!rubi_fb_ok(fb) || x < 0 || y < 0 || x >= fb->width || y >= fb->height)
        return 0;
    if (fb->format == RUBI_PIX_8888)
        return *(const uint32_t *)at(fb, x, y);
    return *(const uint16_t *)at(fb, x, y);
}

/* p's colour channels times k / 256 (k <= 256), its alpha bits kept. */
static uint32_t scale(int format, uint32_t p, uint32_t k)
{
    switch (format) {
    case RUBI_PIX_565:
        return ((p & 31u) * k >> 8) | ((p >> 5 & 63u) * k >> 8) << 5 | ((p >> 11 & 31u) * k >> 8) << 11;
    case RUBI_PIX_5551:
        return ((p & 31u) * k >> 8) | ((p >> 5 & 31u) * k >> 8) << 5 | ((p >> 10 & 31u) * k >> 8) << 10 |
               (p & 0x8000u);
    case RUBI_PIX_4444:
        return ((p & 15u) * k >> 8) | ((p >> 4 & 15u) * k >> 8) << 4 | ((p >> 8 & 15u) * k >> 8) << 8 |
               (p & 0xF000u);
    default:
        return (((p & 0x00FF00FFu) * k >> 8) & 0x00FF00FFu) | (((p & 0x0000FF00u) * k >> 8) & 0x0000FF00u) |
               (p & 0xFF000000u);
    }
}

/* One channel moved toward c by a / 256. */
static uint32_t mix(uint32_t v, uint32_t c, uint32_t a)
{
    return (v * (256u - a) + c * a) >> 8;
}

/* p moved toward the opaque pixel q of the same format by a / 256 (a <= 256), its alpha bits kept. */
static uint32_t toward(int format, uint32_t p, uint32_t q, uint32_t a)
{
    switch (format) {
    case RUBI_PIX_565:
        return mix(p & 31u, q & 31u, a) | mix(p >> 5 & 63u, q >> 5 & 63u, a) << 5 |
               mix(p >> 11 & 31u, q >> 11 & 31u, a) << 11;
    case RUBI_PIX_5551:
        return mix(p & 31u, q & 31u, a) | mix(p >> 5 & 31u, q >> 5 & 31u, a) << 5 |
               mix(p >> 10 & 31u, q >> 10 & 31u, a) << 10 | (p & 0x8000u);
    case RUBI_PIX_4444:
        return mix(p & 15u, q & 15u, a) | mix(p >> 4 & 15u, q >> 4 & 15u, a) << 4 |
               mix(p >> 8 & 15u, q >> 8 & 15u, a) << 8 | (p & 0xF000u);
    default:
        return mix(p & 255u, q & 255u, a) | mix(p >> 8 & 255u, q >> 8 & 255u, a) << 8 |
               mix(p >> 16 & 255u, q >> 16 & 255u, a) << 16 | (p & 0xFF000000u);
    }
}

void rubi_fill(const RubiCanvas *c, RubiRect r, uint32_t rgb)
{
    uint32_t pix;
    if (!area(c, &r))
        return;
    pix = rubi_pixel(c->fb.format, rgb);
    for (int y = r.y; y < r.y + r.h; y++) {
        if (c->fb.format == RUBI_PIX_8888) {
            uint32_t *p = (uint32_t *)at(&c->fb, r.x, y);
            for (int i = 0; i < r.w; i++)
                p[i] = pix;
        } else {
            uint16_t *p = (uint16_t *)at(&c->fb, r.x, y);
            for (int i = 0; i < r.w; i++)
                p[i] = (uint16_t)pix;
        }
    }
}

void rubi_outline(const RubiCanvas *c, RubiRect r, uint32_t rgb)
{
    RubiRect top, bottom, left, right;
    if (r.w <= 0 || r.h <= 0)
        return;
    /* far edges are off any canvas anyway: bring them within a margin of it first, so the sums below cannot overflow */
    r = rubi_rect_and(r, (RubiRect){-16, -16, RUBI_FB_MAX_SIDE + 32, RUBI_FB_MAX_SIDE + 32});
    if (rubi_rect_empty(r))
        return;
    top = bottom = left = right = r;
    top.h = 1;
    rubi_fill(c, top, rgb);
    if (r.h > 1) {
        bottom.y = r.y + r.h - 1;
        bottom.h = 1;
        rubi_fill(c, bottom, rgb);
    }
    if (r.h > 2) {
        left.y = right.y = r.y + 1;
        left.h = right.h = r.h - 2;
        left.w = right.w = 1;
        rubi_fill(c, left, rgb);
        if (r.w > 1) {
            right.x = r.x + r.w - 1;
            rubi_fill(c, right, rgb);
        }
    }
}

void rubi_blend(const RubiCanvas *c, RubiRect r, uint32_t rgb, unsigned alpha)
{
    uint32_t q, a = alpha > 256u ? 256u : alpha;
    if (!a || !area(c, &r))
        return;
    q = rubi_pixel(c->fb.format, rgb);
    for (int y = r.y; y < r.y + r.h; y++) {
        if (c->fb.format == RUBI_PIX_8888) {
            uint32_t *p = (uint32_t *)at(&c->fb, r.x, y);
            for (int i = 0; i < r.w; i++)
                p[i] = toward(RUBI_PIX_8888, p[i], q, a);
        } else {
            uint16_t *p = (uint16_t *)at(&c->fb, r.x, y);
            for (int i = 0; i < r.w; i++)
                p[i] = (uint16_t)toward(c->fb.format, p[i], q, a);
        }
    }
}

void rubi_dim(const RubiCanvas *c, RubiRect r, unsigned keep)
{
    uint32_t k = keep > 256u ? 256u : keep;
    if (k == 256u || !area(c, &r))
        return;
    for (int y = r.y; y < r.y + r.h; y++) {
        if (c->fb.format == RUBI_PIX_8888) {
            uint32_t *p = (uint32_t *)at(&c->fb, r.x, y);
            for (int i = 0; i < r.w; i++)
                p[i] = scale(RUBI_PIX_8888, p[i], k);
        } else {
            uint16_t *p = (uint16_t *)at(&c->fb, r.x, y);
            for (int i = 0; i < r.w; i++)
                p[i] = (uint16_t)scale(c->fb.format, p[i], k);
        }
    }
}

int rubi_restore(const RubiCanvas *c, const RubiFb *backup, RubiRect r, unsigned keep)
{
    RubiRect b = {0, 0, 0, 0};
    uint32_t k = keep > 256u ? 256u : keep;
    size_t bpp;
    if (!c || !rubi_fb_ok(&c->fb) || !rubi_fb_ok(backup) || backup->format != c->fb.format)
        return -1;
    b.w = backup->width;
    b.h = backup->height;
    r = rubi_rect_and(r, b);
    if (!area(c, &r))
        return 0;
    bpp = (size_t)rubi_fb_bytes_per_pixel(c->fb.format);
    for (int y = r.y; y < r.y + r.h; y++) {
        const uint8_t *s = at(backup, r.x, y);
        uint8_t *d = at(&c->fb, r.x, y);
        if (k == 256u) {
            memmove(d, s, (size_t)r.w * bpp);
        } else if (c->fb.format == RUBI_PIX_8888) {
            for (int i = 0; i < r.w; i++)
                ((uint32_t *)d)[i] = scale(RUBI_PIX_8888, ((const uint32_t *)s)[i], k);
        } else {
            for (int i = 0; i < r.w; i++)
                ((uint16_t *)d)[i] = (uint16_t)scale(c->fb.format, ((const uint16_t *)s)[i], k);
        }
    }
    return 0;
}

void rubi_glyph(const RubiCanvas *c, int x, int y, const uint8_t *bits, int w, int h, int row_bytes, uint32_t rgb)
{
    RubiRect r;
    uint32_t pix;
    int gx0, gx1;
    if (!bits || w <= 0 || h <= 0 || row_bytes < (w + 7) / 8)
        return;
    r.x = x, r.y = y, r.w = w, r.h = h;
    if (!area(c, &r))
        return;
    pix = rubi_pixel(c->fb.format, rgb);
    gx0 = r.x - x; /* the glyph's first and last columns inside the canvas */
    gx1 = gx0 + r.w;
    for (int py = r.y; py < r.y + r.h; py++) {
        const uint8_t *row = bits + (size_t)(py - y) * (size_t)row_bytes;
        uint8_t *line = at(&c->fb, r.x, py); /* the pixel of column gx0 */
        if (c->fb.format == RUBI_PIX_8888) {
            for (int gx = gx0; gx < gx1; gx++)
                if (row[gx >> 3] & (0x80u >> (gx & 7)))
                    ((uint32_t *)line)[gx - gx0] = pix;
        } else {
            for (int gx = gx0; gx < gx1; gx++)
                if (row[gx >> 3] & (0x80u >> (gx & 7)))
                    ((uint16_t *)line)[gx - gx0] = (uint16_t)pix;
        }
    }
}

void rubi_damage_clear(RubiDamage *d)
{
    d->n = 0;
}

static int touches(RubiRect a, RubiRect b)
{
    return (int64_t)a.x <= (int64_t)b.x + b.w && (int64_t)b.x <= (int64_t)a.x + a.w &&
           (int64_t)a.y <= (int64_t)b.y + b.h && (int64_t)b.y <= (int64_t)a.y + a.h;
}

static RubiRect bound(RubiRect a, RubiRect b)
{
    int64_t x0 = a.x < b.x ? a.x : b.x, y0 = a.y < b.y ? a.y : b.y;
    int64_t x1 = (int64_t)a.x + a.w > (int64_t)b.x + b.w ? (int64_t)a.x + a.w : (int64_t)b.x + b.w;
    int64_t y1 = (int64_t)a.y + a.h > (int64_t)b.y + b.h ? (int64_t)a.y + a.h : (int64_t)b.y + b.h;
    RubiRect o;
    o.x = (int)x0;
    o.y = (int)y0;
    o.w = x1 - x0 > 0x7FFFFFFF ? 0x7FFFFFFF : (int)(x1 - x0);
    o.h = y1 - y0 > 0x7FFFFFFF ? 0x7FFFFFFF : (int)(y1 - y0);
    return o;
}

static int64_t surface(RubiRect r)
{
    return (int64_t)r.w * r.h;
}

/* Touching, and their bounding box adds at most a quarter of their area (or 256 pixels) that neither covers: a
 * contained or adjacent rectangle merges, a box outline's four edges do not. */
static int worth_merging(RubiRect a, RubiRect b)
{
    int64_t waste;
    if (!touches(a, b))
        return 0;
    waste = surface(bound(a, b)) - surface(a) - surface(b) + surface(rubi_rect_and(a, b));
    return waste <= 256 || waste * 4 <= surface(a) + surface(b);
}

void rubi_damage_add(RubiDamage *d, RubiRect r)
{
    /* what lies beyond twice the largest canvas is never drawn: cut it off, so bounding boxes stay exact */
    r = rubi_rect_and(r, (RubiRect){-2 * RUBI_FB_MAX_SIDE, -2 * RUBI_FB_MAX_SIDE, 5 * RUBI_FB_MAX_SIDE,
                                    5 * RUBI_FB_MAX_SIDE});
    if (rubi_rect_empty(r))
        return;
    /* Each pass either inserts r (and returns) or takes one rectangle out of the list into r: at most
     * RUBI_DAMAGE_MAX + 1 passes, no recursion. */
    for (;;) {
        int i, best = 0;
        int64_t growth = 0;
        for (i = 0; i < d->n; i++)
            if (worth_merging(d->r[i], r))
                break;
        if (i < d->n) {
            r = bound(d->r[i], r);
            d->r[i] = d->r[--d->n];
            continue;
        }
        if (d->n < RUBI_DAMAGE_MAX) {
            d->r[d->n++] = r;
            return;
        }
        for (i = 0; i < d->n; i++) {
            int64_t g = surface(bound(d->r[i], r)) - surface(d->r[i]);
            if (!i || g < growth) {
                best = i;
                growth = g;
            }
        }
        r = bound(d->r[best], r);
        d->r[best] = d->r[--d->n];
    }
}
