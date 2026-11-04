/* A framebuffer as the PSP's display gives it (sceDisplayGetFrameBuf): its pixels, its size, its stride in pixels (512
 * in retail games) and its format, numbered as PSP_DISPLAY_PIXEL_FORMAT_*. The renderer, OCR's grey crop and the
 * card's JPEG all take one. */
#ifndef RUBI_FB_H
#define RUBI_FB_H
#include <stdint.h>
#define RUBI_PIX_565  0
#define RUBI_PIX_5551 1
#define RUBI_PIX_4444 2
#define RUBI_PIX_8888 3
typedef struct {
    void *pixels;
    int width, height; /* 480 x 272 on a PSP */
    int stride;        /* pixels per row */
    int format;        /* RUBI_PIX_* */
} RubiFb;
typedef struct {
    int x, y, w, h;
} RubiRect;
static inline int rubi_fb_bytes_per_pixel(int format) { return format == RUBI_PIX_8888 ? 4 : 2; }
#endif
