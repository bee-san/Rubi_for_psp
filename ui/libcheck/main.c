/* rubi_ui_libs.prx: the overlay's libraries alone (ui/overlay.mk), linked as rubi_ui.prx links them, for the gate's psp
 * lane: they build with psp-gcc -Os -Werror against the kernel's libc (no newlib), and their sizes, stack frames and
 * the deepest chain from a draw and a navigation frame are checked (tools/check_psp.py). Never installed: its
 * module_start runs the libraries once on a 4 x 4 framebuffer of its own and asks to be unloaded. */
#include <pspkernel.h>
#include <string.h>
#include "../screens.h"

PSP_MODULE_INFO("rubi_ui_libs", PSP_MODULE_KERNEL, 0, 1);
const unsigned int module_start_thread_parameter[4] __attribute__((used)) = {3, 0x30, 32 * 1024, 0};

static RubiScreen screen;
static RubiNav nav;
static uint32_t pixels[4 * 4];
static uint8_t band[4 * 16 * 4];

int module_start(SceSize args, void *argp)
{
    RubiFb fb = {pixels, 4, 4, 4, RUBI_PIX_8888};
    RubiNavConfig cfg = {1, 1, 1, 1, 200, 32, 0};
    RubiInput in = {RUBI_BTN_RIGHT, 128, 128, 1000};
    RubiNavResult r;
    VjoTextRows rows;
    RubiFont font;
    char line[RUBI_LINE_MAX];
    RubiMsgArgs a = {"P9", 1800, 2754, "rubi_ja16.rfnt", NULL};
    rubi_font_load(&font, argp, args); /* argp is never a font: this rejects it, through every check */
    rubi_screen_init(&screen, NULL, NULL, 16);
    rubi_screen_footer(&screen, 1, 1, 1, NULL);
    rubi_screen_text(&screen, "\xE3\x81\x82", 3, NULL, NULL);
    rubi_message_text(RUBI_MSG_OPEN_NO_MEMORY, &a, line, sizeof(line));
    rubi_screen_status(&screen, RUBI_STATUS_TEXT, line, 1);
    rubi_screen_draw(&screen, &fb, NULL);
    rubi_screen_rows(&screen, &rows);
    rubi_nav_begin(&nav, &cfg, 0, 0);
    rubi_nav_frame(&nav, &in, "\xE3\x81\x82", 3, &rows, 0, &r);
    rubi_band_show(&fb, band, sizeof(band), line);
    rubi_band_restore(&fb, band, sizeof(band));
    return 1; /* SCE_KERNEL_NO_RESIDENT: unloaded at once */
}

int module_stop(SceSize args, void *argp)
{
    return 0;
}
