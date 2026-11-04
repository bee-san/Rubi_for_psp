/* The screens (ui/screens.c): every message of design §12's table (its words, its place, and that the built-in font
 * draws it without a box), the first draw (the dimmed frame and the status line before any text), redraws of only
 * what changed (pixels outside the changed areas untouched) that always equal a full redraw of the same state, the
 * box drawer, the message state, and the message-only band's save and restore. */
#include "check.h"
#include "ui_fixtures.h"

static uint32_t full_px[512 * 272];

static RubiFb other_fb(void)
{
    RubiFb fb = {full_px, 480, 272, 512, RUBI_PIX_8888};
    return fb;
}

static void messages(void)
{
    static const struct {
        int id;
        const char *text;
        int place;
    } want[RUBI_MSG_COUNT] = {
        {RUBI_MSG_OCR_OFF_MEMORY, "OCR off: not enough memory (P9: 2,900 KiB free, 3,379 KiB needed)", RUBI_PLACE_STATUS},
        {RUBI_MSG_OPEN_NO_MEMORY, "Rubi: not enough memory to open (P9: 1,800 KiB free, 2,754 KiB needed)",
         RUBI_PLACE_BAND},
        {RUBI_MSG_LAST_NO_MEMORY, "Last L + R: not enough memory (log.txt)", RUBI_PLACE_NOTE},
        {RUBI_MSG_RECORD_RESET, "Rubi's start record was reset", RUBI_PLACE_NOTE},
        {RUBI_MSG_LAST_BUSY, "Last L + R: the game did not reach a frame within 0.5 s (loading?)", RUBI_PLACE_NOTE},
        {RUBI_MSG_LAST_WATCHDOG, "Last time the overlay stopped responding and was closed (log.txt)", RUBI_PLACE_NOTE},
        {RUBI_MSG_LAST_SAFE_START, "Rubi was off last time: the game before it did not end through Quit (the PSP was "
                                   "turned off, or the game stopped). It is on again.", RUBI_PLACE_NOTE},
        {RUBI_MSG_LAST_OPEN_FOUND, "The overlay was off last time: the PSP stopped while it was open (log.txt)",
         RUBI_PLACE_NOTE},
        {RUBI_MSG_CONFIG, "config.ini: unknown setting 'hotkey'", RUBI_PLACE_WARNING},
        {RUBI_MSG_FONT_MISSING, "Font file missing: SEPLUGINS/rubi/rubi_ja16.rfnt", RUBI_PLACE_SCREEN},
        {RUBI_MSG_FONT_DAMAGED, "Font file damaged: SEPLUGINS/rubi/rubi_ja16.rfnt", RUBI_PLACE_SCREEN},
        {RUBI_MSG_NO_DICTIONARY, "No dictionary: copy plaintext.vjdict to dict/", RUBI_PLACE_PANEL},
        {RUBI_MSG_MODEL_MISSING, "OCR off: models/VOCR6.2_S_w8.vocr is missing or damaged", RUBI_PLACE_STATUS},
        {RUBI_MSG_HOOKS_MISSING, "Hooks off: hooks.bin is missing", RUBI_PLACE_STATUS},
        {RUBI_MSG_HOOK_MISMATCH, "OCR: this title's hook does not match this version (log.txt)", RUBI_PLACE_STATUS},
        {RUBI_MSG_VERSION_MISMATCH, "Reinstall Rubi: rubi.prx and rubi_ui.prx are from different builds",
         RUBI_PLACE_SCREEN},
        {RUBI_MSG_CARD_NOT_SAVED, "Card not saved: cannot write \xE2\x80\xA6" "anki_queue (space?)", RUBI_PLACE_STATUS},
        {RUBI_MSG_STICK_REMOVED, "Memory Stick removed: the overlay was closed", RUBI_PLACE_SCREEN},
    };
    RubiFonts builtin;
    rubi_fonts_init(&builtin, NULL, NULL, 16);
    for (int i = 0; i < RUBI_MSG_COUNT; i++) {
        char out[256];
        RubiMsgArgs a = {"P9", 0, 0, NULL, NULL};
        int id = want[i].id, n, w;
        a.free_kib = id == RUBI_MSG_OPEN_NO_MEMORY ? 1800 : 2900;
        a.need_kib = id == RUBI_MSG_OPEN_NO_MEMORY ? 2754 : 3379;
        a.path = id == RUBI_MSG_MODEL_MISSING ? "models/VOCR6.2_S_w8.vocr" : "SEPLUGINS/rubi/rubi_ja16.rfnt";
        a.detail = id == RUBI_MSG_CONFIG ? "unknown setting 'hotkey'" : "cannot write \xE2\x80\xA6" "anki_queue (space?)";
        n = rubi_message_text(id, &a, out, sizeof(out));
        if (strcmp(out, want[i].text) != 0)
            fprintf(stderr, "message %d: \"%s\"\n", id, out);
        CHECK(!strcmp(out, want[i].text) && n == (int)strlen(want[i].text));
        CHECK(rubi_message_place(id) == want[i].place);
        CHECK(rubi_message_error(id));
        CHECK(rubi_message_hold_ms(id) == (id == RUBI_MSG_OPEN_NO_MEMORY || id == RUBI_MSG_STICK_REMOVED ? 2000u : 0u));
        /* the built-in font draws every one of them (ASCII and its stand-ins: no box) */
        builtin.n_missing = 0;
        w = rubi_run_measure(&builtin, out, strlen(out), 8, NULL, NULL);
        CHECK(builtin.n_missing == 0 && w > 0);
        /* the status line's and the band's fit one line */
        if (want[i].place == RUBI_PLACE_STATUS || want[i].place == RUBI_PLACE_BAND)
            CHECK(w <= 480 - 16);
    }
    {
        char small[24], big[16];
        RubiMsgArgs a = {"P9", 4000000000u, 7, "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.rfnt", NULL};
        /* cut at a whole character: 日本語 is 9 bytes, "Font file missing: " 19 */
        rubi_message_text(RUBI_MSG_FONT_MISSING, &a, small, 21);
        CHECK(!strcmp(small, "Font file missing: "));
        CHECK(rubi_format_thousands(4000000000u, big, sizeof(big)) == 13 && !strcmp(big, "4,000,000,000"));
        CHECK(rubi_format_thousands(0, big, sizeof(big)) == 1 && !strcmp(big, "0"));
        CHECK(rubi_format_thousands(999, big, sizeof(big)) == 3 && rubi_format_thousands(1000, big, 16) == 5);
        CHECK(rubi_message_text(RUBI_MSG_COUNT, &a, big, sizeof(big)) == 0 && big[0] == 0);
        CHECK(rubi_message_text(RUBI_MSG_OCR_OFF_MEMORY, NULL, big, sizeof(big)) > 0);
    }
}

