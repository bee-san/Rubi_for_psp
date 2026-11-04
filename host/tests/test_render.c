/* The renderer (ui/render.c): every operation in all four pixel formats with an odd stride, against golden checksums
 * of the whole buffer (padding included), plus the properties the goldens stand for: clipping at every edge, the
 * stride's padding never written, dimming and blending ends, restoring from the backup, bad framebuffers ignored, and
 * the damage list's merging. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "../../ui/render.h"
#include "../../ui/font.h"

#define W 37
#define H 23
#define STRIDE 41 /* odd, and wider than W: its padding must never change */
#define BW 33     /* the backup: another size and stride */
#define BH 21

static uint32_t buf[STRIDE * H + 8], back[BW * BH + 8];

static uint32_t mask(int format)
{
    return format == RUBI_PIX_8888 ? 0xFFFFFFFFu : 0xFFFFu;
}

/* A deterministic pattern of raw pixel values. */
static void pattern(RubiFb *fb, uint32_t seed)
{
    for (int y = 0; y < fb->height; y++)
        for (int x = 0; x < fb->stride; x++) {
            uint32_t v = ((uint32_t)(y * fb->stride + x) + seed) * 2654435761u;
            v ^= v >> 13;
            if (fb->format == RUBI_PIX_8888)
                ((uint32_t *)fb->pixels)[y * fb->stride + x] = v;
            else
                ((uint16_t *)fb->pixels)[y * fb->stride + x] = (uint16_t)v;
        }
}

static uint32_t raw(const RubiFb *fb, int x, int y)
{
    if (fb->format == RUBI_PIX_8888)
        return ((const uint32_t *)fb->pixels)[y * fb->stride + x];
    return ((const uint16_t *)fb->pixels)[y * fb->stride + x];
}

static uint32_t checksum(const RubiFb *fb)
{
    return rubi_font_checksum((const uint8_t *)fb->pixels,
                              (size_t)fb->stride * (size_t)fb->height * (size_t)rubi_fb_bytes_per_pixel(fb->format));
}

static RubiFb make(int format, uint32_t *mem, int w, int h, int stride)
{
    RubiFb fb;
    fb.pixels = mem;
    fb.width = w;
    fb.height = h;
    fb.stride = stride;
    fb.format = format;
    return fb;
}

static RubiRect rect(int x, int y, int w, int h)
{
    RubiRect r;
    r.x = x, r.y = y, r.w = w, r.h = h;
    return r;
}

static const uint8_t *glyph_bits(char ch)
{
    RubiGlyph g;
    return rubi_font_find(&rubi_font_builtin, RUBI_FONT_BUILTIN_PX, (uint32_t)ch, &g) ? g.bits : NULL;
}

/* The golden scene: one of each operation, each crossing an edge somewhere. */
static void scene(RubiFb *fb, RubiFb *bk)
{
    RubiCanvas c, clipped;
    rubi_canvas_init(&c, fb);
    rubi_fill(&c, rect(3, 2, 10, 6), 0xFF2010);
    rubi_outline(&c, rect(-5, -5, 20, 12), 0x30E040);         /* the top-left corner off the buffer */
    rubi_blend(&c, rect(30, 15, 20, 20), 0x2040FF, 128);      /* off the right and bottom edges */
    rubi_dim(&c, rect(0, 10, W, 5), 64);
    rubi_glyph(&c, -2, -3, glyph_bits('A'), 6, 8, 1, 0xFFFFFF); /* clipped top-left */
    rubi_glyph(&c, 34, 19, glyph_bits('g'), 6, 8, 1, 0xFFD24A); /* clipped bottom-right */
    rubi_glyph(&c, 12, 12, glyph_bits('@'), 6, 8, 1, 0x9FD0FF);
    clipped = c;
    rubi_canvas_clip(&clipped, rect(5, 5, 10, 10));
    rubi_fill(&clipped, rect(0, 0, W, H), 0xFFFF00);          /* only the clip rectangle changes */
    CHECK(rubi_restore(&c, bk, rect(20, 0, 30, 8), 256) == 0); /* the backup is 33 wide: x 20..32 */
    CHECK(rubi_restore(&c, bk, rect(-4, 18, 10, 10), 100) == 0);
}

