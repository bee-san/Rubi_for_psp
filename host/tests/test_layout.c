/* The layout (ui/layout.c) on the synthetic test fonts: the text area's rows and Rubi's line-break rules, the readings
 * rule (centred; an overhang of at most one reading character onto a kana or the margin; else the base spaced out;
 * never two readings over each other), more than four rows, the earlier-line view's neighbours, the entry panel from
 * Rubi's vjo_styled_entry spans (a VNDB entry whose Japanese takes the Japanese size, a definition longer than the
 * panel), single lines cut with "…", and the missing-glyph box. */
#include "check.h"
#include "ui_fixtures.h"
#include "linebreak.h"
#include "utf.h"

static RubiFonts fonts;
static RubiTextLayout L;

static void fonts_on(void)
{
    fx_fonts();
    rubi_fonts_init(&fonts, &fx_ja, &fx_latin, 16);
}

/* The character index of byte b. */
static int ch(size_t b)
{
    for (int k = 0; k < L.n_chars; k++)
        if (L.byte[k] == b)
            return k;
    return -1;
}

static void long_kana_line_wraps_at_the_width(void)
{
    char s[60 * 3 + 1] = "";
    for (int i = 0; i < 60; i++)
        strcat(s, "あ"); /* a kana run has no allowed break: the rows break at the width (Rubi keeps that break) */
    rubi_text_layout(&L, &fonts, s, strlen(s), NULL, 0, NULL, NULL);
    CHECK(L.n_chars == 60 && L.n_rows == 3);
    CHECK(L.row_count[0] == 29 && L.row_count[1] == 29 && L.row_count[2] == 2);
    CHECK(L.x[28] == 28 * 16 && L.row[28] == 0 && L.x[29] == 0 && L.row[29] == 1);
    CHECK(!L.truncated);
}

static void rows_break_between_phrases(void)
{
    /* 26 kana, then 彼女は学校へ: the 29-character row would end inside 学校; Rubi's rules break before 学 (a kanji
     * after hiragana), never inside 学校 or 彼女 */
    char s[256] = "";
    for (int i = 0; i < 26; i++)
        strcat(s, "あ");
    strcat(s, "彼女は学校へ行きました。");
    rubi_text_layout(&L, &fonts, s, strlen(s), NULL, 0, NULL, NULL);
    CHECK(L.n_rows == 2);
    CHECK(L.row_count[0] == 26 + 3); /* あ…あ彼女は | 学校へ… */
    {
        size_t i = L.byte[L.row_first[1]];
        CHECK(vjo_utf8_next(s, strlen(s), &i) == 0x5B66); /* 学 starts the second row */
    }
    /* kinsoku: 。 would start the second row; the break moves back to the last allowed place, before 学 (with no
     * allowed place at all, as in a row of kanji, Rubi keeps the break at the width) */
    s[0] = 0;
    for (int i = 0; i < 25; i++)
        strcat(s, "あ");
    strcat(s, "学校です。行く");
    rubi_text_layout(&L, &fonts, s, strlen(s), NULL, 0, NULL, NULL);
    CHECK(L.n_rows == 2 && L.row_count[0] == 25);
    {
        size_t i = L.byte[L.row_first[1]];
        CHECK(vjo_utf8_next(s, strlen(s), &i) == 0x5B66);
    }
}

static void mixed_scripts(void)
{
    /* ASCII is half-width at 16 px (8 px), and a Latin word is never broken */
    const char *s = "今日はAppleのiPhoneを買った";
    rubi_text_layout(&L, &fonts, s, strlen(s), NULL, 0, NULL, NULL);
    CHECK(L.n_rows == 1);
    CHECK(L.w[ch(strstr(s, "A") - s)] == 8 && L.w[ch(strstr(s, "の") - s)] == 16);
    CHECK(L.x[ch(strstr(s, "の") - s)] == 3 * 16 + 5 * 8); /* 今日は (48) Apple (40) */
    /* CR is not laid out (no cell, no unit); its neighbours' units follow on */
    rubi_text_layout(&L, &fonts, "あ\r\nい", 8, NULL, 0, NULL, NULL);
    CHECK(L.n_chars == 3 && L.unit[0] == 0 && L.unit[1] == 1 && L.unit[2] == 2 && L.n_rows == 2);
}

static int overlapping_readings(void)
{
    for (int a = 0; a < L.n_rubies; a++)
        for (int b = a + 1; b < L.n_rubies; b++)
            if (L.ruby[a].row == L.ruby[b].row && L.ruby[a].x < L.ruby[b].x + L.ruby[b].w &&
                L.ruby[b].x < L.ruby[a].x + L.ruby[a].w)
                return 1;
    return 0;
}