/* The same state drawn on a fresh screen in one full draw. */
static void full_draw(void (*build)(RubiScreen *), RubiFb *fb, const RubiFb *backup)
{
    static RubiScreen s;
    build(&s);
    memset(fb->pixels, 0x5A, sizeof(full_px));
    CHECK(rubi_screen_draw(&s, fb, backup) == 1);
}

static const char page[] = "今日は学校へ行って、それから図書館で本を読みました。「東京に行きたい」と彼女は言った。";
static VjoRuby rubies[4];
static VjoStyled entry;

static void state_base(RubiScreen *s)
{
    fx_fonts();
    rubi_screen_init(s, &fx_ja, &fx_latin, 16);
    rubi_screen_footer(s, 1, 1, 1, NULL);
    rubi_screen_status(s, RUBI_STATUS_QUEUE, "Anki queue: 3 \xC2\xB7 export on a PC or a Vita", 0);
}

static void state_final(RubiScreen *s)
{
    state_base(s);
    rubi_screen_text(s, page, strlen(page), NULL, NULL);
    rubi_screen_rubies(s, rubies, 4);
    rubi_screen_highlight(s, (size_t)(strstr(page, "東京") - page), (size_t)(strstr(page, "東京") - page) + 6);
    rubi_screen_entry(s, &entry, NULL);
    rubi_screen_warning(s, "config.ini: unknown setting 'hotkey'");
    rubi_screen_status(s, RUBI_STATUS_CARD, "Saved for Anki", 0);
    rubi_screen_scroll(s, 1);
}