/* RUBI_RENDER_PPM=dir: each format's golden scene as dir/render_<format>.ppm, for a look (never committed). */
static void dump(const RubiFb *fb)
{
    const char *dir = getenv("RUBI_RENDER_PPM");
    char path[512];
    FILE *f;
    if (!dir)
        return;
    snprintf(path, sizeof(path), "%s/render_%d.ppm", dir, fb->format);
    if (!(f = fopen(path, "wb")))
        return;
    fprintf(f, "P6\n%d %d\n255\n", fb->width, fb->height);
    for (int y = 0; y < fb->height; y++)
        for (int x = 0; x < fb->width; x++) {
            uint32_t rgb = rubi_pixel_rgb(fb->format, rubi_get_pixel(fb, x, y));
            fputc((int)(rgb >> 16 & 255), f), fputc((int)(rgb >> 8 & 255), f), fputc((int)(rgb & 255), f);
        }
    fclose(f);
}

static void goldens(void)
{
    /* Recorded from this implementation and checked by the properties below; a change to any operation's pixels
     * changes them. */
    static const uint32_t golden[4] = {0xF2CE2F8Eu, 0xE6CF14ECu, 0xAE220876u, 0xB0359D42u};
    for (int f = RUBI_PIX_565; f <= RUBI_PIX_8888; f++) {
        RubiFb fb = make(f, buf, W, H, STRIDE), bk = make(f, back, BW, BH, BW);
        uint32_t pad[H][STRIDE - W], sum;
        pattern(&fb, 1);
        pattern(&bk, 7);
        for (int y = 0; y < H; y++)
            for (int x = W; x < STRIDE; x++)
                pad[y][x - W] = raw(&fb, x, y);
        scene(&fb, &bk);
        dump(&fb);
        for (int y = 0; y < H; y++)
            for (int x = W; x < STRIDE; x++)
                CHECK(raw(&fb, x, y) == pad[y][x - W]);
        sum = checksum(&fb);
        if (sum != golden[f])
            fprintf(stderr, "format %d: checksum 0x%08Xu, golden 0x%08Xu\n", f, (unsigned)sum, (unsigned)golden[f]);
        CHECK(sum == golden[f]);
    }
}

static void pixels_round_trip(void)
{
    for (int f = RUBI_PIX_565; f <= RUBI_PIX_8888; f++) {
        CHECK(rubi_pixel_rgb(f, rubi_pixel(f, 0xFFFFFF)) == 0xFFFFFF);
        CHECK(rubi_pixel_rgb(f, rubi_pixel(f, 0x000000)) == 0x000000);
        CHECK((rubi_pixel(f, 0) & ~mask(f)) == 0);
    }
    CHECK(rubi_pixel(RUBI_PIX_565, 0xFF0000) == 0x001F);    /* red in the low bits */
    CHECK(rubi_pixel(RUBI_PIX_565, 0x0000FF) == 0xF800);
    CHECK(rubi_pixel(RUBI_PIX_5551, 0x00FF00) == (0x03E0 | 0x8000));
    CHECK(rubi_pixel(RUBI_PIX_4444, 0x0000FF) == (0x0F00 | 0xF000));
    CHECK(rubi_pixel(RUBI_PIX_8888, 0x123456) == 0xFF563412u);
    CHECK(rubi_pixel_rgb(RUBI_PIX_8888, 0xFF563412u) == 0x123456);
}

/* The pixels that differ between two copies of a buffer, as a count and their bounding box. */
static int changed(const RubiFb *a, const uint32_t *before, RubiRect *box)
{
    int n = 0, x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
    RubiFb b = *a;
    b.pixels = (void *)before;
    for (int y = 0; y < a->height; y++)
        for (int x = 0; x < a->stride; x++)
            if (raw(a, x, y) != raw(&b, x, y)) {
                n++;
                x0 = x < x0 ? x : x0, y0 = y < y0 ? y : y0, x1 = x > x1 ? x : x1, y1 = y > y1 ? y : y1;
            }
    *box = n ? rect(x0, y0, x1 - x0 + 1, y1 - y0 + 1) : rect(0, 0, 0, 0);
    return n;
}

