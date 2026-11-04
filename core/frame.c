#include "../include/rubi_frame.h"

uint32_t rubi_frame_extent(int stride, int format)
{
    return (uint32_t)stride * RUBI_FRAME_H * (uint32_t)rubi_fb_bytes_per_pixel(format);
}

static int inside(uint32_t a, uint32_t len, uint32_t start, uint32_t size)
{
    uint64_t a0 = a & 0x1FFFFFFFu, s0 = start & 0x1FFFFFFFu;
    return size && a0 >= s0 && a0 + len <= s0 + (uint64_t)size;
}

int rubi_frame_check(uint32_t top, int stride, int format, uint32_t p2_start, uint32_t p2_size, RubiFb *out,
                     const char **why)
{
    uint32_t extent;
    *why = "";
    if (top == 0)
        *why = "the display is off (address 0)";
    else if (top & 15u)
        *why = "address not 16-byte aligned";
    else if (stride < RUBI_FRAME_W || stride > 4096 || stride % 64)
        *why = "stride not a multiple of 64 of at least 480";
    else if (format < RUBI_PIX_565 || format > RUBI_PIX_8888)
        *why = "unknown pixel format";
    if (**why)
        return 0;
    extent = rubi_frame_extent(stride, format);
    if (!inside(top, extent, RUBI_VRAM_PHYS, RUBI_VRAM_BYTES) && !inside(top, extent, p2_start, p2_size)) {
        *why = "frame not inside VRAM or P2";
        return 0;
    }
    out->pixels = (void *)(uintptr_t)rubi_uncached(top);
    out->width = RUBI_FRAME_W;
    out->height = RUBI_FRAME_H;
    out->stride = stride;
    out->format = format;
    return 1;
}