static void incremental_equals_full(void)
{
    static RubiScreen s;
    static const char *m1[] = {"library", "図=map; drawing\n書=write\n館=building; mansion"};
    static VjoVocab v = {"東京", "とうきょう", 120, m1, 2, NULL, 0, {0}, 0, NULL};
    RubiFb fb = fx_fb(), full = other_fb(), backup = fx_backup();
    RubiGeometry g;
    uint32_t outside;
    rubies[0] = fx_ruby(page, "今日", 0, "きょう");
    rubies[1] = fx_ruby(page, "学校", 0, "がっこう");
    rubies[2] = fx_ruby(page, "図書館", 0, "としょかん");
    rubies[3] = fx_ruby(page, "東京", 0, "とうきょう");
    fx_entry(&entry, &v, NULL, 0, "Jiten");

    /* the first draw: the dimmed frame and the status line, before any text (design §6.2) */
    state_base(&s);
    memset(fx_shown, 0x5A, sizeof(fx_shown));
    CHECK(rubi_screen_draw(&s, &fb, &backup) == 1);
    CHECK(fx_count(&fb, fx_rect(0, RUBI_LAYOUT_STATUS_Y, 480, 14), VJO_RGB_DIM) > 0);
    CHECK(fx_count(&fb, fx_rect(0, 0, 480, 60), VJO_RGB_TEXT) == 0);
    /* the backup dimmed to Rubi's panel (black at 0.9): each channel at most 26/256 of the backup's */
    {
        uint32_t px = rubi_pixel_rgb(RUBI_PIX_8888, rubi_get_pixel(&fb, 100, 150));
        uint32_t src = rubi_pixel_rgb(RUBI_PIX_8888, rubi_get_pixel(&backup, 100, 150));
        CHECK((px >> 16 & 255) == ((src >> 16 & 255) * 26 >> 8) && (px & 255) == ((src & 255) * 26 >> 8));
    }
    CHECK(rubi_screen_draw(&s, &fb, &backup) == 0); /* nothing changed */

    /* then the text: its rows (and the panel, which moved under them) */
    rubi_screen_text(&s, page, strlen(page), NULL, NULL);
    CHECK(rubi_screen_draw(&s, &fb, &backup) >= 1);
    CHECK(fx_count(&fb, fx_rect(0, 0, 480, 60), VJO_RGB_TEXT) > 0);

    /* the readings as they arrive: the text rows only; the status line, the footer and the panel untouched */
    g = rubi_geometry(16, rubi_text_rows_total(rubi_screen_layout(&s)));
    outside = fx_hash(&fb, fx_rect(0, g.text_bottom, 480, 272 - g.text_bottom));
    rubi_screen_rubies(&s, rubies, 4);
    CHECK(rubi_screen_draw(&s, &fb, &backup) >= 1);
    CHECK(fx_hash(&fb, fx_rect(0, g.text_bottom, 480, 272 - g.text_bottom)) == outside);
    CHECK(fx_count(&fb, fx_rect(0, 0, 480, 10), VJO_RGB_READING) > 0);

    /* the highlight: on 今日 (row 0), then 学校 (row 0 again: only that row), then 東京 (row 1: the old row and the
     * new one, so the old highlight is gone) */
    {
        RubiRect row0 = rubi_text_slot_rect(rubi_screen_layout(&s), 0), row1 = rubi_text_slot_rect(rubi_screen_layout(&s), 1);
        uint32_t keep1 = fx_hash(&fb, row1), keep0;
        size_t at = (size_t)(strstr(page, "今日") - page);
        rubi_screen_highlight(&s, at, at + 6);
        CHECK(rubi_screen_draw(&s, &fb, &backup) == 1 && s.damage.r[0].y == row0.y && s.damage.r[0].h == row0.h);
        CHECK(fx_hash(&fb, row1) == keep1);
        at = (size_t)(strstr(page, "学校") - page);
        rubi_screen_highlight(&s, at, at + 6);
        CHECK(rubi_screen_draw(&s, &fb, &backup) == 1 && s.damage.r[0].y == row0.y && s.damage.r[0].h == row0.h);
        CHECK(fx_hash(&fb, row1) == keep1);
        CHECK(fx_count(&fb, row0, VJO_RGB_HIGHLIGHT) > 0);
        keep0 = fx_hash(&fb, row0);
        at = (size_t)(strstr(page, "東京") - page);
        rubi_screen_highlight(&s, at, at + 6);
        CHECK(rubi_screen_draw(&s, &fb, &backup) == 1); /* rows 0 and 1, adjacent: one rectangle */
        CHECK(s.damage.r[0].y == row0.y && s.damage.r[0].h == row0.h + row1.h);
        CHECK(fx_hash(&fb, row0) != keep0 && fx_count(&fb, row0, VJO_RGB_HIGHLIGHT) == 0); /* 学校 white again */
        CHECK(fx_count(&fb, row1, VJO_RGB_HIGHLIGHT) > 0);
    }
    /* the entry: the panel only */
    {
        RubiRect top = fx_rect(0, 0, 480, g.text_bottom);
        uint32_t keep = fx_hash(&fb, top);
        rubi_screen_entry(&s, &entry, NULL);
        CHECK(rubi_screen_draw(&s, &fb, &backup) == 1 && s.damage.r[0].y == g.panel_top);
        CHECK(fx_hash(&fb, top) == keep);
        CHECK(fx_count(&fb, rubi_body_rect(&s.body), VJO_RGB_HIGHLIGHT) > 0);
    }
    rubi_screen_warning(&s, "config.ini: unknown setting 'hotkey'");
    rubi_screen_draw(&s, &fb, &backup);
    /* the status: its line only, the newest slot shown */
    rubi_screen_status(&s, RUBI_STATUS_CARD, "Saved for Anki", 0);
    CHECK(rubi_screen_draw(&s, &fb, &backup) == 1 && s.damage.r[0].y == RUBI_LAYOUT_STATUS_Y - 2); /* the band's top */
    rubi_screen_scroll(&s, 1);
    rubi_screen_draw(&s, &fb, &backup);
    /* incremental == full */
    full_draw(state_final, &full, &backup);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == fx_hash(&full, fx_rect(0, 0, 480, 272)));

    /* the status line shows the newest slot: a lookup over the card, then the card again */
    rubi_screen_status(&s, RUBI_STATUS_LOOKUP, RUBI_TEXT_LOOKING_UP, 0);
    rubi_screen_draw(&s, &fb, &backup);
    rubi_screen_status(&s, RUBI_STATUS_LOOKUP, NULL, 0);
    rubi_screen_draw(&s, &fb, &backup);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == fx_hash(&full, fx_rect(0, 0, 480, 272)));
    /* an error in red */
    rubi_screen_status(&s, RUBI_STATUS_TEXT, "OCR off: not enough memory (P9: 2,900 KiB free, 3,379 KiB needed)", 1);
    rubi_screen_draw(&s, &fb, &backup);
    CHECK(fx_count(&fb, fx_rect(0, RUBI_LAYOUT_STATUS_Y, 480, 14), VJO_RGB_ERROR) > 0);
    /* a text with more rows moves the panel: everything again */
    {
        static char longer[600];
        longer[0] = 0;
        for (int i = 0; i < 4; i++)
            strcat(longer, page);
        rubi_screen_text(&s, longer, strlen(longer), NULL, NULL);
        CHECK(rubi_screen_draw(&s, &fb, &backup) == 1 && s.damage.r[0].w == 480 && s.damage.r[0].h == 272);
    }
    /* without a backup, black behind */
    rubi_screen_invalidate(&s);
    rubi_screen_draw(&s, &fb, NULL);
    CHECK(rubi_pixel_rgb(RUBI_PIX_8888, rubi_get_pixel(&fb, 2, 200)) == 0);
    CHECK(rubi_pixel_rgb(RUBI_PIX_8888, rubi_get_pixel(&fb, 2, 250)) == RUBI_RGB_BAND);
}