static void clipping_at_every_edge(void)
{
    static uint32_t before[STRIDE * H + 8];
    /* A solid 6 x 8 block (every bit set) placed across each edge, and fully outside. */
    static const uint8_t block[8] = {0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC};
    const struct {
        int x, y, n;
        RubiRect box;
    } cases[] = {
        {-5, 4, 8, {0, 4, 1, 8}},        /* left: one column left */
        {W - 1, 4, 8, {W - 1, 4, 1, 8}}, /* right */
        {10, -7, 6, {10, 0, 6, 1}},      /* top: one row */
        {10, H - 1, 6, {10, H - 1, 6, 1}},
        {-5, -7, 1, {0, 0, 1, 1}},       /* a corner: one pixel */
        {W - 1, H - 1, 1, {W - 1, H - 1, 1, 1}},
        {-6, 4, 0, {0, 0, 0, 0}},        /* fully outside, each way */
        {W, 4, 0, {0, 0, 0, 0}},
        {10, -8, 0, {0, 0, 0, 0}},
        {10, H, 0, {0, 0, 0, 0}},
    };
    for (int f = RUBI_PIX_565; f <= RUBI_PIX_8888; f++) {
        RubiFb fb = make(f, buf, W, H, STRIDE);
        RubiCanvas c;
        rubi_canvas_init(&c, &fb);
        for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            RubiRect box;
            pattern(&fb, 3);
            memcpy(before, buf, sizeof(before));
            rubi_glyph(&c, cases[i].x, cases[i].y, block, 6, 8, 1, 0x7F7F7F);
            CHECK(changed(&fb, before, &box) <= cases[i].n);
            CHECK(box.x == cases[i].box.x && box.y == cases[i].box.y && box.w == cases[i].box.w &&
                  box.h == cases[i].box.h);
            /* the same rectangle as a fill */
            pattern(&fb, 3);
            rubi_fill(&c, rect(cases[i].x, cases[i].y, 6, 8), 0x7F7F7F);
            changed(&fb, before, &box);
            CHECK(box.x == cases[i].box.x && box.y == cases[i].box.y && box.w == cases[i].box.w &&
                  box.h == cases[i].box.h);
        }
        /* a huge rectangle fills exactly the buffer, never its padding */
        pattern(&fb, 3);
        memcpy(before, buf, sizeof(before));
        {
            RubiRect box;
            rubi_fill(&c, rect(-2000000000, -2000000000, 2100000000, 2100000000), 0x010203);
            CHECK(changed(&fb, before, &box) <= W * H);
            CHECK(box.x == 0 && box.y == 0 && box.w == W && box.h == H);
        }
    }
}

static void dimming_blending_and_restore(void)
{
    static uint32_t before[STRIDE * H + 8];
    for (int f = RUBI_PIX_565; f <= RUBI_PIX_8888; f++) {
        RubiFb fb = make(f, buf, W, H, STRIDE), bk = make(f, back, BW, BH, BW), other = bk;
        RubiCanvas c;
        RubiRect box;
        uint32_t alpha = f == RUBI_PIX_5551 ? 0x8000u : f == RUBI_PIX_4444 ? 0xF000u : f == RUBI_PIX_8888 ? 0xFF000000u : 0;
        rubi_canvas_init(&c, &fb);
        pattern(&fb, 5);
        memcpy(before, buf, sizeof(before));
        rubi_dim(&c, rect(0, 0, W, H), 256);
        CHECK(changed(&fb, before, &box) == 0);
        rubi_dim(&c, rect(0, 0, W, H), 0);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                RubiFb b = fb;
                b.pixels = before;
                CHECK(raw(&fb, x, y) == (raw(&b, x, y) & alpha)); /* black, the alpha bits kept */
            }
        pattern(&fb, 5);
        rubi_blend(&c, rect(0, 0, W, H), 0x123456, 256);
        CHECK(rubi_pixel_rgb(f, raw(&fb, 4, 4)) == rubi_pixel_rgb(f, rubi_pixel(f, 0x123456)));
        pattern(&fb, 5);
        memcpy(before, buf, sizeof(before));
        rubi_blend(&c, rect(0, 0, W, H), 0x123456, 0);
        CHECK(changed(&fb, before, &box) == 0);
        /* an exact restore copies the backup's pixels where both exist */
        pattern(&bk, 9);
        CHECK(rubi_restore(&c, &bk, rect(0, 0, W, H), 256) == 0);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                RubiFb b = fb;
                b.pixels = before;
                CHECK(raw(&fb, x, y) == (x < BW && y < BH ? raw(&bk, x, y) : raw(&b, x, y)));
            }
        /* another format, a bad backup: nothing is drawn */
        other.format = f == RUBI_PIX_8888 ? RUBI_PIX_565 : RUBI_PIX_8888;
        memcpy(before, buf, sizeof(before));
        CHECK(rubi_restore(&c, &other, rect(0, 0, W, H), 256) == -1);
        other = bk;
        other.stride = BW - 1;
        CHECK(rubi_restore(&c, &other, rect(0, 0, W, H), 256) == -1);
        CHECK(changed(&fb, before, &box) == 0);
    }
}

