/* The self-test input (design §14; RUBI_SELFTEST=1 builds only, never released): selftest.ini in the data directory
 * lists the pad's state from a frame on, one line each, in frame order:
 *
 *     frame=300 buttons=L|R
 *     frame=306 buttons=
 *     hang_ui = block          ; the watchdog tests: RubiUi stops after the open (block: waits without a
 *                              ; heartbeat; loop: spins; stuck: waits and never exits after the release; draw: stops
 *                              ; after the first band of the pattern; close: stops at the close, before the restore)
 *
 * A frame is a vblank since the resident module started (sceDisplayGetVcount), so frames keep counting while the
 * game is frozen. From the first step on, the script stands in for the pad: the controller hooks give its buttons to
 * the game while the overlay is closed, and RubiHost's input gives them to the overlay. Other lines (comments with ;
 * or #, other keys such as start_buttons) are ignored. Platform-neutral and host-tested. */
#ifndef RUBI_SELFTEST_H
#define RUBI_SELFTEST_H
#include <stdint.h>

#define RUBI_SCRIPT_MAX 48

enum { RUBI_HANG_NONE = 0, RUBI_HANG_BLOCK, RUBI_HANG_LOOP, RUBI_HANG_STUCK, RUBI_HANG_DRAW, RUBI_HANG_CLOSE };

typedef struct {
    uint32_t frame;
    uint32_t buttons; /* PSP_CTRL_* bits */
} RubiScriptStep;

typedef struct {
    int n;
    RubiScriptStep step[RUBI_SCRIPT_MAX];
    int hang_ui;   /* RUBI_HANG_* */
    int errors;    /* lines refused (bad name, out of order, too many) */
    int first_bad; /* the first refused line's number (1-based), 0 if none */
} RubiScript;

/* Parses text[0..len) (no NUL needed). Returns the number of steps. */
int rubi_selftest_parse(const char *text, int len, RubiScript *out);
/* The pad's buttons at frame; *active is 0 before the first step and when there is no script. */
uint32_t rubi_selftest_buttons(const RubiScript *s, uint32_t frame, int *active);
/* A button's bit by its name (L, R, START, SELECT, UP, DOWN, LEFT, RIGHT, CROSS, CIRCLE, SQUARE, TRIANGLE, HOME, NOTE),
 * any case; 0 if unknown. */
uint32_t rubi_selftest_button(const char *name, int len);
#endif