static void footer_by_buttons(void)
{
    static RubiScreen s;
    fx_fonts();
    rubi_screen_init(&s, &fx_ja, &fx_latin, 16);
    rubi_screen_footer(&s, 1, 1, 1, NULL);
    CHECK(!strcmp(s.footer, "\xE2\x86\x90\xE2\x86\x92 word \xE2\x86\x91\xE2\x86\x93 row \xE2\x97\x8B card \xC3\x97 box "
                            "\xE2\x96\xA1 region \xE2\x96\xB3 source  L+R close"));
    rubi_screen_footer(&s, 0, 0, 1, "L+R"); /* × confirms: × card, ○ box; Character mode */
    CHECK(!strcmp(s.footer, "\xE2\x86\x90\xE2\x86\x92 char \xE2\x86\x91\xE2\x86\x93 row \xC3\x97 card \xE2\x97\x8B box "
                            "\xE2\x96\xA1 region \xE2\x96\xB3 source  L+R close"));
    rubi_screen_footer(&s, 1, 1, 0, NULL); /* mining off: no card */
    CHECK(!strcmp(s.footer, "\xE2\x86\x90\xE2\x86\x92 word \xE2\x86\x91\xE2\x86\x93 row \xC3\x97 box "
                            "\xE2\x96\xA1 region \xE2\x96\xB3 source  L+R close"));
    rubi_screen_footer(&s, 1, 1, 0, "SELECT"); /* toggle_button = select */
    CHECK(strstr(s.footer, "source  SELECT close") != NULL && strstr(s.footer, "L+R") == NULL);
    s.fonts.n_missing = 0;
    CHECK(rubi_run_measure(&s.fonts, s.footer, strlen(s.footer), 12, NULL, NULL) <= 464 && s.fonts.n_missing == 0);
}

