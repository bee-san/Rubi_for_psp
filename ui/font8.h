/* The UI module's tiny 8 x 8 font (ASCII 32-95, lower case drawn as upper case; tools/gen_font8.py draws the glyphs)
 * and the test pattern drawn until the overlay part lands: the frozen frame dimmed, a box, and a few lines of text
 * (the disc ID first). Platform-neutral: it draws into any RubiFb, which on a PSP is the shown buffer's uncached
 * mirror. Host-tested with exact pixels for the four formats. */
#ifndef RUBI_UI_FONT8_H
#define RUBI_UI_FONT8_H
#include <stdint.h>
#include "../include/rubi_fb.h"

#define RUBI_FONT8_GLYPHS 64 /* ASCII 32-95 */
extern const uint8_t rubi_font8[RUBI_FONT8_GLYPHS][8];

/* The test pattern's geometry (design: a box over the dimmed game; tests/ppsspp/run.py checks these pixels). */
#define RUBI_TP_BOX_X 24
#define RUBI_TP_BOX_Y 64
#define RUBI_TP_BOX_W 432
#define RUBI_TP_BOX_H 144
#define RUBI_TP_BORDER 2
#define RUBI_TP_TEXT_X 40
#define RUBI_TP_TEXT_Y 80
#define RUBI_TP_LINE_H 16
#define RUBI_TP_LINES 7

/* A pixel of the format: white (every bit set) and dimmed (each channel halved, alpha kept). */
uint32_t rubi_px_white(int format);
uint32_t rubi_px_dim(uint32_t px, int format);
uint32_t rubi_px_get(const RubiFb *fb, int x, int y);
void rubi_px_set(const RubiFb *fb, int x, int y, uint32_t px);
/* Rows y0..y1-1 of dst become the dimmed rows of src (same size and format). Drawn row by row, so the caller can
 * check its abort flag between bands. */
void rubi_tp_dim_rows(const RubiFb *dst, const RubiFb *src, int y0, int y1);
/* The box and the text over what is there: up to RUBI_TP_LINES lines, the first at twice the size. */
void rubi_tp_box_text(const RubiFb *dst, const char *const *lines, int n);
/* One glyph at (x, y), scale 1 or 2, in white; characters outside 32-126 are drawn as '?'. */
void rubi_tp_char(const RubiFb *dst, int x, int y, int scale, int ch);
/* rows from src to dst unchanged (the restore at close) */
void rubi_tp_copy_rows(const RubiFb *dst, const RubiFb *src, int y0, int y1);
#endif