static void readings_fit_overhang_or_space_out(void)
{
    VjoRuby r[4];
    const char *s = "学校へ";
    /* がっこう (4 x 8 = 32 px) over 学校 (32 px): centred, nothing moves */
    r[0] = fx_ruby(s, "学校", 0, "がっこう");
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.n_rubies == 1 && L.ruby[0].mode == RUBI_RUBY_FITS && L.ruby[0].x == 0 && L.ruby[0].w == 32);
    CHECK(L.x[ch(strlen("学校"))] == 32);
    /* とうきょう (40 px) over 東京 (32): 8 px over, split onto the margin and に */
    s = "東京に";
    r[0] = fx_ruby(s, "東京", 0, "とうきょう");
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.ruby[0].mode == RUBI_RUBY_OVERHANG && L.ruby[0].x == -4 && L.x[ch(strlen("東京"))] == 32);
    /* after 「 (no kana, no margin) the whole 8 px goes onto に */
    s = "「東京に";
    r[0] = fx_ruby(s, "東京", 0, "とうきょう");
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.ruby[0].mode == RUBI_RUBY_OVERHANG && L.ruby[0].x == L.x[ch(strlen("「"))]);
    CHECK(L.ruby[0].x + L.ruby[0].w == L.x[ch(strlen("「東京"))] + 8); /* half of に */
    /* between two kanji, nowhere to overhang: 東京 spaced out to 40 px (4 px each, the glyphs centred) */
    s = "「東京駅";
    r[0] = fx_ruby(s, "東京", 0, "とうきょう");
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.ruby[0].mode == RUBI_RUBY_SPACED && L.ruby[0].w == 40);
    CHECK(L.w[ch(strlen("「"))] == 20 && L.w[ch(strlen("「東"))] == 20 && L.gx[ch(strlen("「"))] == 2);
    CHECK(L.x[ch(strlen("「東京"))] == L.x[ch(strlen("「"))] + 40);
    /* more than one reading character over (うけたまわ, 40 px over 16): spaced out even beside a kana */
    s = "承りました";
    r[0] = fx_ruby(s, "承", 0, "うけたまわ");
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.ruby[0].mode == RUBI_RUBY_SPACED && L.w[0] == 40 && L.gx[0] == 12 && L.x[1] == 40);
    /* exactly two reading characters over (さむらい, 32 px over 侍's 16), kana on both sides: still spaced */
    s = "の侍が";
    r[0] = fx_ruby(s, "侍", 0, "さむらい");
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.ruby[0].mode == RUBI_RUBY_SPACED && L.w[1] == 32 && L.x[2] == 16 + 32);
    /* one character over with kana on both sides: centred, half onto each */
    s = "の今が";
    r[0] = fx_ruby(s, "今", 0, "いま"); /* 16 over 16: fits */
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.ruby[0].mode == RUBI_RUBY_FITS && L.ruby[0].x == 16);
    r[0] = fx_ruby(s, "今", 0, "きょう"); /* 24 over 16: 4 px onto の, 4 onto が */
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.ruby[0].mode == RUBI_RUBY_OVERHANG && L.ruby[0].x == 16 - 4 && L.x[2] == 32);
    /* a base holding a space, and a base wider than a row: left out */
    {
        static char wide_base[40 * 3 + 1];
        s = "東 京";
        r[0].start = 0, r[0].end = strlen(s), r[0].reading = "とう", r[0].reading_len = strlen("とう");
        rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
        CHECK(L.n_rubies == 0 && L.dropped_rubies == 1);
        wide_base[0] = 0;
        for (int i = 0; i < 30; i++) /* 30 kanji: 480 px, wider than the 464 px row */
            strcat(wide_base, "東");
        r[0].start = 0, r[0].end = strlen(wide_base), r[0].reading = "とう", r[0].reading_len = strlen("とう");
        rubi_text_layout(&L, &fonts, wide_base, strlen(wide_base), r, 1, NULL, NULL);
        CHECK(L.n_rubies == 0 && L.dropped_rubies == 1 && L.n_rows == 2);
    }
    /* a reading too wide to space its base to (31 kana over one kanji: 248 px, a cell of 248 still fits 8 bits; 32
     * would need 256) or wider than a row: left out and counted, never drawn over the neighbours */
    {
        static char wide[70 * 3 + 1];
        wide[0] = 0;
        for (int i = 0; i < 31; i++)
            strcat(wide, "あ");
        s = "の侍が";
        r[0] = fx_ruby(s, "侍", 0, "x");
        r[0].reading = wide, r[0].reading_len = strlen(wide);
        rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
        CHECK(L.n_rubies == 1 && L.ruby[0].mode == RUBI_RUBY_SPACED && L.w[1] == 248 && !L.dropped_rubies);
        strcat(wide, "あ");
        r[0].reading_len = strlen(wide);
        rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
        CHECK(L.n_rubies == 0 && L.dropped_rubies == 1 && L.w[1] == 16 && L.x[2] == 32);
        for (int i = 0; i < 38; i++)
            strcat(wide, "あ"); /* 70 kana, 560 px: wider than a row */
        r[0].reading_len = strlen(wide);
        r[1] = fx_ruby(s, "が", 0, "が");
        rubi_text_layout(&L, &fonts, s, strlen(s), r, 2, NULL, NULL);
        CHECK(L.n_rubies == 1 && L.ruby[0].index == 1 && L.dropped_rubies == 1 && !overlapping_readings());
    }
    /* two readings onto one kana from both sides: each takes at most half of it, so they never meet */
    s = "東京と東京";
    r[0] = fx_ruby(s, "東京", 0, "とうきょう");
    r[1] = fx_ruby(s, "東京", 1, "とうきょう");
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 2, NULL, NULL);
    CHECK(L.ruby[0].mode == RUBI_RUBY_OVERHANG && L.ruby[1].mode == RUBI_RUBY_OVERHANG);
    CHECK(!overlapping_readings());
    CHECK(L.ruby[0].x + L.ruby[0].w <= L.ruby[1].x);
    /* a base across a line break: the reading over the part before it */
    s = "今\n日";
    r[0].start = 0, r[0].end = strlen(s), r[0].reading = "きょう", r[0].reading_len = strlen("きょう");
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.n_rubies == 1 && L.ruby[0].count == 1 && L.ruby[0].row == 0);
    /* bad readings are skipped: out of range, overlapping the one before, not on a character boundary, empty */
    s = "学校へ行く";
    r[0] = fx_ruby(s, "学校", 0, "がっこう");
    r[1] = fx_ruby(s, "校", 0, "こう");          /* overlaps the first */
    r[2] = fx_ruby(s, "行", 0, "い");
    r[2].start += 1;                            /* inside 行 */
    r[3] = fx_ruby(s, "く", 0, "");               /* empty */
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 4, NULL, NULL);
    CHECK(L.n_rubies == 1 && L.ruby[0].index == 0);
    r[0].end = strlen(s) + 3;
    rubi_text_layout(&L, &fonts, s, strlen(s), r, 1, NULL, NULL);
    CHECK(L.n_rubies == 0);
}