static RubiNav box_nav;
static void state_box(RubiScreen *s)
{
    state_base(s);
    rubi_screen_text(s, page, strlen(page), NULL, NULL);
    rubi_screen_box(s, &box_nav.box);
}

static void box_state(void)
{
    static RubiScreen s;
    RubiFb fb = fx_fb(), full = other_fb(), backup = fx_backup();
    RubiNavConfig cfg = {1, 1, 1, 1, 200, 32, 0};
    RubiInput in = {0, 128, 128, 0};
    RubiNavResult r;
    int partial = 0;
    rubi_nav_begin(&box_nav, &cfg, 0, 0);
    in.buttons = RUBI_BTN_CROSS, in.now_us = 10000;
    rubi_nav_frame(&box_nav, &in, page, strlen(page), NULL, 0, &r);
    CHECK(box_nav.boxing && (r.actions & RUBI_ACT_BOX_ONCE));
    state_base(&s);
    rubi_screen_text(&s, page, strlen(page), NULL, NULL);
    rubi_screen_box(&s, &box_nav.box);
    CHECK(rubi_screen_draw(&s, &fb, &backup) == 1);
    /* the region layer: the game dimmed less (Rubi's 0.35), the hint at the top */
    {
        uint32_t px = rubi_pixel_rgb(RUBI_PIX_8888, rubi_get_pixel(&fb, 30, 150));
        uint32_t src = rubi_pixel_rgb(RUBI_PIX_8888, rubi_get_pixel(&backup, 30, 150));
        CHECK((px >> 8 & 255) == ((src >> 8 & 255) * 166 >> 8));
        CHECK(fx_count(&fb, fx_rect(0, 0, 480, 16), VJO_RGB_TEXT) > 0);
    }
    /* a corner, then the cursor moved by the nub: only edges, the cursor and the hint redraw */
    in.buttons = 0, in.now_us = 20000;
    rubi_nav_frame(&box_nav, &in, page, strlen(page), NULL, 0, &r);
    in.buttons = RUBI_BTN_CIRCLE, in.now_us = 30000;
    rubi_nav_frame(&box_nav, &in, page, strlen(page), NULL, 0, &r);
    rubi_screen_box(&s, &box_nav.box);
    rubi_screen_draw(&s, &fb, &backup);
    for (int i = 0; i < 60; i++) {
        in.buttons = 0, in.lx = 230, in.ly = 210, in.now_us = 40000 + 16667u * (unsigned)i;
        rubi_nav_frame(&box_nav, &in, page, strlen(page), NULL, 0, &r);
        if (r.actions & RUBI_ACT_BOX_CHANGED) {
            rubi_screen_box(&s, &box_nav.box);
            rubi_screen_draw(&s, &fb, &backup);
            for (int k = 0; k < s.damage.n; k++) /* never the whole screen for a move */
                CHECK(!(s.damage.r[k].w == 480 && s.damage.r[k].h == 272));
            partial++;
        }
    }
    CHECK(partial > 10);
    {
        RubiRect box;
        CHECK(rubi_box_rect(&box_nav.box, &box) && box.w > 16 && box.h > 16);
        CHECK(fx_count(&fb, fx_rect(box.x, box.y, box.w, 1), VJO_RGB_HIGHLIGHT) == box.w); /* its top edge */
    }
    full_draw(state_box, &full, &backup);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == fx_hash(&full, fx_rect(0, 0, 480, 272)));
    /* leaving the drawer redraws the reading screen whole */
    rubi_screen_box(&s, NULL);
    CHECK(rubi_screen_draw(&s, &fb, &backup) == 1 && s.state == RUBI_SCREEN_READING);
}

static void message_state(void)
{
    static RubiScreen s;
    RubiFb fb = fx_fb(), backup = fx_backup();
    char line[RUBI_LINE_MAX];
    RubiMsgArgs a = {NULL, 0, 0, "SEPLUGINS/rubi/rubi_ja16.rfnt", NULL};
    rubi_screen_init(&s, NULL, NULL, 16); /* no font file: the built-in font */
    rubi_message_text(RUBI_MSG_FONT_MISSING, &a, line, sizeof(line));
    rubi_screen_message(&s, line, 1, 1);
    memset(fx_shown, 0, sizeof(fx_shown));
    CHECK(rubi_screen_draw(&s, &fb, &backup) == 1);
    CHECK(fx_count(&fb, fx_rect(0, 120, 480, 32), VJO_RGB_ERROR) > 0);   /* the message, centred */
    CHECK(fx_count(&fb, fx_rect(0, 258, 480, 14), VJO_RGB_RANK) > 0);    /* L+R close */
    CHECK(s.fonts.n_missing == 0);
    CHECK(rubi_screen_draw(&s, &fb, &backup) == 0);
    /* a long one wraps onto lines, every line on the screen */
    rubi_screen_message(&s, "Rubi was off last time: the game before it did not end through Quit (the PSP was turned "
                            "off, or the game stopped). It is on again.\nSecond paragraph.", 0, 0);
    memset(fx_shown, 0, sizeof(fx_shown));
    rubi_screen_draw(&s, &fb, &backup);
    CHECK(fx_count(&fb, fx_rect(0, 0, 8, 272), VJO_RGB_TEXT) == 0 && fx_count(&fb, fx_rect(472, 0, 8, 272), VJO_RGB_TEXT) == 0);
    rubi_screen_message(&s, NULL, 0, 0);
    CHECK(s.state == RUBI_SCREEN_READING);
}

