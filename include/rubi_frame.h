/* The shown framebuffer's checks and its uncached mirror (design §6.1 step 4, §6.2). Platform-neutral, host-tested.
 *
 * A frame the overlay may touch: address not 0 (0 is the display off), 16-byte aligned, a stride that is a multiple of
 * 64 pixels and at least the width, a known format, and its whole extent (stride x 272 pixels) inside VRAM or inside
 * P2, compared as physical addresses [cited: PPSSPP Core/HLE/sceDisplay.cpp:869-879 for the display's own rules].
 * RubiUi reads and writes it only through the uncached mirror, so neither the display nor the GE sees stale or late
 * cache lines [cited: review-rubi-psp-mem F5]. */
#ifndef RUBI_FRAME_CHECK_H
#define RUBI_FRAME_CHECK_H
#include <stdint.h>
#include "rubi_fb.h"

#define RUBI_FRAME_W 480
#define RUBI_FRAME_H 272
#define RUBI_VRAM_PHYS 0x04000000u
#define RUBI_VRAM_BYTES (2u * 1024u * 1024u)

/* (address & 0x1FFFFFFF) | 0x40000000 */
static inline uint32_t rubi_uncached(uint32_t addr) { return (addr & 0x1FFFFFFFu) | 0x40000000u; }

/* 1 and the frame (pixels at the uncached mirror) when top/stride/format pass; else 0 and *why. p2_start/p2_size: P2's
 * range as the start queried it. */
int rubi_frame_check(uint32_t top, int stride, int format, uint32_t p2_start, uint32_t p2_size, RubiFb *out,
                     const char **why);
/* The bytes the display reads for a frame: stride x height x bytes per pixel. */
uint32_t rubi_frame_extent(int stride, int format);
#endif