/* Random texts of kanji, kana, ASCII and marks with readings over kanji runs: the rule's invariants hold on all. */
static uint32_t rng = 0xC0FFEEu;
static uint32_t rnd(void)
{
    rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5;
    return rng;
}

/* At 12 px (font_px_ja = 12) a kana is 12 px wide, half of it 6: two readings onto one kana from both sides still
 * never meet. */
static void readings_at_12_px(void)
{
    RubiFonts f12;
    VjoRuby r[2];
    const char *s = "東京と東京";
    rubi_fonts_init(&f12, &fx_ja12, &fx_latin, 12);
    r[0] = fx_ruby(s, "東京", 0, "とうけい"); /* 32 px over 24: 8 px over */
    r[1] = fx_ruby(s, "東京", 1, "とうけい");
    rubi_text_layout(&L, &f12, s, strlen(s), r, 2, NULL, NULL);
    CHECK(L.n_rubies == 2 && L.w[0] == 12 && L.row_h == 8 + 12 + 2);
    CHECK(!overlapping_readings());
    CHECK(L.ruby[0].mode == RUBI_RUBY_OVERHANG && L.ruby[1].mode == RUBI_RUBY_OVERHANG);
    CHECK(L.ruby[0].x + L.ruby[0].w <= L.ruby[1].x);
    CHECK(L.ruby[0].x == -4 && L.ruby[0].x + L.ruby[0].w == 24 + 4); /* 4 onto the margin, 4 (of と's 6) onto と */
}

