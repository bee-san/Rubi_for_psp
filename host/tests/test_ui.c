/* The UI module's platform-neutral parts: the close rule in the open overlay (ui/chord.c), the test pattern's pixels
 * in the four formats (ui/testpat.c, ui/font8.c), and the clock plan (ui/clock.c). */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "../../ui/chord.h"
#include "../../ui/font8.h"
#include "../../ui/clock.h"

#define MS 1000u
#define L 0x100u
#define R 0x200u

static void test_close_rule(void)
{
    RubiCloseRule c;
    uint32_t t = 5000000u;
    /* the chord is still held as the overlay opens: nothing until both are released and pressed again */
    rubi_close_init(&c, L | R, L | R);
    CHECK(!rubi_close_step(&c, L | R, t) && !rubi_close_step(&c, L | R, t + 100 * MS));
    CHECK(!rubi_close_step(&c, L, t + 200 * MS) && !rubi_close_step(&c, L | R, t + 250 * MS)); /* R fresh, L not */
    CHECK(!rubi_close_step(&c, 0, t + 300 * MS));
    CHECK(!rubi_close_step(&c, R, t + 400 * MS) && rubi_close_step(&c, L | R, t + 650 * MS)); /* 250 ms apart */
    CHECK(!rubi_close_step(&c, L | R, t + 700 * MS)); /* fires once */
    /* L held to scroll, R pressed 400 ms later: no close; nor after more holding */
    rubi_close_init(&c, L | R, 0);
    CHECK(!rubi_close_step(&c, L, t) && !rubi_close_step(&c, L | R, t + 400 * MS));
    CHECK(!rubi_close_step(&c, L | R, t + 2000 * MS));
    /* exactly 300 ms apart closes, 301 does not */
    rubi_close_init(&c, L | R, 0);
    CHECK(!rubi_close_step(&c, L, t) && rubi_close_step(&c, L | R, t + 300 * MS));
    rubi_close_init(&c, L | R, 0);
    CHECK(!rubi_close_step(&c, R, t) && !rubi_close_step(&c, L | R, t + 302 * MS));
    /* a press of R released before L comes is not "both pressed" */
    rubi_close_init(&c, L | R, 0);
    CHECK(!rubi_close_step(&c, R, t) && !rubi_close_step(&c, 0, t + 50 * MS) && !rubi_close_step(&c, L, t + 100 * MS));
    /* other buttons do not matter; a single-button toggle closes on a fresh press */
    rubi_close_init(&c, L | R, 0);
    CHECK(rubi_close_step(&c, L | R | 0x4000u, t));
    rubi_close_init(&c, 0x1u, 0x1u);
    CHECK(!rubi_close_step(&c, 0x1u, t) && !rubi_close_step(&c, 0, t + MS) && rubi_close_step(&c, 0x1u, t + 2 * MS));
    rubi_close_init(&c, 0, 0);
    CHECK(!rubi_close_step(&c, L | R, t));
    /* the 32-bit clock wraps */
    rubi_close_init(&c, L | R, 0);
    CHECK(!rubi_close_step(&c, L, 0xFFFFFFFFu - 100 * MS) && rubi_close_step(&c, L | R, 100 * MS));
}

