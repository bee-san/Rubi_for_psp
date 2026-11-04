/* The overlay's input (docs/design.md §7, docs/overlay.md): Rubi for Vita's cursor model over the text, the d-pad's and
 * the nub's rules, the definition's scroll, the buttons, and the box drawer for □'s region and Cancel's read-once box.
 * Platform-neutral: one call a frame with the buttons held and the clock, no allocation, no PSP call.
 *
 * Rubi for Vita's code is used unchanged: core/text_rows.c moves the cursor (vjo_text_row_key: Left/Right a word or a
 * character in reading order across rows, Up/Down a row keeping the column) over the layout's rows
 * (rubi_text_position), and core/stick_cursor.h paces the nub (a step at the push, the next after 1/6 s, then each
 * 12.5 ms sooner down to 20 a second; the word is looked up once the cursor rests stick_lookup_ms). The d-pad repeats
 * as Rubi's overlay does (shell/overlay.cpp frame_body): after 0.35 s, Left/Right every 100 ms (10 a second) and
 * Up/Down every 150 ms; only a fresh single arrow arms it, and a repeat never goes round a one-row text's ends.
 *
 * The PSP's own rules: L or R alone scrolls the definition a line (repeating as the arrows); the toggle (L + R by
 * default) closes only when all its buttons are pressed from released within 300 ms of each other (design §7,
 * ADR-0008), so a trigger held to scroll does not close; △
 * and □ act on release when let go within 1 s (△ cycles the text's source, □ opens the box drawer), and at 1 s when
 * held (△ reads the whole screen once, □ makes the region the full screen); Enter (the system's confirm button) saves
 * a card with mining on; Cancel opens the box drawer to read a box once. Buttons held when the overlay opens do
 * nothing until they are let go.
 *
 * The box drawer (Rubi for Vita's region selector, docs/guide.md "Drawing the region", without touch): a cursor in the
 * screen's middle; the d-pad moves it a pixel a press and, held, after 0.3 s at 30 px/s for 0.5 s, then 400 px/s (so
 * that crossing the 480 px screen takes about 2 s [target, design §7]); the nub moves it faster (beyond its dead zone,
 * 15 px/s growing with the square of the push to 300 px/s, doubling over 0.6 s held); Enter sets the first corner, then
 * the box; a box under RUBI_BOX_MIN either way is refused (its size shown in red) and the drawer stays; Cancel takes
 * the corner back, or with none leaves; holding □ for 1 s makes the region the full screen. */
#ifndef RUBI_NAV_H
#define RUBI_NAV_H
#include <stddef.h>
#include <stdint.h>
#include "../include/rubi_fb.h"
#include "text_rows.h"    /* Rubi for Vita core/text_rows.h */
#include "stick_cursor.h" /* Rubi for Vita core/stick_cursor.h */

/* The PSP's buttons (pspctrl.h PSP_CTRL_*). */
#define RUBI_BTN_SELECT 0x0001u
#define RUBI_BTN_START 0x0008u
#define RUBI_BTN_UP 0x0010u
#define RUBI_BTN_RIGHT 0x0020u
#define RUBI_BTN_DOWN 0x0040u
#define RUBI_BTN_LEFT 0x0080u
#define RUBI_BTN_L 0x0100u
#define RUBI_BTN_R 0x0200u
#define RUBI_BTN_TRIANGLE 0x1000u
#define RUBI_BTN_CIRCLE 0x2000u
#define RUBI_BTN_CROSS 0x4000u
#define RUBI_BTN_SQUARE 0x8000u
#define RUBI_BTN_ARROWS (RUBI_BTN_UP | RUBI_BTN_RIGHT | RUBI_BTN_DOWN | RUBI_BTN_LEFT)

#define RUBI_NAV_REPEAT_FIRST_US 350000u /* Rubi's overlay: the first repeat */
#define RUBI_NAV_REPEAT_LR_US 100000u    /* then Left/Right (and the scroll) every 100 ms */
#define RUBI_NAV_REPEAT_UD_US 150000u    /* and Up/Down every 150 ms */
#define RUBI_NAV_CHORD_US 300000u        /* L + R within this of each other closes (Rubi's COMBO_DELAY_US) */
#define RUBI_NAV_HOLD_US 1000000u        /* △ and □ held this long act as a hold (Rubi's CLEAR_HOLD_US) */

#define RUBI_BOX_W 480
#define RUBI_BOX_H 272
#define RUBI_BOX_MIN 16 /* Rubi's 32 x 32 of 960 x 544 */

/* The frame's input. */
typedef struct {
    uint32_t buttons; /* held now: RUBI_BTN_* */
    uint8_t lx, ly;   /* the nub, 0..255, 128 at rest */
    uint64_t now_us;  /* a monotonic clock */
} RubiInput;

typedef struct {
    int enter_circle;         /* the system's confirm button is ○ (Japanese consoles); else × */
    int highlight_word;       /* config highlight_mode: word (1) or character (0) */
    int japanese_only;        /* config japanese_only_selection */
    int mining;               /* config anki_mining: Enter saves a card */
    uint32_t stick_lookup_ms; /* config stick_lookup_ms (200) */
    int dead_zone;            /* [psp] stick_dead_zone (32): the nub moves nothing within it */
    uint32_t toggle;          /* config toggle_button's buttons (0: L + R); all of them pressed from released within
                               * RUBI_NAV_CHORD_US of each other close the overlay */
} RubiNavConfig;