static RubiFonts *random_fonts;
static void readings_never_overlap_random(void)
{
    static const char *const kanji[] = {"学", "校", "東", "京", "食", "今", "日", "行", "本", "図", "書", "館", "会",
                                        "話", "読", "見", "聞", "言", "出", "入", "来", "上", "下", "中", "大"};
    static const char *const kana[] = {"あ", "い", "う", "の", "は", "に", "を", "っ", "ー", "カ", "タ", "ナ"};
    static const char *const other[] = {"、", "。", "「", "」", "A", "b", " ", "\n"};
    static const char *const readings[] = {"か", "がく", "とう", "きょう", "しょく", "としょかん", "うけたまわ", "い",
                                           "さむらい", "こころざし", "ab", "いちごう",
                                           "あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめも"};
    for (int round = 0; round < 3000; round++) {
        char s[1024] = "";
        VjoRuby r[64];
        int nr = 0, n = 0;
        int len = 10 + (int)(rnd() % 120);
        for (int i = 0; i < len && strlen(s) < sizeof(s) - 16; i++) {
            uint32_t k = rnd() % 10;
            if (k < 4) { /* a kanji run with a reading */
                size_t start = strlen(s);
                int run = 1 + (int)(rnd() % 3);
                for (int j = 0; j < run; j++)
                    strcat(s, kanji[rnd() % 25]);
                if (nr < 64 && rnd() % 4) {
                    const char *rd = readings[rnd() % 13];
                    r[nr].start = start, r[nr].end = strlen(s), r[nr].reading = rd, r[nr].reading_len = strlen(rd);
                    nr++;
                }
            } else if (k < 8) {
                strcat(s, kana[rnd() % 12]);
            } else {
                strcat(s, other[rnd() % 8]);
            }
        }
        rubi_text_layout(&L, random_fonts, s, strlen(s), r, nr, NULL, NULL);
        CHECK(!overlapping_readings());
        for (int a = 0; a < L.n_rubies; a++) {
            const RubiRubyBox *b = &L.ruby[a];
            int base_x = L.x[b->first], base_end = L.x[b->first + b->count - 1] + L.w[b->first + b->count - 1];
            /* on the screen, within one reading character of its base each side */
            CHECK(b->x >= -RUBI_LAYOUT_MARGIN && b->x + b->w <= 464 + RUBI_LAYOUT_MARGIN);
            CHECK(b->x >= base_x - 8 && b->x + b->w <= base_end + 8);
            CHECK(b->x >= -RUBI_LAYOUT_MARGIN && b->x + b->w <= RUBI_LAYOUT_W - RUBI_LAYOUT_MARGIN);
            /* a base never splits across rows */
            CHECK(L.row[b->first] == L.row[b->first + b->count - 1]);
            n++;
        }
        for (int k = 1; k < L.n_chars; k++) /* rows in order, x increasing inside a row */
            CHECK(L.row[k] > L.row[k - 1] || (L.row[k] == L.row[k - 1] && L.x[k] >= L.x[k - 1] + L.w[k - 1] - 0));
        (void)n;
    }
}

static void more_than_four_rows_scrolls_with_marks(void)
{
    char s[6 * 29 * 3 + 1] = "";
    RubiFb fb = fx_fb();
    RubiCanvas c;
    RubiRect up = fx_rect(472, 10, 8, 16), down = fx_rect(472, 88, 8, 16);
    for (int i = 0; i < 6 * 29; i++)
        strcat(s, "あ");
    rubi_text_layout(&L, &fonts, s, strlen(s), NULL, 0, NULL, NULL);
    CHECK(L.n_rows == 6 && rubi_text_rows_total(&L) == 6 && L.scroll == 0);
    CHECK(rubi_text_slot(&L, 3) == 3 && rubi_text_slot(&L, 4) == -1);
    CHECK(rubi_text_follow(&L, (size_t)(5 * 29) * 3)); /* the cursor on row 5: rows 2..5 shown */
    CHECK(L.scroll == 2 && rubi_text_slot(&L, 5) == 3 && rubi_text_slot(&L, 1) == -1);
    CHECK(!rubi_text_follow(&L, (size_t)(4 * 29) * 3));
    memset(fx_shown, 0, sizeof(fx_shown));
    rubi_canvas_init(&c, &fb);
    rubi_text_draw(&L, &fonts, &c, 0, 0);
    CHECK(fx_count(&fb, up, VJO_RGB_RANK) > 0);    /* ▲: more above */
    CHECK(fx_count(&fb, down, VJO_RGB_RANK) == 0); /* nothing below */
    CHECK(rubi_text_follow(&L, 0) && L.scroll == 0);
    memset(fx_shown, 0, sizeof(fx_shown));
    rubi_text_draw(&L, &fonts, &c, 0, 0);
    CHECK(fx_count(&fb, up, VJO_RGB_RANK) == 0 && fx_count(&fb, down, VJO_RGB_RANK) > 0);
    /* rubi_text_position: Rubi's callback over the layout, by UTF-16 unit */
    {
        float x;
        uint32_t line;
        CHECK(rubi_text_position(&L, 30, &x, &line) == 0 && x == 16.0f && line == 1);
        CHECK(rubi_text_position(&L, 6 * 29, &x, &line) == -1);
    }
}