static void bad_framebuffers_are_ignored(void)
{
    static uint32_t before[STRIDE * H + 8];
    RubiFb ok = make(RUBI_PIX_8888, buf, W, H, STRIDE), bad[5];
    RubiCanvas c;
    RubiRect box;
    for (int i = 0; i < 5; i++)
        bad[i] = ok;
    bad[0].pixels = NULL;
    bad[1].stride = W - 1;
    bad[2].format = 4;
    bad[3].pixels = (uint8_t *)buf + 2; /* a 32-bit format at a 2-byte address */
    bad[4].height = 0;
    pattern(&ok, 11);
    memcpy(before, buf, sizeof(before));
    for (int i = 0; i < 5; i++) {
        CHECK(!rubi_fb_ok(&bad[i]));
        rubi_canvas_init(&c, &bad[i]);
        rubi_fill(&c, rect(0, 0, W, H), 0xFFFFFF);
        rubi_dim(&c, rect(0, 0, W, H), 3);
        rubi_glyph(&c, 0, 0, glyph_bits('A'), 6, 8, 1, 0xFFFFFF);
    }
    CHECK(changed(&ok, before, &box) == 0);
    CHECK(rubi_fb_ok(&ok));
}

static void damage_merges(void)
{
    RubiDamage d;
    int64_t area = 0;
    rubi_damage_clear(&d);
    rubi_damage_add(&d, rect(0, 0, 10, 10));
    rubi_damage_add(&d, rect(10, 0, 5, 10)); /* adjacent, same height: merged */
    CHECK(d.n == 1 && d.r[0].w == 15 && d.r[0].h == 10);
    rubi_damage_add(&d, rect(2, 2, 3, 3)); /* contained: merged */
    CHECK(d.n == 1 && d.r[0].w == 15 && d.r[0].h == 10);
    rubi_damage_add(&d, rect(100, 100, 0, 5)); /* empty: ignored */
    CHECK(d.n == 1);
    /* a box outline's four edges stay four rectangles */
    rubi_damage_clear(&d);
    rubi_damage_add(&d, rect(100, 50, 200, 1));
    rubi_damage_add(&d, rect(100, 149, 200, 1));
    rubi_damage_add(&d, rect(100, 50, 1, 100));
    rubi_damage_add(&d, rect(299, 50, 1, 100));
    CHECK(d.n == 4);
    for (int i = 0; i < d.n; i++)
        area += (int64_t)d.r[i].w * d.r[i].h;
    CHECK(area == 200 + 200 + 100 + 100);
    rubi_damage_clear(&d);
    for (int i = 0; i < 20; i++) /* more than the list holds, none touching */
        rubi_damage_add(&d, rect(20 * i + 40, 3 * i, 4, 2));
    CHECK(d.n <= RUBI_DAMAGE_MAX && d.n >= 1);
    /* nothing added is lost: every point of every rectangle is inside one of the list's */
    for (int i = 0; i < 20; i++) {
        for (int py = 3 * i; py < 3 * i + 2; py++)
            for (int px = 20 * i + 40; px < 20 * i + 44; px++) {
                int in = 0;
                for (int k = 0; k < d.n; k++)
                    in |= px >= d.r[k].x && px < d.r[k].x + d.r[k].w && py >= d.r[k].y && py < d.r[k].y + d.r[k].h;
                CHECK(in);
            }
    }
    /* and the list never grows past the rectangles' bounding box */
    area = 0;
    for (int a = 0; a < d.n; a++)
        area += (int64_t)d.r[a].w * d.r[a].h;
    CHECK(area > 0 && area <= (int64_t)(20 * 19 + 4) * (3 * 19 + 2));
}

