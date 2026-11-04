/* Navigation (ui/nav.c) against Rubi for Vita's documented behaviour (docs/guide.md's controls table and its left-stick
 * section; shell/overlay.cpp's frame), on the layout's rows: Whole word and Character steps, a one-row text going round,
 * Up/Down keeping the column, Up past the top row asking for an earlier line, the d-pad's repeat, the nub's pacing and
 * its deferred lookup, the dead zone, L/R scroll, the L + R close chord, △ and □ on release or held, Enter and Cancel
 * by the system's setting, the box drawer, and buttons held at the open. */
#include "check.h"
#include "ui_fixtures.h"

static RubiFonts fonts;
static RubiTextLayout L;
static RubiNav nav;
static VjoTextRows rows;
static const char *text;
static uint64_t now;
static RubiNavConfig cfg;

static void config(int word, int jp, int mining, int enter_circle, int dead)
{
    cfg.enter_circle = enter_circle;
    cfg.highlight_word = word;
    cfg.japanese_only = jp;
    cfg.mining = mining;
    cfg.stick_lookup_ms = 200;
    cfg.dead_zone = dead;
}

static void open_on(const char *s, size_t cursor, uint32_t held)
{
    text = s;
    rubi_text_layout(&L, &fonts, s, strlen(s), NULL, 0, NULL, NULL);
    rows.position = rubi_text_position;
    rows.ctx = &L;
    rows.lines = (uint32_t)L.n_rows;
    rows.terminal_width = 16.0f;
    now = 1000000;
    rubi_nav_begin(&nav, &cfg, held, now);
    rubi_nav_text(&nav, s, strlen(s), cursor, 0);
}

/* One frame 10 ms after the last with these buttons and the nub; returns the actions. */
static unsigned frame_x(uint32_t buttons, uint8_t lx, uint8_t ly, size_t matched_end, RubiNavResult *out)
{
    RubiInput in;
    RubiNavResult r;
    now += 10000;
    in.buttons = buttons;
    in.lx = lx;
    in.ly = ly;
    in.now_us = now;
    rubi_nav_frame(&nav, &in, text, strlen(text), &rows, matched_end, out ? out : &r);
    return out ? out->actions : r.actions;
}

static unsigned frame(uint32_t buttons)
{
    return frame_x(buttons, 128, 128, 0, NULL);
}

/* A press and a release of one button: the actions of both frames. */
static unsigned tap(uint32_t b)
{
    return frame(b) | frame(0);
}

static size_t at(const char *s, const char *needle)
{
    return (size_t)(strstr(s, needle) - s);
}

static void whole_word_and_character(void)
{
    /* guide.md: on 昨日すき焼きを食べました, from 食べました the d-pad's Right goes past the whole word (here the
     * text's end: a one-row text goes round to its first), the stick's right goes to べ */
    static const char s[] = "昨日すき焼きを食べました";
    RubiNavResult r;
    config(1, 1, 1, 1, 32);
    open_on(s, at(s, "食"), 0);
    frame_x(RUBI_BTN_RIGHT, 128, 128, strlen(s), &r);
    CHECK(r.cursor == 0 && (r.actions & RUBI_ACT_MOVED) && (r.actions & RUBI_ACT_LOOKUP));
    frame(0);
    frame_x(RUBI_BTN_LEFT, 128, 128, 0, &r); /* Left retraces that Right (the wrap too) */
    CHECK(r.cursor == at(s, "食"));
    frame(0);
    frame_x(0, 255, 128, 0, &r); /* the nub's right: a character, whatever word is shown; no lookup yet */
    CHECK(r.cursor == at(s, "べ") && (r.actions & RUBI_ACT_MOVED) && !(r.actions & RUBI_ACT_LOOKUP));
    /* Character mode: Right a character */
    config(0, 1, 1, 1, 32);
    open_on(s, at(s, "食"), 0);
    frame_x(RUBI_BTN_RIGHT, 128, 128, strlen(s), &r);
    CHECK(r.cursor == at(s, "べ"));
    /* Japanese only: punctuation is passed over */
    config(0, 1, 1, 1, 32);
    open_on("あ、い", 0, 0);
    frame_x(RUBI_BTN_RIGHT, 128, 128, 0, &r);
    CHECK(r.cursor == strlen("あ、"));
    config(0, 0, 1, 1, 32);
    open_on("あ、い", 0, 0);
    frame_x(RUBI_BTN_RIGHT, 128, 128, 0, &r);
    CHECK(r.cursor == strlen("あ"));
}