static void earlier_line_neighbours(void)
{
    const char *before = "前の行\n最後の行です", *after = "次の行の始め\n二行目", *s = "今日は学校へ行った";
    RubiFb fb = fx_fb();
    RubiCanvas c;
    rubi_text_layout(&L, &fonts, s, strlen(s), NULL, 0, before, after);
    CHECK(rubi_text_rows_total(&L) == 3 && L.n_rows == 1);
    CHECK(L.before_len == strlen("最後の行です") && L.after_len == strlen("次の行の始め"));
    CHECK(rubi_text_slot(&L, 0) == 1); /* the text between them */
    memset(fx_shown, 0, sizeof(fx_shown));
    rubi_canvas_init(&c, &fb);
    rubi_text_draw(&L, &fonts, &c, 0, 0);
    CHECK(fx_count(&fb, rubi_text_slot_rect(&L, 0), VJO_RGB_RANK) > 0);  /* dimmed */
    CHECK(fx_count(&fb, rubi_text_slot_rect(&L, 1), VJO_RGB_TEXT) > 0);  /* the text */
    CHECK(fx_count(&fb, rubi_text_slot_rect(&L, 1), VJO_RGB_RANK) == 0);
    CHECK(fx_count(&fb, rubi_text_slot_rect(&L, 2), VJO_RGB_RANK) > 0);
}

/* The VNDB name entry design §6.3 names: its definition line has kanji the 12 px set lacks, so it is drawn at the
 * Japanese size and takes a 16 px line; a golden checksum of the panel. */
static void vndb_entry_takes_the_japanese_size(void)
{
    static const char *meanings[] = {"Haizawa Kazuki (灰沢 一樹)\nGame [PSP]\nhttps://vndb.org/c1"};
    VjoVocab v = {"一樹", "かずき", 0, meanings, 1, NULL, 0, {0}, 0, NULL};
    VjoStyled st;
    RubiBody b;
    RubiFb fb = fx_fb();
    RubiCanvas c;
    uint32_t sum;
    fonts.n_missing = 0;
    fx_entry(&st, &v, NULL, 0, NULL);
    rubi_body_clear(&b, 16, 120, 240);
    CHECK(rubi_body_add_styled(&b, &st));
    rubi_body_layout(&b, &fonts);
    CHECK(b.n_lines == 4);
    CHECK(rubi_body_line_h(&b, 0) == 17); /* 一樹 (かずき) at 16 px */
    CHECK(rubi_body_line_h(&b, 1) == 17); /* Haizawa Kazuki (灰沢 一樹): the kanji at 16 px */
    CHECK(rubi_body_line_h(&b, 2) == 13); /* Game [PSP] at 12 px */
    CHECK(rubi_body_line_h(&b, 3) == 13);
    CHECK(rubi_body_max_scroll(&b) == 0);
    memset(fx_shown, 0, sizeof(fx_shown));
    rubi_canvas_init(&c, &fb);
    rubi_body_draw(&b, &fonts, &c);
    /* the headword in Rubi's highlight, its reading in the reading colour, the definition dimmed */
    CHECK(fx_count(&fb, fx_rect(0, 120, 480, 17), VJO_RGB_HIGHLIGHT) > 0);
    CHECK(fx_count(&fb, fx_rect(0, 120, 480, 17), VJO_RGB_READING) > 0);
    CHECK(fx_count(&fb, fx_rect(0, 137, 480, 17), VJO_RGB_DIM) > 0);
    sum = fx_hash(&fb, fx_rect(0, 120, 480, 120));
    if (sum != 0x9628E7E3u)
        fprintf(stderr, "vndb entry: checksum 0x%08Xu\n", (unsigned)sum);
    CHECK(sum == 0x9628E7E3u);
    CHECK(fonts.n_missing == 0);
}