static void band(void)
{
    static uint8_t buf[32 * 1024];
    static uint16_t px565[512 * 272];
    RubiFb fb = fx_fb(), fb565 = {px565, 480, 272, 512, RUBI_PIX_565};
    uint32_t before;
    CHECK(rubi_band_bytes(&fb) == 30720); /* design §12: 16 rows at 8888, within the tier's 32 KiB buffer */
    CHECK(rubi_band_bytes(&fb565) == 15360);
    for (int i = 0; i < 512 * 272; i++)
        fx_shown[i] = 0xFF000000u | (uint32_t)i * 2654435761u;
    before = fx_hash(&fb, fx_rect(0, 0, 480, 272));
    /* a buffer too small: nothing drawn, nothing saved */
    CHECK(rubi_band_show(&fb, buf, 30719, "x") == -1);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == before);
    CHECK(rubi_band_show(&fb, buf, sizeof(buf), "Rubi: not enough memory to open (P9: 1,800 KiB free, 2,754 KiB needed)")
          == 0);
    CHECK(fx_count(&fb, fx_rect(0, 0, 480, 16), RUBI_RGB_BAND) > 400 * 10);       /* opaque */
    CHECK(fx_count(&fb, fx_rect(0, 0, 480, 16), VJO_RGB_ERROR) > 100);            /* the message */
    CHECK(fx_hash(&fb, fx_rect(0, 16, 480, 256)) != 0);
    CHECK(rubi_band_restore(&fb, buf, 30719) == -1); /* a buffer too small: nothing restored */
    CHECK(rubi_band_restore(&fb, buf, sizeof(buf)) == 0);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == before); /* exactly the frame again */
    /* the stride's padding is never touched: a 480-wide band at stride 512 */
    CHECK(fx_shown[480] == (0xFF000000u | 480u * 2654435761u));
    {
        RubiFb bad = fb;
        bad.height = 10;
        CHECK(rubi_band_bytes(&bad) == 0 && rubi_band_show(&bad, buf, sizeof(buf), "x") == -1);
    }
}

/* The status line shows the newest slot set (design §6.4, Rubi's body order), and a status with Japanese (drawn at the
 * Japanese size) stays inside its band: a status-only redraw equals a full one. */
static void status_line(void)
{
    static RubiScreen s, t;
    RubiFb fb = fx_fb(), full = other_fb(), backup = fx_backup();
    RubiRect band = fx_rect(0, 236, 480, 22);
    state_base(&s);
    rubi_screen_draw(&s, &fb, &backup);
    rubi_screen_status(&s, RUBI_STATUS_LOOKUP, RUBI_TEXT_LOOKING_UP, 0);
    rubi_screen_status(&s, RUBI_STATUS_TEXT, "Hook: \xE7\x81\xB0\xE6\xB2\xA2 (signature matched)", 0); /* 灰沢 */
    rubi_screen_draw(&s, &fb, &backup);
    /* the newest: the source line; the same as a screen with that slot alone */
    state_base(&t);
    rubi_screen_status(&t, RUBI_STATUS_TEXT, "Hook: \xE7\x81\xB0\xE6\xB2\xA2 (signature matched)", 0);
    memset(full.pixels, 0x5A, sizeof(full_px));
    rubi_screen_draw(&t, &full, &backup);
    CHECK(fx_hash(&fb, band) == fx_hash(&full, band));
    CHECK(fx_count(&fb, fx_rect(0, 0, 480, 241), VJO_RGB_DIM) == fx_count(&full, fx_rect(0, 0, 480, 241), VJO_RGB_DIM));
    /* setting an older slot again makes it the newest */
    rubi_screen_status(&s, RUBI_STATUS_LOOKUP, RUBI_TEXT_LOOKING_UP, 0);
    rubi_screen_draw(&s, &fb, &backup);
    state_base(&t);
    rubi_screen_status(&t, RUBI_STATUS_LOOKUP, RUBI_TEXT_LOOKING_UP, 0);
    memset(full.pixels, 0x5A, sizeof(full_px));
    rubi_screen_draw(&t, &full, &backup);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == fx_hash(&full, fx_rect(0, 0, 480, 272)));
    /* the Japanese source line, then an English one: nothing of the first is left above the band */
    rubi_screen_status(&s, RUBI_STATUS_LOOKUP, NULL, 0);
    rubi_screen_status(&s, RUBI_STATUS_TEXT, "Hook: \xE7\x81\xB0\xE6\xB2\xA2 (signature matched)", 0);
    rubi_screen_draw(&s, &fb, &backup);
    rubi_screen_status(&s, RUBI_STATUS_TEXT, "OCR: VOCR6.2 Small, 3 lines", 0);
    rubi_screen_draw(&s, &fb, &backup);
    state_base(&t);
    rubi_screen_status(&t, RUBI_STATUS_TEXT, "OCR: VOCR6.2 Small, 3 lines", 0);
    memset(full.pixels, 0x5A, sizeof(full_px));
    rubi_screen_draw(&t, &full, &backup);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == fx_hash(&full, fx_rect(0, 0, 480, 272)));
}