static void rows_and_columns(void)
{
    char s[40 * 3 + 1] = "";
    RubiNavResult r;
    for (int i = 0; i < 40; i++)
        strcat(s, i % 2 ? "い" : "あ"); /* 29 on the first row, 11 on the second */
    config(0, 1, 1, 1, 32);
    open_on(s, 2 * 3, 0);
    CHECK(L.n_rows == 2);
    frame_x(RUBI_BTN_DOWN, 128, 128, 0, &r);
    CHECK(r.cursor == (29 + 2) * 3); /* the same column */
    frame(0);
    frame_x(RUBI_BTN_UP, 128, 128, 0, &r);
    CHECK(r.cursor == 2 * 3 && !(r.actions & RUBI_ACT_EARLIER));
    frame(0);
    /* Up on the top row: this game's earlier line (guide.md, line history); the nub's up asks for nothing (Rubi's
     * overlay: the d-pad's only) */
    CHECK(frame(RUBI_BTN_UP) & RUBI_ACT_EARLIER);
    frame(0);
    for (int i = 0; i < 30; i++)
        CHECK(!(frame_x(0, 128, 0, 0, NULL) & (RUBI_ACT_EARLIER | RUBI_ACT_MOVED)));
    frame(0);
    /* Down on the current text's last row asks for nothing; on an earlier line's, for the line after */
    rubi_nav_text(&nav, s, strlen(s), 35 * 3, 0);
    CHECK(!(frame(RUBI_BTN_DOWN) & (RUBI_ACT_LATER | RUBI_ACT_MOVED)));
    frame(0);
    rubi_nav_text(&nav, s, strlen(s), 35 * 3, 1);
    CHECK(frame(RUBI_BTN_DOWN) & RUBI_ACT_LATER);
    frame(0);
    /* a column past the short row's end lands on its last, and repeated Up/Down keep the first column */
    rubi_nav_text(&nav, s, strlen(s), 20 * 3, 0);
    frame_x(RUBI_BTN_DOWN, 128, 128, 0, &r);
    CHECK(r.cursor == 39 * 3);
    frame(0);
    frame_x(RUBI_BTN_UP, 128, 128, 0, &r);
    CHECK(r.cursor == 20 * 3);
    frame(0);
    /* Right from a row's last goes to the next row's first; at the text's last it stays (two rows: no wrap) */
    rubi_nav_text(&nav, s, strlen(s), 28 * 3, 0);
    frame_x(RUBI_BTN_RIGHT, 128, 128, 0, &r);
    CHECK(r.cursor == 29 * 3);
    frame(0);
    rubi_nav_text(&nav, s, strlen(s), 39 * 3, 0);
    CHECK(!(frame(RUBI_BTN_RIGHT) & RUBI_ACT_MOVED));
    frame(0);
}

static void dpad_repeat(void)
{
    char s[60 * 3 + 1] = "";
    int moves = 0;
    RubiNavResult r;
    for (int i = 0; i < 60; i++)
        strcat(s, "あ");
    config(0, 1, 1, 1, 32);
    open_on(s, 0, 0);
    /* Right held for 1 s at 100 Hz: at the press, at 0.35 s, then every 100 ms */
    for (int i = 0; i < 100; i++)
        moves += (frame_x(RUBI_BTN_RIGHT, 128, 128, 0, &r) & RUBI_ACT_MOVED) != 0;
    CHECK(moves == 8);
    frame(0);
    /* the first repeat comes at 0.35 s after the press, not before: frames 10 ms apart, the press at frame 0 */
    open_on(s, 0, 0);
    moves = 0;
    for (int i = 0; i <= 34; i++) /* 0 .. 340 ms */
        moves += (frame(RUBI_BTN_RIGHT) & RUBI_ACT_MOVED) != 0;
    CHECK(moves == 1);
    CHECK(frame(RUBI_BTN_RIGHT) & RUBI_ACT_MOVED); /* 350 ms */
    frame(0);
    /* Up/Down repeat every 150 ms: 9 rows of a held Down are not there, so count on a long text's rows */
    {
        char t[29 * 3 * 8 + 1] = "";
        for (int i = 0; i < 29 * 8; i++)
            strcat(t, "あ");
        open_on(t, 0, 0);
        moves = 0;
        for (int i = 0; i < 100; i++)
            moves += (frame(RUBI_BTN_DOWN) & RUBI_ACT_MOVED) != 0;
        CHECK(moves == 6); /* 0, 0.35, 0.50, 0.65, 0.80, 0.95 s */
        frame(0);
    }
    /* two arrows held: no repeat */
    open_on(s, 30 * 3, 0);
    moves = 0;
    for (int i = 0; i < 100; i++)
        moves += (frame(RUBI_BTN_RIGHT | RUBI_BTN_DOWN) & RUBI_ACT_MOVED) != 0;
    CHECK(moves <= 1);
    frame(0);
    /* a held Right stops at a one-row text's end: only a fresh press goes round */
    open_on("あいう", 0, 0);
    for (int i = 0; i < 200; i++)
        frame_x(RUBI_BTN_RIGHT, 128, 128, 0, &r);
    CHECK(r.cursor == 6);
    frame(0);
    frame_x(RUBI_BTN_RIGHT, 128, 128, 0, &r);
    CHECK(r.cursor == 0);
    frame(0);
}