static void long_definition_scrolls_and_clips(void)
{
    static char def[6000];
    static const char *meanings[1];
    VjoVocab v = {"食べる", "たべる", 312, meanings, 1, NULL, 0, {0}, 0, NULL};
    VjoStyled st;
    RubiBody b;
    RubiFb fb = fx_fb();
    RubiCanvas c;
    int max;
    def[0] = 0;
    for (int i = 0; i < 600; i++) /* 4,800 characters: more than Rubi's body holds (VJO_BODY_UNITS, 4,096) */
        strcat(def, "to eat; ");
    meanings[0] = def;
    fx_entry(&st, &v, NULL, 0, "Jiten");
    CHECK(st.len <= VJO_BODY_UNITS);
    rubi_body_clear(&b, 16, 110, 240);
    rubi_body_add_styled(&b, &st);
    rubi_body_layout(&b, &fonts);
    max = rubi_body_max_scroll(&b);
    CHECK(b.n_lines > 30 && max > 20);
    /* Rubi clipped the definition at its body's cap and marked it: the last line ends with … */
    {
        int last = b.n_lines - 1;
        CHECK(st.text[b.line_end[last] - 1] == 0x2026);
    }
    memset(fx_shown, 0, sizeof(fx_shown));
    rubi_canvas_init(&c, &fb);
    rubi_body_draw(&b, &fonts, &c);
    CHECK(fx_count(&fb, fx_rect(472, 226, 8, 14), VJO_RGB_RANK) > 0); /* ▼ */
    CHECK(fx_count(&fb, fx_rect(472, 110, 8, 14), VJO_RGB_RANK) == 0);
    CHECK(fx_count(&fb, fx_rect(0, 240, 480, 32), VJO_RGB_DIM) == 0); /* nothing below the panel */
    CHECK(rubi_body_scroll(&b, 1000) && b.scroll == max && !rubi_body_scroll(&b, 5));
    memset(fx_shown, 0, sizeof(fx_shown));
    rubi_body_draw(&b, &fonts, &c);
    CHECK(fx_count(&fb, fx_rect(472, 110, 8, 14), VJO_RGB_RANK) > 0); /* ▲ */
    CHECK(fx_count(&fb, fx_rect(472, 226, 8, 14), VJO_RGB_RANK) == 0);
    CHECK(rubi_body_scroll(&b, -1000) && b.scroll == 0);
    /* English wraps after spaces: no line of the definition starts with a space or ends inside a word */
    for (int i = 2; i < b.n_lines - 1; i++) {
        CHECK(st.text[b.line_unit[i]] != ' ');
        CHECK(b.line_end[i] == b.line_unit[i + 1]);
        CHECK(st.text[b.line_end[i] - 1] == ' ');
    }
}

static void other_dictionaries_and_parts(void)
{
    static const char *m1[] = {"library"}, *m2[] = {"Haizawa Kazuki (灰沢 一樹)\nGame [PSP]\nhttps://vndb.org/c1"};
    VjoVocab v1 = {"図書館", "としょかん", 2104, m1, 1, NULL, 0, {0}, 0, NULL};
    VjoVocab v2 = {"一樹", "かずき", 0, m2, 1, NULL, 0, {0}, 0, NULL};
    const VjoVocab *more[1] = {&v2};
    VjoStyled st;
    RubiBody b;
    fx_entry(&st, &v1, more, 1, "Jiten");
    rubi_body_clear(&b, 16, 110, 240);
    CHECK(rubi_body_add_text(&b, "Rubi's start record was reset", VJO_RGB_ERROR, 12));
    CHECK(rubi_body_add_styled(&b, &st));
    CHECK(rubi_body_add_text(&b, "config.ini: unknown setting 'hotkey'", VJO_RGB_ERROR, 12));
    rubi_body_layout(&b, &fonts);
    /* the note, 図書館 (としょかん) #2104, library, a blank line, 一樹 (かずき), its three lines, the warning */
    CHECK(b.n_lines == 9);
    CHECK(b.line_part[0] == 0 && b.line_part[8] == 2);
    CHECK(rubi_body_line_h(&b, 3) == RUBI_BODY_BLANK_H);
    for (int i = 0; i < RUBI_BODY_MAX_PARTS; i++)
        rubi_body_add_text(&b, "x", 0, 12);
    CHECK(b.n_parts == RUBI_BODY_MAX_PARTS && !rubi_body_add_text(&b, "x", 0, 12));
    /* the line limit: exactly RUBI_BODY_MAX_LINES lines are not truncated, one more is */
    {
        static char lines[RUBI_BODY_MAX_LINES * 2];
        for (int i = 0; i < RUBI_BODY_MAX_LINES; i++) /* "x\nx\n...x": RUBI_BODY_MAX_LINES lines */
            memcpy(lines + 2 * i, "x\n", 2);
        lines[2 * RUBI_BODY_MAX_LINES - 1] = 0;
        rubi_body_clear(&b, 16, 110, 240);
        rubi_body_add_text(&b, lines, 0xFFFFFF, 12);
        rubi_body_layout(&b, &fonts);
        CHECK(b.n_lines == RUBI_BODY_MAX_LINES && !b.truncated);
        rubi_body_add_text(&b, "one more", 0xFFFFFF, 12);
        rubi_body_layout(&b, &fonts);
        CHECK(b.n_lines == RUBI_BODY_MAX_LINES && b.truncated);
    }
}

