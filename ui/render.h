/* The overlay's renderer (docs/design.md §6.2): fills, dimming (a blend toward black), blends toward a colour, 1-pixel
 * outlines, 1-bpp glyphs in a colour, and restoring a rectangle from the frame backup, in all four of the display's
 * pixel formats and with any stride. Platform-neutral: no allocation, no PSP call; the caller passes the shown buffer
 * through its uncached mirror and the backup the same way (ADR-0002), and the renderer only reads and writes the pixels
 * it is given.
 *
 * Every operation clips to its canvas: the framebuffer's width x height (never the stride's padding) and the canvas's
 * clip rectangle. Colours are 0xRRGGBB, as Rubi for Vita's VJO_RGB_* (core/styled.h); a drawn pixel is opaque, and a
 * dimmed or blended one keeps its alpha bits (the display ignores them).
 *
 * Pixel layouts, red in the low bits as on the PSP: 565 (R 0-4, G 5-10, B 11-15), 5551 (R 0-4, G 5-9, B 10-14,
 * A 15), 4444 (R 0-3, G 4-7, B 8-11, A 12-15), 8888 (R 0-7, G 8-15, B 16-23, A 24-31). */
#ifndef RUBI_RENDER_H
#define RUBI_RENDER_H
#include <stddef.h>
#include <stdint.h>
#include "../include/rubi_fb.h"

/* The largest framebuffer the renderer accepts each way (so every offset fits 32 bits with room). */
#define RUBI_FB_MAX_SIDE 4096

/* Where drawing goes: a framebuffer and a clip rectangle inside it. */
typedef struct {
    RubiFb fb;
    RubiRect clip;
} RubiCanvas;

/* 1 when fb can be drawn on: pixels set, 1 <= width <= stride <= RUBI_FB_MAX_SIDE, 1 <= height <= RUBI_FB_MAX_SIDE,
 * a known format. Every operation on a canvas whose fb is not is a no-op. */
int rubi_fb_ok(const RubiFb *fb);

/* r and s intersected (w or h 0 when they do not meet). */
RubiRect rubi_rect_and(RubiRect r, RubiRect s);
static inline int rubi_rect_empty(RubiRect r) { return r.w <= 0 || r.h <= 0; }

/* A canvas over the whole of fb; its clip is then narrowed with rubi_canvas_clip. */
void rubi_canvas_init(RubiCanvas *c, const RubiFb *fb);
void rubi_canvas_clip(RubiCanvas *c, RubiRect r);

/* A colour as the format's opaque pixel, and a pixel back as 0xRRGGBB (each channel widened by repeating its high
 * bits, so 0xFFFFFF and 0 survive the round trip in every format). */
uint32_t rubi_pixel(int format, uint32_t rgb);
uint32_t rubi_pixel_rgb(int format, uint32_t pixel);
/* fb's pixel at (x, y) (the raw value), 0 outside it. For tests and the sample image. */
uint32_t rubi_get_pixel(const RubiFb *fb, int x, int y);

void rubi_fill(const RubiCanvas *c, RubiRect r, uint32_t rgb);
/* r's 1-pixel border. */
void rubi_outline(const RubiCanvas *c, RubiRect r, uint32_t rgb);
/* Each pixel of r moved toward rgb by alpha / 256 (0: unchanged, 256: rgb). */
void rubi_blend(const RubiCanvas *c, RubiRect r, uint32_t rgb, unsigned alpha);
/* Each channel of r's pixels times keep / 256 (256: unchanged; 26: Rubi for Vita's panel, black at 0.9). */
void rubi_dim(const RubiCanvas *c, RubiRect r, unsigned keep);
/* r of backup copied into the canvas, each channel times keep / 256 on the way (256: an exact copy). backup must have
 * the canvas's format; its size and stride may differ (the common area is copied). Returns 0, or -1 when backup is
 * not usable (nothing is drawn). */
int rubi_restore(const RubiCanvas *c, const RubiFb *backup, RubiRect r, unsigned keep);
/* A 1-bpp glyph of w x h pixels at (x, y), its rows row_bytes apart, the leftmost pixel in each byte's high bit: set
 * bits are drawn in rgb, clear ones left as they are. */
void rubi_glyph(const RubiCanvas *c, int x, int y, const uint8_t *bits, int w, int h, int row_bytes, uint32_t rgb);

/* Damage: the rectangles to redraw. A rectangle touching one in the list merges with it when their bounding box adds
 * little that neither covers (a contained or an adjacent one does; a box outline's four edges do not); when the list
 * is full, a new one is merged into the one whose bounding box grows least. Rectangles may overlap: redrawing a
 * pixel twice gives the same picture. */
#define RUBI_DAMAGE_MAX 8
typedef struct {
    RubiRect r[RUBI_DAMAGE_MAX];
    int n;
} RubiDamage;
void rubi_damage_clear(RubiDamage *d);
void rubi_damage_add(RubiDamage *d, RubiRect r);
#endif