static void nub_pacing_and_lookup(void)
{
    char s[200 * 3 + 1] = "";
    int steps1 = 0, steps2 = 0, lookups = 0;
    unsigned a;
    for (int i = 0; i < 200; i++)
        strcat(s, "あ");
    config(1, 1, 1, 1, 32);
    open_on(s, 0, 0);
    frame(0); /* new text latches a pushed nub until it rests (Rubi's vjo_stick_cursor_new_text) */
    /* held right: a step at the push, the next after 1/6 s, then sooner, 13 in the first second and 20 a second
     * after (guide.md; core/stick_cursor.h) */
    for (int i = 0; i < 100; i++)
        steps1 += (frame_x(0, 255, 128, 0, NULL) & RUBI_ACT_MOVED) != 0;
    for (int i = 0; i < 100; i++)
        steps2 += (frame_x(0, 255, 128, 0, NULL) & RUBI_ACT_MOVED) != 0;
    CHECK(steps1 >= 12 && steps1 <= 14);
    CHECK(steps2 >= 19 && steps2 <= 21);
    /* nothing is looked up while it moves; once let go and rested 200 ms, once */
    for (int i = 0; i < 40; i++) {
        a = frame(0);
        lookups += (a & RUBI_ACT_LOOKUP) != 0;
        if (i < 18)
            CHECK(!(a & RUBI_ACT_LOOKUP));
    }
    CHECK(lookups == 1);
    /* inside the threshold the nub moves nothing; a d-pad press takes the frame and drops a due lookup */
    CHECK(!(frame_x(0, 128 + 60, 128, 0, NULL) & RUBI_ACT_MOVED));
    frame(0);
    frame_x(0, 255, 128, 0, NULL);
    CHECK(frame_x(RUBI_BTN_RIGHT, 128, 128, 0, NULL) & RUBI_ACT_LOOKUP);
    lookups = 0;
    for (int i = 0; i < 40; i++)
        lookups += (frame(0) & RUBI_ACT_LOOKUP) != 0;
    CHECK(lookups == 0);
    /* a nub pushed as the overlay opens moves nothing until let go */
    open_on(s, 0, 0);
    nav.stick.latched = 1;
    CHECK(!(frame_x(0, 255, 128, 0, NULL) & RUBI_ACT_MOVED));
    frame(0);
    CHECK(frame_x(0, 255, 128, 0, NULL) & RUBI_ACT_MOVED);
    frame(0);
    /* a dead zone wider than the threshold (a drifting nub): a 70 push reads as rest */
    config(1, 1, 1, 1, 80);
    open_on(s, 0, 0);
    frame(0);
    CHECK(!(frame_x(0, 128 + 70, 128, 0, NULL) & RUBI_ACT_MOVED));
    CHECK(frame_x(0, 255, 128, 0, NULL) & RUBI_ACT_MOVED);
}