/* What a frame did (bits of RubiNavResult.actions). */
enum {
    RUBI_ACT_MOVED = 1u << 0,        /* the cursor moved (RubiNavResult.cursor) */
    RUBI_ACT_LOOKUP = 1u << 1,       /* look the word at the cursor up now */
    RUBI_ACT_EARLIER = 1u << 2,      /* Up past the top row: this game's line before */
    RUBI_ACT_LATER = 1u << 3,        /* Down past an earlier line's last row: the line after */
    RUBI_ACT_SCROLL = 1u << 4,       /* scroll the definition by RubiNavResult.scroll lines */
    RUBI_ACT_CARD = 1u << 5,         /* Enter with mining on: save the shown word */
    RUBI_ACT_SOURCE = 1u << 6,       /* △ let go within 1 s: the text's source, then the next */
    RUBI_ACT_WHOLE_SCREEN = 1u << 7, /* △ held 1 s: read the whole screen once */
    RUBI_ACT_REGION = 1u << 8,       /* □ let go within 1 s: the box drawer opened for the dialogue region */
    RUBI_ACT_FULL_SCREEN = 1u << 9,  /* □ held 1 s: the full screen is the region (the drawer, if open, closed) */
    RUBI_ACT_BOX_ONCE = 1u << 10,    /* Cancel: the box drawer opened for a box read once */
    RUBI_ACT_CLOSE = 1u << 11,       /* L + R pressed together from released: close the overlay */
    RUBI_ACT_BOX_SAVE = 1u << 12,    /* the region was drawn: save RubiNavResult.box (the drawer closed) */
    RUBI_ACT_BOX_READ = 1u << 13,    /* the read-once box was drawn: read RubiNavResult.box (the drawer closed) */
    RUBI_ACT_BOX_LEAVE = 1u << 14,   /* Cancel with no corner: the drawer closed, nothing drawn */
    RUBI_ACT_BOX_CHANGED = 1u << 15  /* the drawer's cursor, corner or refusal changed: redraw it */
};

typedef struct {
    unsigned actions;
    size_t cursor; /* the cursor's byte after the frame */
    int scroll;    /* lines, with RUBI_ACT_SCROLL (negative: up) */
    RubiRect box;  /* with RUBI_ACT_BOX_SAVE / RUBI_ACT_BOX_READ: screen pixels, both corners inside */
} RubiNavResult;

/* The box drawer. */
enum { RUBI_BOX_NONE, RUBI_BOX_CORNER, RUBI_BOX_BACK, RUBI_BOX_SMALL, RUBI_BOX_DONE, RUBI_BOX_LEAVE };
typedef struct {
    int once;                 /* Cancel's box (read once), else □'s region */
    int32_t x, y;             /* the cursor, 1/256 px */
    int ax, ay, anchored;     /* the first corner */
    int refused_w, refused_h; /* the size Enter last refused (red until the box changes); 0: none */
    uint64_t last_us;
    uint32_t stick_us, pad_on, pad_us[4], pad_steps[4];
} RubiBoxDraw;

void rubi_box_begin(RubiBoxDraw *b, int once, uint64_t now_us);
/* One frame: the d-pad and the nub, then Cancel, then Enter. Returns RUBI_BOX_*; *box for DONE. */
int rubi_box_update(RubiBoxDraw *b, uint32_t held, uint32_t pressed, uint32_t enter, uint32_t cancel, uint8_t lx,
                    uint8_t ly, int dead_zone, uint64_t now_us, RubiRect *box);
void rubi_box_cursor(const RubiBoxDraw *b, int *x, int *y);
/* The box from the corner to the cursor, both inside it; 0 without a corner. */
int rubi_box_rect(const RubiBoxDraw *b, RubiRect *r);
/* Whether the shown size is the one Enter refused (drawn in red). */
int rubi_box_refused(const RubiBoxDraw *b);

typedef struct {
    RubiNavConfig cfg;
    uint32_t prev, ignore;      /* buttons held last frame (those that count), held since the open */
    uint64_t arrow_repeat_us;   /* when a held arrow next repeats; 0: none armed */
    uint64_t scroll_repeat_us;  /* the same for a held L or R */
    uint64_t pressed_us[16];    /* when each of the toggle's buttons (bits 0-15) was last pressed from released */
    uint64_t tri_us, sq_us;     /* when △ and □ were pressed; */
    int tri_armed, sq_armed;    /* ... and their press not used yet */
    VjoRowNav rows;             /* Rubi's Right history, Up/Down column, counts */
    VjoStickCursor stick;       /* Rubi's nub pacing and deferred lookup */
    size_t cursor;
    int in_history;             /* an earlier line is shown: Down past its last row asks for the line after */
    int boxing;                 /* the box drawer is open */
    RubiBoxDraw box;
} RubiNav;

/* A new open: the buttons held now count only once let go. */
void rubi_nav_begin(RubiNav *n, const RubiNavConfig *cfg, uint32_t held, uint64_t now_us);
/* New text (a new page, an earlier line, a read box): the cursor at `cursor` (Rubi's: the first selectable character
 * at or after it, or the last before it), Rubi's history and column forgotten, a nub still pushed moving nothing until
 * let go. */
void rubi_nav_text(RubiNav *n, const char *text, size_t len, size_t cursor, int in_history);
/* One frame. text/len: the shown text (the layout's laid-out prefix); rows: its layout for Rubi's row moves (NULL:
 * not laid out); matched_end: the end of the word the dictionary matched at the cursor (0: none, or a lookup not back
 * yet), so Right skips it in Whole word mode. */
void rubi_nav_frame(RubiNav *n, const RubiInput *in, const char *text, size_t len, const VjoTextRows *rows,
                    size_t matched_end, RubiNavResult *out);
#endif