/* Rectangles far outside what the overlay passes (UBSan checks the sums): an outline whose far edges are past any
 * canvas draws exactly the edges on it; a damage rectangle near INT_MIN merged with a screen one keeps covering it. */
static void extreme_rectangles(void)
{
    static uint32_t before[STRIDE * H + 8];
    RubiFb fb = make(RUBI_PIX_8888, buf, W, H, STRIDE);
    RubiCanvas c;
    RubiRect box;
    RubiDamage d;
    rubi_canvas_init(&c, &fb);
    pattern(&fb, 13);
    memcpy(before, buf, sizeof(before));
    rubi_outline(&c, rect(0x7FFFFFF0, 0x7FFFFFF0, 0x7FFFFFFF, 0x7FFFFFFF), 0xFFFFFF); /* all off the canvas */
    rubi_outline(&c, rect(-0x7FFFFFFF, -0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF), 0xFFFFFF);
    CHECK(changed(&fb, before, &box) == 0);
    /* left and top edges on the canvas, the far ones beyond it: two lines */
    rubi_outline(&c, rect(3, 2, 0x7FFFFFFF, 0x7FFFFFFF), 0xFFFFFF);
    CHECK(changed(&fb, before, &box) == (W - 3) + (H - 2) - 1 && box.x == 3 && box.y == 2);
    rubi_damage_clear(&d);
    rubi_damage_add(&d, rect(-0x7FFFFFFF, 0, 0x7FFFFFFF, 10));
    rubi_damage_add(&d, rect(0, 0, 480, 272));
    {
        int in = 0;
        for (int i = 0; i < d.n; i++)
            in |= d.r[i].x <= 0 && d.r[i].x + d.r[i].w >= 480 && d.r[i].y <= 0 && d.r[i].y + d.r[i].h >= 272;
        CHECK(in); /* the screen stays covered */
    }
    /* random lists mixing screen rectangles and huge ones: every screen pixel of every rectangle added stays covered
     * (sampled at its corners and centre, clipped to the screen) */
    {
        uint32_t rng = 0xD00Du;
        int lost = 0;
        for (int round = 0; round < 20000; round++) {
            RubiRect added[12];
            int n = 2 + (int)(rng % 10);
            rubi_damage_clear(&d);
            for (int i = 0; i < n; i++) {
                rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5;
                if (rng % 4 == 0) /* far off, reaching onto the screen */
                    added[i] = rect(-0x7FFFFF00 + (int)(rng % 256), (int)(rng >> 8) % 272, 0x7FFFFF00, 1 + (int)(rng >> 16) % 50);
                else
                    added[i] = rect((int)(rng % 480), (int)(rng >> 9) % 272, 1 + (int)(rng >> 18) % 60, 1 + (int)(rng >> 24) % 40);
                rubi_damage_add(&d, added[i]);
            }
            for (int i = 0; i < n; i++) {
                RubiRect on = rubi_rect_and(added[i], rect(0, 0, 480, 272));
                int px[5], py[5];
                if (rubi_rect_empty(on))
                    continue;
                px[0] = on.x, py[0] = on.y, px[1] = on.x + on.w - 1, py[1] = on.y, px[2] = on.x, py[2] = on.y + on.h - 1;
                px[3] = on.x + on.w - 1, py[3] = on.y + on.h - 1, px[4] = on.x + on.w / 2, py[4] = on.y + on.h / 2;
                for (int k = 0; k < 5; k++) {
                    int in = 0;
                    for (int j = 0; j < d.n; j++)
                        in |= (int64_t)px[k] >= d.r[j].x && (int64_t)px[k] < (int64_t)d.r[j].x + d.r[j].w &&
                              (int64_t)py[k] >= d.r[j].y && (int64_t)py[k] < (int64_t)d.r[j].y + d.r[j].h;
                    lost += !in;
                }
            }
        }
        CHECK(lost == 0);
    }
}

int main(void)
{
    pixels_round_trip();
    extreme_rectangles();
    goldens();
    clipping_at_every_edge();
    dimming_blending_and_restore();
    bad_framebuffers_are_ignored();
    damage_merges();
    DONE();
}
