#include "font8.h"

uint32_t rubi_px_white(int format) { return format == RUBI_PIX_8888 ? 0xFFFFFFFFu : 0xFFFFu; }

uint32_t rubi_px_dim(uint32_t px, int format)
{
    switch (format) {
    case RUBI_PIX_565: return (px >> 1) & 0x7BEFu;                          /* r5 g6 b5 */
    case RUBI_PIX_5551: return ((px >> 1) & 0x3DEFu) | (px & 0x8000u);      /* r5 g5 b5, alpha kept */
    case RUBI_PIX_4444: return ((px >> 1) & 0x0777u) | (px & 0xF000u);      /* r4 g4 b4, alpha kept */
    default: return ((px >> 1) & 0x007F7F7Fu) | (px & 0xFF000000u);        /* r8 g8 b8, alpha kept */
    }
}

uint32_t rubi_px_get(const RubiFb *fb, int x, int y)
{
    if (fb->format == RUBI_PIX_8888)
        return ((const volatile uint32_t *)fb->pixels)[y * fb->stride + x];
    return ((const volatile uint16_t *)fb->pixels)[y * fb->stride + x];
}

void rubi_px_set(const RubiFb *fb, int x, int y, uint32_t px)
{
    if (x < 0 || y < 0 || x >= fb->width || y >= fb->height)
        return;
    if (fb->format == RUBI_PIX_8888)
        ((volatile uint32_t *)fb->pixels)[y * fb->stride + x] = px;
    else
        ((volatile uint16_t *)fb->pixels)[y * fb->stride + x] = (uint16_t)px;
}

void rubi_tp_dim_rows(const RubiFb *dst, const RubiFb *src, int y0, int y1)
{
    int x, y;
    for (y = y0; y < y1 && y < dst->height; y++)
        for (x = 0; x < dst->width; x++)
            rubi_px_set(dst, x, y, rubi_px_dim(rubi_px_get(src, x, y), dst->format));
}

void rubi_tp_copy_rows(const RubiFb *dst, const RubiFb *src, int y0, int y1)
{
    int y, i, words = dst->width * rubi_fb_bytes_per_pixel(dst->format) / 4;
    int bpp = rubi_fb_bytes_per_pixel(dst->format);
    for (y = y0; y < y1 && y < dst->height; y++) {
        volatile uint32_t *d = (volatile uint32_t *)((uint8_t *)dst->pixels + (uint32_t)y * (uint32_t)dst->stride * (uint32_t)bpp);
        const volatile uint32_t *s =
            (const volatile uint32_t *)((const uint8_t *)src->pixels + (uint32_t)y * (uint32_t)src->stride * (uint32_t)bpp);
        for (i = 0; i < words; i++)
            d[i] = s[i];
    }
}

static void fill(const RubiFb *fb, int x0, int y0, int w, int h, uint32_t px)
{
    int x, y;
    for (y = y0; y < y0 + h; y++)
        for (x = x0; x < x0 + w; x++)
            rubi_px_set(fb, x, y, px);
}

void rubi_tp_char(const RubiFb *dst, int x, int y, int scale, int ch)
{
    const uint8_t *g;
    int r, c;
    uint32_t white = rubi_px_white(dst->format);
    if (ch >= 'a' && ch <= 'z')
        ch -= 32;
    if (ch < 32 || ch > 95)
        ch = '?';
    g = rubi_font8[ch - 32];
    for (r = 0; r < 8; r++)
        for (c = 0; c < 8; c++)
            if (g[r] & (0x80u >> c))
                fill(dst, x + c * scale, y + r * scale, scale, scale, white);
}

void rubi_tp_box_text(const RubiFb *dst, const char *const *lines, int n)
{
    uint32_t white = rubi_px_white(dst->format);
    int i, y = RUBI_TP_TEXT_Y;
    fill(dst, RUBI_TP_BOX_X, RUBI_TP_BOX_Y, RUBI_TP_BOX_W, RUBI_TP_BORDER, white);
    fill(dst, RUBI_TP_BOX_X, RUBI_TP_BOX_Y + RUBI_TP_BOX_H - RUBI_TP_BORDER, RUBI_TP_BOX_W, RUBI_TP_BORDER, white);
    fill(dst, RUBI_TP_BOX_X, RUBI_TP_BOX_Y, RUBI_TP_BORDER, RUBI_TP_BOX_H, white);
    fill(dst, RUBI_TP_BOX_X + RUBI_TP_BOX_W - RUBI_TP_BORDER, RUBI_TP_BOX_Y, RUBI_TP_BORDER, RUBI_TP_BOX_H, white);
    for (i = 0; i < n && i < RUBI_TP_LINES && lines[i]; i++) {
        int scale = i == 0 ? 2 : 1, x = RUBI_TP_TEXT_X;
        const char *s;
        for (s = lines[i]; *s && x + 8 * scale <= RUBI_TP_BOX_X + RUBI_TP_BOX_W - 8; s++, x += 8 * scale)
            rubi_tp_char(dst, x, y, scale, (unsigned char)*s);
        y += i == 0 ? 2 * RUBI_TP_LINE_H : RUBI_TP_LINE_H;
    }
}
