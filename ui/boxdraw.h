/* The box drawer (design §7: □'s dialogue region and Cancel's box read once), written for the PSP from the design's
 * rules: the PSP has no touch screen, so the box is drawn with a cursor. Platform-neutral: one call a frame, no
 * allocation, no PSP call. (Rubi for Vita's region selector, core/region_select.c, is the Vita's: 960 x 544, touch,
 * other speeds; this one is not derived from it.)
 *
 * The cursor starts in the screen's middle. An arrow moves it one pixel when pressed; held, it starts moving on its
 * own after RUBI_BOX_DELAY_MS at RUBI_BOX_START px/s and gains RUBI_BOX_GAIN px/s every second up to RUBI_BOX_TOP
 * px/s, so a held arrow crosses the 480 px screen in about 1.9 s (design §7's target: about 2 s). Each axis takes one
 * arrow (Left with Right held too moves neither); an arrow held from before the drawer opened moves nothing until it
 * is pressed again. The nub moves the cursor beyond its dead zone at a speed that rises with the push: RUBI_BOX_NUB_LOW
 * px/s just past the dead zone, RUBI_BOX_NUB_MID at half the push, RUBI_BOX_NUB_HIGH at a full push (about 1 s across
 * the screen). Time is the clock's, each frame counting at most RUBI_BOX_FRAME_MAX_US, so a stalled frame never makes
 * the cursor jump.
 *
 * Enter sets the first corner at the cursor, then the box from that corner to the cursor (both pixels inside it); a
 * box under RUBI_BOX_MIN either way is refused (the size Enter refused stays recorded, drawn in red, until the box
 * changes) and the drawer stays. Cancel takes the corner back, or, with none, leaves. Enter and Cancel act on what
 * the user saw: before the frame's movement. */
#ifndef RUBI_UI_BOXDRAW_H
#define RUBI_UI_BOXDRAW_H
#include <stdint.h>
#include "../include/rubi_fb.h"

#define RUBI_BOX_W 480
#define RUBI_BOX_H 272
#define RUBI_BOX_MIN 16              /* design §7: Rubi's 32 x 32 of 960 x 544, at the PSP's size */
#define RUBI_BOX_DELAY_MS 250u       /* a held arrow starts moving on its own after this */
#define RUBI_BOX_START 15u           /* px/s, then */
#define RUBI_BOX_GAIN 400u           /* px/s gained each second held */
#define RUBI_BOX_TOP 400u            /* px/s at most */
#define RUBI_BOX_NUB_LOW 20u         /* px/s just past the nub's dead zone */
#define RUBI_BOX_NUB_MID 120u        /* at half the push */
#define RUBI_BOX_NUB_HIGH 480u       /* at a full push */
#define RUBI_BOX_FRAME_MAX_US 40000u /* a frame counts at most this */

/* What a frame did. */
enum {
    RUBI_BOX_NONE = 0, /* at most the cursor moved */
    RUBI_BOX_CORNER,   /* Enter set the first corner */
    RUBI_BOX_BACK,     /* Cancel took the corner back */
    RUBI_BOX_SMALL,    /* Enter with a box under RUBI_BOX_MIN either way: refused */
    RUBI_BOX_DONE,     /* Enter: the box is drawn (rubi_box_update's *box) */
    RUBI_BOX_LEAVE     /* Cancel with no corner: leave, nothing drawn */
};

/* One axis's arrow. */
typedef struct {
    int8_t dir;       /* -1, 1: the arrow held on this axis; 0 none */
    uint8_t live;     /* pressed while the drawer was open */
    uint32_t held_us; /* how long it has been held, frame by frame */
    uint32_t used;    /* the 1/1000 px of its travel already moved */
    int32_t nub_upx;  /* the nub's movement not yet a whole pixel, 1/1,000,000 px */
} RubiBoxAxis;

typedef struct {
    int once;                 /* Cancel's box (read once), else □'s region */
    int x, y;                 /* the cursor */
    int corner, cx, cy;       /* the first corner, when set */
    int refused_w, refused_h; /* the size Enter refused last; 0: none */
    uint64_t last_us;
    RubiBoxAxis axis[2];      /* across, down */
} RubiBoxDraw;

void rubi_box_begin(RubiBoxDraw *b, int once, uint64_t now_us);
/* One frame: held and pressed (newly, since the last frame) buttons as RUBI_BTN_* (nav.h), the system's enter and
 * cancel buttons, the nub (128 at rest) and its dead zone. Returns RUBI_BOX_*; *box for RUBI_BOX_DONE. */
int rubi_box_update(RubiBoxDraw *b, uint32_t held, uint32_t pressed, uint32_t enter, uint32_t cancel, uint8_t lx,
                    uint8_t ly, int dead_zone, uint64_t now_us, RubiRect *box);
void rubi_box_cursor(const RubiBoxDraw *b, int *x, int *y);
/* The box from the corner to the cursor, both pixels inside it; 0 without a corner. */
int rubi_box_rect(const RubiBoxDraw *b, RubiRect *r);
/* Whether the box shown is the size Enter refused (drawn in red). */
int rubi_box_refused(const RubiBoxDraw *b);
#endif