/* The box drawer's hint: Cancel's box asks to read it, □'s to use it; a refused size is red after an incremental draw
 * as after a full one; moving the box's top and left edges redraws them exactly. */
static RubiNav hint_nav;
static void state_hint(RubiScreen *s)
{
    state_base(s);
    rubi_screen_text(s, page, strlen(page), NULL, NULL);
    rubi_screen_box(s, &hint_nav.box);
}

static unsigned nav_step(RubiNav *n, uint32_t buttons, uint64_t *now)
{
    RubiInput in;
    RubiNavResult r;
    *now += 20000;
    in.buttons = buttons, in.lx = 128, in.ly = 128, in.now_us = *now;
    rubi_nav_frame(n, &in, page, strlen(page), NULL, 0, &r);
    return r.actions;
}

static void box_hint_and_edges(void)
{
    static RubiScreen s;
    RubiFb fb = fx_fb(), full = other_fb(), backup = fx_backup();
    RubiNavConfig cfg = {1, 1, 1, 1, 200, 32, 0};
    RubiRect hint = fx_rect(0, 0, 480, 16);
    uint64_t now = 0;
    /* Cancel's box (○ confirms): "Read this box?" once drawn big enough */
    rubi_nav_begin(&hint_nav, &cfg, 0, 0);
    nav_step(&hint_nav, RUBI_BTN_CROSS, &now), nav_step(&hint_nav, 0, &now);
    state_base(&s);
    rubi_screen_text(&s, page, strlen(page), NULL, NULL);
    rubi_screen_box(&s, &hint_nav.box);
    rubi_screen_draw(&s, &fb, &backup);
    nav_step(&hint_nav, RUBI_BTN_CIRCLE, &now), nav_step(&hint_nav, 0, &now); /* the corner */
    for (int i = 0; i < 3; i++)
        nav_step(&hint_nav, RUBI_BTN_RIGHT, &now), nav_step(&hint_nav, 0, &now);
    rubi_screen_box(&s, &hint_nav.box);
    rubi_screen_draw(&s, &fb, &backup);
    CHECK(strstr(s.drawn_hint, "Box 4 x 1") != NULL && fx_count(&fb, hint, VJO_RGB_ERROR) == 0);
    /* Enter on 4 x 1: refused, the size in red, the text unchanged */
    CHECK(!(nav_step(&hint_nav, RUBI_BTN_CIRCLE, &now) & RUBI_ACT_BOX_READ));
    nav_step(&hint_nav, 0, &now);
    rubi_screen_box(&s, &hint_nav.box);
    rubi_screen_draw(&s, &fb, &backup);
    CHECK(fx_count(&fb, hint, VJO_RGB_ERROR) > 0);
    full_draw(state_hint, &full, &backup);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == fx_hash(&full, fx_rect(0, 0, 480, 272)));
    /* grown past 16 x 16: the question, in Rubi's highlight */
    for (int i = 0; i < 20; i++)
        nav_step(&hint_nav, RUBI_BTN_RIGHT, &now), nav_step(&hint_nav, RUBI_BTN_DOWN, &now), nav_step(&hint_nav, 0, &now);
    rubi_screen_box(&s, &hint_nav.box);
    rubi_screen_draw(&s, &fb, &backup);
    CHECK(strstr(s.drawn_hint, "Read this box? 24 x 21") != NULL && fx_count(&fb, hint, VJO_RGB_ERROR) == 0);
    CHECK(fx_count(&fb, hint, VJO_RGB_HIGHLIGHT) > 0);
    /* the cursor up and left of the corner: the box's top and left edges move; incremental == full */
    for (int i = 0; i < 60; i++) {
        nav_step(&hint_nav, RUBI_BTN_LEFT, &now), nav_step(&hint_nav, RUBI_BTN_UP, &now), nav_step(&hint_nav, 0, &now);
        if (i % 7 == 0) {
            rubi_screen_box(&s, &hint_nav.box);
            rubi_screen_draw(&s, &fb, &backup);
        }
    }
    rubi_screen_box(&s, &hint_nav.box);
    rubi_screen_draw(&s, &fb, &backup);
    full_draw(state_hint, &full, &backup);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == fx_hash(&full, fx_rect(0, 0, 480, 272)));
    /* straight moves of a wide and tall box (its edge strips then too long to merge with the cursor's rectangle):
     * the top edge up 5 rows at a time, then the left edge left 5 columns at a time; the old edges, now inside the
     * box, are redrawn */
    for (int i = 0; i < 150; i++)
        nav_step(&hint_nav, RUBI_BTN_LEFT, &now), nav_step(&hint_nav, 0, &now);
    rubi_screen_box(&s, &hint_nav.box);
    rubi_screen_draw(&s, &fb, &backup);
    for (int i = 0; i < 40; i++) {
        nav_step(&hint_nav, RUBI_BTN_UP, &now), nav_step(&hint_nav, 0, &now);
        if (i % 5 == 4) {
            rubi_screen_box(&s, &hint_nav.box);
            rubi_screen_draw(&s, &fb, &backup);
        }
    }
    for (int i = 0; i < 40; i++) {
        nav_step(&hint_nav, RUBI_BTN_LEFT, &now), nav_step(&hint_nav, 0, &now);
        if (i % 5 == 4) {
            rubi_screen_box(&s, &hint_nav.box);
            rubi_screen_draw(&s, &fb, &backup);
        }
    }
    full_draw(state_hint, &full, &backup);
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 272)) == fx_hash(&full, fx_rect(0, 0, 480, 272)));
    /* □'s region asks to use the box */
    rubi_nav_begin(&hint_nav, &cfg, 0, now);
    nav_step(&hint_nav, RUBI_BTN_SQUARE, &now), nav_step(&hint_nav, 0, &now);
    nav_step(&hint_nav, RUBI_BTN_CIRCLE, &now), nav_step(&hint_nav, 0, &now);
    for (int i = 0; i < 20; i++)
        nav_step(&hint_nav, RUBI_BTN_RIGHT, &now), nav_step(&hint_nav, RUBI_BTN_DOWN, &now), nav_step(&hint_nav, 0, &now);
    rubi_screen_box(&s, &hint_nav.box);
    rubi_screen_draw(&s, &fb, &backup);
    CHECK(strstr(s.drawn_hint, "Use this box? 21 x 21") != NULL);
}