static void single_lines_and_boxes(void)
{
    RubiFb fb = fx_fb();
    RubiCanvas c;
    RubiCell cell;
    const char *longline = "Card not saved: cannot write ms0:/SEPLUGINS/rubi/anki_queue/0123456789abcdef.json (space?) "
                           "and then some more words that do not fit";
    int w;
    rubi_canvas_init(&c, &fb);
    memset(fx_shown, 0, sizeof(fx_shown));
    CHECK(rubi_run_measure(&fonts, "abc", 3, 12, NULL, NULL) == 18);
    w = rubi_run_draw(&c, &fonts, 8, 20, longline, strlen(longline), 12, VJO_RGB_TEXT, 200);
    CHECK(w <= 200 && w > 180);
    CHECK(fx_count(&fb, fx_rect(208, 0, 272, 40), VJO_RGB_TEXT) == 0); /* nothing past the room */
    /* no room even for the mark: nothing */
    memset(fx_shown, 0, sizeof(fx_shown));
    CHECK(rubi_run_draw(&c, &fonts, 8, 20, longline, strlen(longline), 12, VJO_RGB_TEXT, 5) == 0);
    CHECK(fx_count(&fb, fx_rect(0, 0, 480, 40), VJO_RGB_TEXT) == 0);
    /* a code point no font has: a box of its cell, recorded once however often it is drawn */
    fonts.n_missing = 0;
    rubi_cell(&fonts, 0x9F98, 16, &cell);
    CHECK(cell.box && cell.advance == 16 && cell.ascent == 14 && cell.descent == 2);
    rubi_cell(&fonts, 0x9F98, 16, &cell);
    rubi_cell(&fonts, 0x0E01, 12, &cell); /* Thai: narrow, a 6 px box at 12 px */
    CHECK(cell.box && cell.advance == 6);
    CHECK(fonts.n_missing == 2 && fonts.missing[0] == 0x9F98 && fonts.missing[1] == 0x0E01);
    memset(fx_shown, 0, sizeof(fx_shown));
    rubi_cell(&fonts, 0x9F98, 16, &cell);
    rubi_cell_draw(&c, &cell, 100, 50, 0xFFFFFF);
    CHECK(fx_count(&fb, fx_rect(101, 37, 14, 1), 0xFFFFFF) == 14); /* its outline: one pixel inside the cell */
    CHECK(fx_count(&fb, fx_rect(102, 38, 12, 12), 0xFFFFFF) == 0);
    /* a 12 px character the English set lacks takes the Japanese size */
    rubi_cell(&fonts, 0x7070, 12, &cell);
    CHECK(!cell.box && cell.px == 16 && cell.advance == 16);
    rubi_cell(&fonts, 'A', 12, &cell);
    CHECK(!cell.box && cell.px == 12 && cell.advance == 6);
    /* a character only the 12 px set has (♥): at the Japanese size its 12 px glyph, not a box */
    fonts.n_missing = 0;
    rubi_cell(&fonts, 0x2665, 16, &cell);
    CHECK(!cell.box && cell.px == 12 && cell.advance == 6 && fonts.n_missing == 0);
    /* at font_px_ja = 12, a 12 px span's ASCII comes from the English set, its kanji from the Japanese file */
    {
        RubiFonts f12;
        rubi_fonts_init(&f12, &fx_ja12, &fx_latin, 12);
        rubi_cell(&f12, 'A', 12, &cell);
        CHECK(cell.g.bits >= fx_latin_data && cell.g.bits < fx_latin_data + fx_latin_len);
        rubi_cell(&f12, 0x25B2, 12, &cell); /* ▲: the English set's, 6 wide, in the margin */
        CHECK(cell.advance == 6 && cell.g.bits >= fx_latin_data && cell.g.bits < fx_latin_data + fx_latin_len);
        rubi_cell(&f12, 0x7070, 12, &cell);
        CHECK(!cell.box && cell.advance == 12 && !(cell.g.bits >= fx_latin_data && cell.g.bits < fx_latin_data + fx_latin_len));
    }
    /* one font file without the other: the built-in font for everything */
    {
        RubiFonts one;
        rubi_fonts_init(&one, &fx_ja, NULL, 16);
        CHECK(rubi_fonts_builtin_only(&one));
        rubi_fonts_init(&one, NULL, &fx_latin, 16);
        CHECK(rubi_fonts_builtin_only(&one));
    }
    /* zero-width characters take no room and draw nothing */
    rubi_cell(&fonts, 0x200B, 16, &cell);
    CHECK(cell.advance == 0 && !cell.box);
    for (int i = 0; i < RUBI_MISSING_MAX + 4; i++)
        rubi_cell(&fonts, 0xE000u + (uint32_t)i, 16, &cell);
    CHECK(fonts.n_missing == RUBI_MISSING_MAX && fonts.more);
    /* the built-in font: ASCII, the stand-ins, and boxes */
    {
        RubiFonts b;
        rubi_fonts_init(&b, NULL, NULL, 16);
        CHECK(rubi_fonts_builtin_only(&b));
        CHECK(rubi_run_measure(&b, "\xE2\x80\xA6", 3, 12, NULL, NULL) == 18); /* … as "..." */
        rubi_cell(&b, 0x3042, 16, &cell);
        CHECK(cell.box && cell.advance == 6 && b.n_missing == 1);
    }
}