/* The test pattern: every pixel outside the box's border and text is the backup's, dimmed; the border is white. */
static void test_pattern(int format)
{
    int bpp = rubi_fb_bytes_per_pixel(format), x, y, white_px = 0, bad = 0;
    RubiFb src = {calloc(512 * 272, (size_t)bpp), 480, 272, 512, format};
    RubiFb dst = {calloc(512 * 272, (size_t)bpp), 480, 272, 512, format};
    RubiFb back = {calloc(480 * 272, (size_t)bpp), 480, 272, 480, format};
    const char *lines[] = {"FAKE00001", "Rubi for PSP test pattern", "tier full in P1"};
    uint32_t white = rubi_px_white(format);
    for (y = 0; y < 272; y++)
        for (x = 0; x < 480; x++)
            rubi_px_set(&src, x, y, format == 3 ? 0xFF000000u | (uint32_t)(x * 0x10203u + y * 0x30201u) : (uint32_t)(x * 37 + y * 91));
    /* the backup copy, the pattern from it, then the restore: the frame is exactly the game's again */
    rubi_tp_copy_rows(&back, &src, 0, 272);
    rubi_tp_dim_rows(&dst, &back, 0, 136);
    rubi_tp_dim_rows(&dst, &back, 136, 272);
    rubi_tp_box_text(&dst, lines, 3);
    for (y = 0; y < 272; y++)
        for (x = 0; x < 480; x++) {
            uint32_t got = rubi_px_get(&dst, x, y), want = rubi_px_dim(rubi_px_get(&src, x, y), format);
            int border = x >= RUBI_TP_BOX_X && x < RUBI_TP_BOX_X + RUBI_TP_BOX_W && y >= RUBI_TP_BOX_Y &&
                         y < RUBI_TP_BOX_Y + RUBI_TP_BOX_H &&
                         (x < RUBI_TP_BOX_X + RUBI_TP_BORDER || x >= RUBI_TP_BOX_X + RUBI_TP_BOX_W - RUBI_TP_BORDER ||
                          y < RUBI_TP_BOX_Y + RUBI_TP_BORDER || y >= RUBI_TP_BOX_Y + RUBI_TP_BOX_H - RUBI_TP_BORDER);
            int text = x >= RUBI_TP_TEXT_X && x < RUBI_TP_BOX_X + RUBI_TP_BOX_W - 8 && y >= RUBI_TP_TEXT_Y &&
                       y < RUBI_TP_TEXT_Y + 2 * RUBI_TP_LINE_H + 2 * RUBI_TP_LINE_H;
            if (got == white)
                white_px++;
            if (border)
                bad += got != white;
            else if (!text)
                bad += got != want;
        }
    CHECK(bad == 0);
    CHECK(white_px > 2 * (RUBI_TP_BOX_W + RUBI_TP_BOX_H) * RUBI_TP_BORDER - 16 + 200); /* the border and the text */
    /* the disc ID's first glyph 'F' at twice the size: its top row is white from x+2 to x+12 */
    CHECK(rubi_px_get(&dst, RUBI_TP_TEXT_X + 2, RUBI_TP_TEXT_Y) == white);
    CHECK(rubi_px_get(&dst, RUBI_TP_TEXT_X + 11, RUBI_TP_TEXT_Y + 1) == white);
    CHECK(rubi_px_get(&dst, RUBI_TP_TEXT_X, RUBI_TP_TEXT_Y) != white);
    /* the restore */
    rubi_tp_copy_rows(&dst, &back, 0, 272);
    for (y = 0, bad = 0; y < 272; y++)
        for (x = 0; x < 480; x++)
            bad += rubi_px_get(&dst, x, y) != rubi_px_get(&src, x, y);
    CHECK(bad == 0);
    free(src.pixels);
    free(dst.pixels);
    free(back.pixels);
}

int main(void)
{
    RubiClock game = {222, 111}, t, back;
    int f;
    test_close_rule();
    for (f = 0; f < 4; f++)
        test_pattern(f);
    /* dimming per format: each channel halved, alpha kept */
    CHECK(rubi_px_dim(0xFFFFu, 0) == 0x7BEFu && rubi_px_dim(0xF800u, 0) == 0x7800u);
    CHECK(rubi_px_dim(0xFFFFu, 1) == 0xBDEFu && rubi_px_dim(0x7FFFu, 1) == 0x3DEFu);
    CHECK(rubi_px_dim(0xFFFFu, 2) == 0xF777u && rubi_px_dim(0xFFFFFFFFu, 3) == 0xFF7F7F7Fu);
    CHECK(rubi_px_dim(0x80402010u, 3) == 0x80201008u);
    /* the font: the cells' blank right columns and bottom row, so text never touches */
    for (f = 0; f < RUBI_FONT8_GLYPHS; f++)
        CHECK((rubi_font8[f][7] == 0) && !(rubi_font8[f][0] & 0x83) && !(rubi_font8[f][3] & 0x83));
    CHECK(rubi_font8['A' - 32][0] == 0x38 && rubi_font8[0][3] == 0);
    /* the clock: raised from 222/111 to 333/166 for OCR; never lowered; ocr_clock = game leaves it */
    CHECK(rubi_clock_plan(333, &game, &t) == 1 && t.cpu == 333 && t.bus == 166);
    back = t;
    CHECK(rubi_clock_took(&t, &back));
    back.cpu = 222; /* a CFW clock setting kept the game's */
    CHECK(!rubi_clock_took(&t, &back));
    game.cpu = 333;
    game.bus = 166;
    CHECK(rubi_clock_plan(333, &game, &t) == 0 && t.cpu == 333);
    game.cpu = 0;
    CHECK(rubi_clock_plan(333, &game, &t) == 0);
    game.cpu = 133;
    CHECK(rubi_clock_plan(0, &game, &t) == 0 && t.cpu == 133);
    DONE();
}