static void close_names(void)
{
    static RubiScreen s;
    RubiFb fb = fx_fb(), full = other_fb(), backup = fx_backup();
    static RubiScreen t;
    /* the message screen's close hint names the footer's toggle */
    state_base(&s);
    rubi_screen_footer(&s, 1, 1, 1, "SELECT");
    rubi_screen_message(&s, "Memory Stick removed: the overlay was closed", 1, 1);
    rubi_screen_draw(&s, &fb, &backup);
    state_base(&t);
    rubi_screen_footer(&t, 1, 1, 1, "L+R");
    rubi_screen_message(&t, "Memory Stick removed: the overlay was closed", 1, 1);
    memset(full.pixels, 0x5A, sizeof(full_px));
    rubi_screen_draw(&t, &full, &backup);
    CHECK(fx_hash(&fb, fx_rect(0, 258, 480, 14)) != fx_hash(&full, fx_rect(0, 258, 480, 14)));
    CHECK(fx_hash(&fb, fx_rect(0, 0, 480, 250)) == fx_hash(&full, fx_rect(0, 0, 480, 250)));
}

int main(void)
{
    messages();
    status_line();
    box_hint_and_edges();
    close_names();
    incremental_equals_full();
    footer_by_buttons();
    box_state();
    message_state();
    band();
    DONE();
}