static void scroll_and_close(void)
{
    RubiNavResult r;
    int lines = 0;
    config(1, 1, 1, 1, 32);
    open_on("あいう", 0, 0);
    frame_x(RUBI_BTN_L, 128, 128, 0, &r);
    CHECK((r.actions & RUBI_ACT_SCROLL) && r.scroll == -1 && !(r.actions & RUBI_ACT_CLOSE));
    for (int i = 0; i < 99; i++) { /* held: after 0.35 s, every 100 ms */
        frame_x(RUBI_BTN_L, 128, 128, 0, &r);
        lines += r.scroll;
    }
    CHECK(lines == -7);
    frame(0);
    frame_x(RUBI_BTN_R, 128, 128, 0, &r);
    CHECK(r.scroll == 1);
    frame(0);
    /* L + R in one frame, or the second within 300 ms of the first: close */
    CHECK(frame(RUBI_BTN_L | RUBI_BTN_R) & RUBI_ACT_CLOSE);
    frame(0);
    frame(RUBI_BTN_L);
    for (int i = 0; i < 20; i++)
        frame(RUBI_BTN_L);
    CHECK(frame(RUBI_BTN_L | RUBI_BTN_R) & RUBI_ACT_CLOSE); /* 220 ms after L */
    frame(0);
    /* a trigger held to scroll, the other one later: no close, and no scroll while both are held */
    frame(RUBI_BTN_R);
    for (int i = 0; i < 40; i++)
        frame(RUBI_BTN_R);
    frame_x(RUBI_BTN_L | RUBI_BTN_R, 128, 128, 0, &r);
    CHECK(!(r.actions & RUBI_ACT_CLOSE) && !(r.actions & RUBI_ACT_SCROLL));
    frame(0);
    /* both held as the overlay opens (its own chord): nothing until let go, then a fresh chord closes */
    open_on("あいう", 0, RUBI_BTN_L | RUBI_BTN_R);
    for (int i = 0; i < 10; i++)
        CHECK(frame(RUBI_BTN_L | RUBI_BTN_R) == 0);
    CHECK(frame(RUBI_BTN_L) == 0); /* R let go; L still the open's */
    CHECK(!(frame(RUBI_BTN_L | RUBI_BTN_R) & RUBI_ACT_CLOSE));
    frame(0);
    CHECK(frame(RUBI_BTN_L | RUBI_BTN_R) & RUBI_ACT_CLOSE);
    frame(0);
    /* another toggle_button value (select): its fresh press closes, and L and R only scroll */
    cfg.toggle = RUBI_BTN_SELECT;
    open_on("あいう", 0, RUBI_BTN_SELECT);
    CHECK(frame(RUBI_BTN_SELECT) == 0);
    CHECK(!(frame(RUBI_BTN_L | RUBI_BTN_R) & RUBI_ACT_CLOSE));
    frame(0);
    CHECK(frame(RUBI_BTN_SELECT) & RUBI_ACT_CLOSE);
    cfg.toggle = 0;
}

static void buttons_on_release_or_held(void)
{
    unsigned a = 0;
    config(1, 1, 1, 1, 32);
    open_on("あいう", 0, 0);
    /* △: nothing at the press, the source at the release */
    CHECK(frame(RUBI_BTN_TRIANGLE) == 0);
    for (int i = 0; i < 30; i++)
        CHECK(frame(RUBI_BTN_TRIANGLE) == 0);
    CHECK(frame(0) == RUBI_ACT_SOURCE);
    /* held 1 s: the whole screen once, at the second, and nothing at the release */
    for (int i = 0; i < 120; i++)
        a |= frame(RUBI_BTN_TRIANGLE);
    CHECK(a == RUBI_ACT_WHOLE_SCREEN);
    CHECK(frame(0) == 0);
    /* □: the region drawer at the release; held, the full screen */
    a = 0;
    for (int i = 0; i < 120; i++)
        a |= frame(RUBI_BTN_SQUARE);
    CHECK(a == RUBI_ACT_FULL_SCREEN && !nav.boxing);
    frame(0);
    CHECK(tap(RUBI_BTN_SQUARE) & RUBI_ACT_REGION);
    CHECK(nav.boxing && !nav.box.once);
    tap(RUBI_BTN_CROSS); /* Cancel (○ confirms): back */
    CHECK(!nav.boxing);
    /* Enter: a card with mining on, by the system's setting */
    CHECK(tap(RUBI_BTN_CIRCLE) & RUBI_ACT_CARD);
    config(1, 1, 0, 1, 32);
    open_on("あいう", 0, 0);
    CHECK(!(tap(RUBI_BTN_CIRCLE) & RUBI_ACT_CARD));
    config(1, 1, 1, 0, 32); /* × confirms, ○ cancels */
    open_on("あいう", 0, 0);
    CHECK(tap(RUBI_BTN_CROSS) & RUBI_ACT_CARD);
    CHECK(tap(RUBI_BTN_CIRCLE) & RUBI_ACT_BOX_ONCE);
    CHECK(nav.boxing && nav.box.once);
}