static void geometry_fits_the_text(void)
{
    RubiGeometry g = rubi_geometry(16, 4), one = rubi_geometry(16, 1), g14 = rubi_geometry(14, 4);
    CHECK(g.row_h == 26 && g.text_bottom == 2 + 4 * 26 && g.panel_top > g.separator_y && g.panel_bottom == 240);
    CHECK(one.text_bottom == 28 && one.panel_top < g.panel_top);
    CHECK(g14.row_h == 24);
    /* the 16 px panel under four rows holds the design's nine 12 px lines */
    CHECK((g.panel_bottom - g.panel_top) / 13 >= 9);
}

static void truncated_text(void)
{
    static char s[(RUBI_TEXT_MAX_CHARS + 20) * 3 + 1];
    s[0] = 0;
    for (int i = 0; i < RUBI_TEXT_MAX_CHARS + 10; i++)
        strcat(s, "あ");
    rubi_text_layout(&L, &fonts, s, strlen(s), NULL, 0, NULL, NULL);
    CHECK(L.truncated && L.n_chars == RUBI_TEXT_MAX_CHARS && L.len == (size_t)RUBI_TEXT_MAX_CHARS * 3);
    /* out of rows: 70 line breaks */
    s[0] = 0;
    for (int i = 0; i < 70; i++)
        strcat(s, "あ\n");
    rubi_text_layout(&L, &fonts, s, strlen(s), NULL, 0, NULL, NULL);
    CHECK(L.truncated && L.n_rows == RUBI_TEXT_MAX_ROWS && L.n_chars == 2 * RUBI_TEXT_MAX_ROWS);
    CHECK(L.len == (size_t)RUBI_TEXT_MAX_ROWS * 4);
    rubi_text_layout(&L, &fonts, NULL, 5, NULL, 0, NULL, NULL);
    CHECK(L.n_chars == 0 && L.n_rows == 1 && L.len == 0);
}

int main(void)
{
    fonts_on();
    long_kana_line_wraps_at_the_width();
    rows_break_between_phrases();
    mixed_scripts();
    readings_fit_overhang_or_space_out();
    readings_at_12_px();
    random_fonts = &fonts;
    readings_never_overlap_random();
    {
        static RubiFonts f12, f14;
        rubi_fonts_init(&f12, &fx_ja12, &fx_latin, 12);
        rubi_fonts_init(&f14, &fx_ja, &fx_latin, 14); /* no 14 px test file: boxes at 14 px, the same rule */
        random_fonts = &f12;
        readings_never_overlap_random();
        random_fonts = &f14;
        readings_never_overlap_random();
    }
    more_than_four_rows_scrolls_with_marks();
    earlier_line_neighbours();
    vndb_entry_takes_the_japanese_size();
    long_definition_scrolls_and_clips();
    other_dictionaries_and_parts();
    single_lines_and_boxes();
    geometry_fits_the_text();
    truncated_text();
    DONE();
}