static void box_drawer(void)
{
    RubiNavResult r;
    int x, y, frames;
    config(1, 1, 1, 1, 32);
    open_on("あいう", 0, 0);
    tap(RUBI_BTN_CROSS); /* Cancel: the read-once box */
    CHECK(nav.boxing);
    rubi_box_cursor(&nav.box, &x, &y);
    CHECK(x == 240 && y == 136);
    /* a pixel a press */
    CHECK(tap(RUBI_BTN_RIGHT) & RUBI_ACT_BOX_CHANGED);
    tap(RUBI_BTN_RIGHT);
    tap(RUBI_BTN_DOWN);
    rubi_box_cursor(&nav.box, &x, &y);
    CHECK(x == 242 && y == 137);
    /* Enter: the first corner; a box under 16 x 16 refused, shown as refused, the drawer stays */
    tap(RUBI_BTN_CIRCLE);
    CHECK(nav.box.corner);
    for (int i = 0; i < 10; i++)
        tap(RUBI_BTN_RIGHT);
    frame_x(RUBI_BTN_CIRCLE, 128, 128, 0, &r);
    CHECK(nav.boxing && !(r.actions & RUBI_ACT_BOX_READ) && rubi_box_refused(&nav.box));
    frame(0);
    tap(RUBI_BTN_RIGHT); /* the size changed: no longer the refused one */
    CHECK(!rubi_box_refused(&nav.box));
    /* the minimum each way: 15 x 20 and 20 x 15 refused, 16 x 16 drawn (rubi_box_update on its own) */
    {
        RubiBoxDraw b;
        RubiRect got;
        static const struct {
            int w, h, ok;
        } sizes[] = {{15, 20, 0}, {20, 15, 0}, {15, 15, 0}, {16, 16, 1}, {16, 40, 1}, {1, 1, 0}};
        for (unsigned k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
            uint64_t t = 0;
            rubi_box_begin(&b, 1, t);
            rubi_box_update(&b, RUBI_BTN_CIRCLE, RUBI_BTN_CIRCLE, RUBI_BTN_CIRCLE, RUBI_BTN_CROSS, 128, 128, 32, t += 1000,
                            &got);
            for (int i = 1; i < sizes[k].w; i++) {
                rubi_box_update(&b, RUBI_BTN_RIGHT, RUBI_BTN_RIGHT, RUBI_BTN_CIRCLE, RUBI_BTN_CROSS, 128, 128, 32,
                                t += 1000, &got);
                rubi_box_update(&b, 0, 0, RUBI_BTN_CIRCLE, RUBI_BTN_CROSS, 128, 128, 32, t += 1000, &got);
            }
            for (int i = 1; i < sizes[k].h; i++) {
                rubi_box_update(&b, RUBI_BTN_DOWN, RUBI_BTN_DOWN, RUBI_BTN_CIRCLE, RUBI_BTN_CROSS, 128, 128, 32,
                                t += 1000, &got);
                rubi_box_update(&b, 0, 0, RUBI_BTN_CIRCLE, RUBI_BTN_CROSS, 128, 128, 32, t += 1000, &got);
            }
            CHECK(rubi_box_update(&b, RUBI_BTN_CIRCLE, RUBI_BTN_CIRCLE, RUBI_BTN_CIRCLE, RUBI_BTN_CROSS, 128, 128, 32,
                                  t += 1000, &got) == (sizes[k].ok ? RUBI_BOX_DONE : RUBI_BOX_SMALL));
            CHECK(!sizes[k].ok || (got.w == sizes[k].w && got.h == sizes[k].h && got.x == 240 && got.y == 136));
            CHECK(sizes[k].ok || rubi_box_refused(&b));
        }
    }
    /* Cancel takes the corner back; again, leaves */
    tap(RUBI_BTN_CROSS);
    CHECK(nav.boxing && !nav.box.corner);
    CHECK(tap(RUBI_BTN_CROSS) & RUBI_ACT_BOX_LEAVE);
    CHECK(!nav.boxing);
    /* crossing the screen with a held d-pad takes about 2 s (design §7's target) */
    tap(RUBI_BTN_CROSS);
    for (int i = 0; i < 300; i++)
        tap(RUBI_BTN_LEFT); /* to the left edge, a pixel at a time */
    rubi_box_cursor(&nav.box, &x, &y);
    CHECK(x == 0);
    frames = 0;
    while (x < 479 && frames < 1000) {
        frame(RUBI_BTN_RIGHT);
        rubi_box_cursor(&nav.box, &x, &y);
        frames++;
    }
    CHECK(frames * 10 >= 1800 && frames * 10 <= 2200);
    frame(0);
    /* the nub, pushed fully, crosses it faster */
    for (int i = 0; i < 300; i++)
        tap(RUBI_BTN_LEFT);
    frames = 0;
    rubi_box_cursor(&nav.box, &x, &y);
    while (x < 479 && frames < 1000) {
        frame_x(0, 255, 128, 0, NULL);
        rubi_box_cursor(&nav.box, &x, &y);
        frames++;
    }
    CHECK(frames * 10 < 1500);
    frame(0);
    /* a box drawn: read once (Cancel's), its rectangle both corners included */
    for (int i = 0; i < 100; i++)
        tap(RUBI_BTN_LEFT);
    tap(RUBI_BTN_CIRCLE);
    for (int i = 0; i < 19; i++)
        tap(RUBI_BTN_LEFT), tap(RUBI_BTN_UP);
    frame_x(RUBI_BTN_CIRCLE, 128, 128, 0, &r);
    CHECK((r.actions & RUBI_ACT_BOX_READ) && !nav.boxing);
    CHECK(r.box.w == 20 && r.box.h == 20 && r.box.x == 479 - 100 - 19 && r.box.y + r.box.h - 1 == y);
    frame(0);
    /* □'s region: saved; held □ in the drawer: the full screen */
    CHECK(tap(RUBI_BTN_SQUARE) & RUBI_ACT_REGION);
    tap(RUBI_BTN_CIRCLE);
    for (int i = 0; i < 30; i++)
        tap(RUBI_BTN_RIGHT), tap(RUBI_BTN_DOWN);
    frame_x(RUBI_BTN_CIRCLE, 128, 128, 0, &r);
    CHECK(r.actions & RUBI_ACT_BOX_SAVE);
    frame(0);
    CHECK(tap(RUBI_BTN_SQUARE) & RUBI_ACT_REGION);
    {
        unsigned a = 0;
        for (int i = 0; i < 110; i++)
            a |= frame(RUBI_BTN_SQUARE);
        CHECK((a & RUBI_ACT_FULL_SCREEN) && !nav.boxing);
    }
    frame(0);
    /* L + R closes from the drawer too */
    tap(RUBI_BTN_SQUARE);
    CHECK(nav.boxing);
    CHECK(frame(RUBI_BTN_L | RUBI_BTN_R) & RUBI_ACT_CLOSE);
    CHECK(!nav.boxing);
}

static void no_text(void)
{
    RubiNavResult r;
    config(1, 1, 1, 1, 32);
    open_on("", 0, 0);
    frame_x(RUBI_BTN_RIGHT, 255, 128, 0, &r);
    CHECK(r.actions == 0 && r.cursor == 0);
    open_on("、。", 0, 0); /* Japanese only and no letter: the cursor at the end, nothing to move */
    CHECK(nav.cursor == strlen("、。"));
    frame_x(RUBI_BTN_RIGHT, 128, 128, 0, &r);
    CHECK(!(r.actions & RUBI_ACT_MOVED));
}

int main(void)
{
    fx_fonts();
    rubi_fonts_init(&fonts, &fx_ja, &fx_latin, 16);
    whole_word_and_character();
    rows_and_columns();
    dpad_repeat();
    nub_pacing_and_lookup();
    scroll_and_close();
    buttons_on_release_or_held();
    box_drawer();
    no_text();
    DONE();
}
