/* A sample overlay at 480 x 272, for a look (docs/overlay.md): a synthetic game frame (no screenshot), the text with
 * readings, Rubi's styled entry for 図書館 with a VNDB name after it, the status line and the footer, written as PPM
 * files (never committed). With the release fonts (tools/make_font.py build) it shows what the PSP will; the host
 * tests run it on the synthetic test fonts.
 *
 *   overlay_sample FONT_DIR OUT_PREFIX [ja_file latin_file]
 * writes OUT_PREFIX_reading.ppm, _scrolled.ppm, _box.ppm, _message.ppm, _band.ppm (and returns 0 when every state drew). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ui/screens.h"
#include "entries.h"
#include "styled.h"

static uint32_t frame[480 * 272], shown[512 * 272];

static uint8_t *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d;
    long n;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = (uint8_t *)malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(d);
        return NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return d;
}

static int write_ppm(const RubiFb *fb, const char *prefix, const char *name)
{
    char path[512];
    FILE *f;
    snprintf(path, sizeof(path), "%s_%s.ppm", prefix, name);
    if (!(f = fopen(path, "wb")))
        return -1;
    fprintf(f, "P6\n%d %d\n255\n", fb->width, fb->height);
    for (int y = 0; y < fb->height; y++)
        for (int x = 0; x < fb->width; x++) {
            uint32_t rgb = rubi_pixel_rgb(fb->format, rubi_get_pixel(fb, x, y));
            fputc((int)(rgb >> 16 & 255), f);
            fputc((int)(rgb >> 8 & 255), f);
            fputc((int)(rgb & 255), f);
        }
    fclose(f);
    return 0;
}

/* A made-up game frame: a sky, hills, a character's silhouette and a dialogue box with lines of "text". */
static void game_frame(void)
{
    for (int y = 0; y < 272; y++)
        for (int x = 0; x < 480; x++) {
            uint32_t r = 90 + y / 3, g = 140 + y / 4, b = 220 - y / 3;
            if (y > 150 + (x % 120 < 60 ? x % 60 : 60 - x % 60) / 3)
                r = 60, g = 140 - (uint32_t)(y - 150) / 2, b = 70;
            if ((x - 330) * (x - 330) + (y - 95) * (y - 95) < 900 || (x > 300 && x < 360 && y > 120 && y < 200))
                r = 240, g = 190, b = 170;
            if (y > 190 && y < 262 && x > 10 && x < 470) {
                r = 20, g = 30, b = 70;
                if ((y - 202) % 18 < 12 && x > 24 && x < 440 && (x / 14) % 5 != 4)
                    r = 235, g = 235, b = 235;
            }
            frame[y * 480 + x] = rubi_pixel(RUBI_PIX_8888, r << 16 | g << 8 | b);
        }
}

/* A byte range of s for a VjoRuby: the n-th occurrence of base. */
static VjoRuby ruby(const char *s, const char *base, int nth, const char *reading)
{
    VjoRuby r;
    const char *p = s;
    for (int i = 0; i <= nth; i++) {
        p = strstr(i ? p + 1 : p, base);
        if (!p) {
            fprintf(stderr, "no %s in the sample\n", base);
            exit(2);
        }
    }
    r.start = (size_t)(p - s);
    r.end = r.start + strlen(base);
    r.reading = reading;
    r.reading_len = strlen(reading);
    return r;
}

int main(int argc, char **argv)
{
    static const char text[] = "今日は学校へ行って、それから図書館で本を読みました。「東京に行きたい」と彼女は言った。"
                               "承りました、と一樹は小さく笑う。";
    static uint8_t arena_mem[64 * 1024];
    static RubiScreen scr;
    static RubiNav nav;
    static uint8_t band[32 * 1024];
    VjoRuby rubies[14];
    size_t ja_len = 0, la_len = 0;
    uint8_t *ja_data, *la_data;
    RubiFont ja, latin;
    RubiFb fb = {shown, 480, 272, 512, RUBI_PIX_8888}, backup = {frame, 480, 272, 480, RUBI_PIX_8888};
    char path[512];
    const char *dir = argc > 1 ? argv[1] : ".", *prefix = argc > 2 ? argv[2] : "overlay_sample";
    const char *ja_name = argc > 3 ? argv[3] : "rubi_ja16.rfnt", *la_name = argc > 4 ? argv[4] : "rubi_latin.rfnt";
    VjoArena arena;
    VjoStyled body;
    static const char *meanings1[] = {"library",
                                      "図=map; drawing; plan; extraordinary\n書=write\n館=building; mansion; large "
                                      "building; palace"};
    static const char *meanings2[] = {"Haizawa Kazuki (灰沢 一樹)\nGame [PSP]\nhttps://vndb.org/c1"};
    static VjoVocab v1, v2;
    static const VjoVocab *more[1];
    static VjoEntry entries[1];
    VjoEntryList list;
    RubiNavConfig cfg = {1, 1, 1, 1, 200, 32, 0};
    RubiInput in;
    RubiNavResult res;
    int n = 0;

    snprintf(path, sizeof(path), "%s/%s", dir, ja_name);
    ja_data = slurp(path, &ja_len);
    snprintf(path, sizeof(path), "%s/%s", dir, la_name);
    la_data = slurp(path, &la_len);
    if (!ja_data || !la_data || rubi_font_load(&ja, ja_data, ja_len) || rubi_font_load(&latin, la_data, la_len)) {
        fprintf(stderr, "%s: cannot load %s and %s\n", dir, ja_name, la_name);
        return 1;
    }
    game_frame();
    memset(shown, 0, sizeof(shown));
    for (int y = 0; y < 272; y++)
        memcpy(shown + y * 512, frame + y * 480, 480 * 4);

    rubi_screen_init(&scr, &ja, &latin, 16);
    rubi_screen_footer(&scr, 1, 1, 1, "L+R");
    rubi_screen_status(&scr, RUBI_STATUS_QUEUE, "Anki queue: 3 \xC2\xB7 export on a PC or a Vita", 0);
    rubi_screen_text(&scr, text, strlen(text), NULL, NULL);
    rubies[n++] = ruby(text, "今日", 0, "きょう");
    rubies[n++] = ruby(text, "学校", 0, "がっこう");
    rubies[n++] = ruby(text, "行", 0, "い");
    rubies[n++] = ruby(text, "図書館", 0, "としょかん");
    rubies[n++] = ruby(text, "本", 0, "ほん");
    rubies[n++] = ruby(text, "読", 0, "よ");
    rubies[n++] = ruby(text, "東京", 0, "とうきょう");
    rubies[n++] = ruby(text, "行", 1, "い");
    rubies[n++] = ruby(text, "彼女", 0, "かのじょ");
    rubies[n++] = ruby(text, "言", 0, "い");
    rubies[n++] = ruby(text, "承", 0, "うけたまわ");
    rubies[n++] = ruby(text, "一樹", 0, "かずき");
    rubies[n++] = ruby(text, "小", 0, "ちい");
    rubies[n++] = ruby(text, "笑", 0, "わら");
    rubi_screen_rubies(&scr, rubies, n);
    {
        const char *p = strstr(text, "図書館");
        rubi_screen_highlight(&scr, (size_t)(p - text), (size_t)(p - text) + strlen("図書館"));
    }
    /* Rubi's entry: 図書館 (としょかん) #2104, its definition and kanji lines, then VNDB's 一樹 */
    v1.spelling = "図書館", v1.reading = "としょかん", v1.rank = 2104, v1.meanings = meanings1, v1.n_meanings = 2;
    v2.spelling = "一樹", v2.reading = "かずき", v2.rank = 0, v2.meanings = meanings2, v2.n_meanings = 1;
    more[0] = &v2;
    memset(entries, 0, sizeof(entries));
    entries[0].vocab = &v1;
    entries[0].hl_start = entries[0].hl_end = -1;
    entries[0].pos16 = -1;
    memset(&list, 0, sizeof(list));
    list.header = text;
    list.entries = entries;
    list.n_entries = 1;
    list.source = "Jiten";
    list.more = more;
    list.n_more = 1;
    vjo_arena_init(&arena, arena_mem, sizeof(arena_mem));
    if (vjo_styled_init(&body, &arena, VJO_BODY_UNITS, VJO_BODY_SPANS) != 0)
        return 1;
    vjo_styled_entry(&body, &list, 0, 16, 12, 0, 1);
    rubi_screen_entry(&scr, &body, NULL);
    rubi_screen_warning(&scr, "config.ini: unknown setting 'hotkey'");
    if (rubi_screen_draw(&scr, &fb, &backup) < 1 || write_ppm(&fb, prefix, "reading"))
        return 1;
    /* scrolled: the panel down two lines, the cursor on the last row */
    rubi_screen_scroll(&scr, 3);
    {
        const char *p = strstr(text, "笑");
        rubi_screen_highlight(&scr, (size_t)(p - text), (size_t)(p - text) + 3);
    }
    rubi_screen_status(&scr, RUBI_STATUS_LOOKUP, RUBI_TEXT_LOOKING_UP, 0);
    if (rubi_screen_draw(&scr, &fb, &backup) < 1 || write_ppm(&fb, prefix, "scrolled"))
        return 1;
    /* the box drawer, a corner set and the cursor moved */
    rubi_nav_begin(&nav, &cfg, 0, 0);
    memset(&in, 0, sizeof(in));
    in.lx = in.ly = 128;
    in.buttons = RUBI_BTN_CROSS; /* Cancel (○ confirms): a box read once */
    rubi_nav_frame(&nav, &in, text, strlen(text), NULL, 0, &res);
    in.buttons = 0, in.now_us = 20000;
    rubi_nav_frame(&nav, &in, text, strlen(text), NULL, 0, &res);
    in.buttons = RUBI_BTN_CIRCLE, in.now_us = 40000; /* the first corner at the centre */
    rubi_nav_frame(&nav, &in, text, strlen(text), NULL, 0, &res);
    for (int i = 0; i < 40; i++) { /* the nub pushed down and right */
        in.buttons = 0, in.lx = 250, in.ly = 220, in.now_us = 60000 + 20000u * (unsigned)i;
        rubi_nav_frame(&nav, &in, text, strlen(text), NULL, 0, &res);
    }
    rubi_screen_box(&scr, &nav.box);
    if (rubi_screen_draw(&scr, &fb, &backup) < 1 || write_ppm(&fb, prefix, "box"))
        return 1;
    rubi_screen_box(&scr, NULL);
    /* a message with the built-in font only (no font files) */
    {
        static RubiScreen msg;
        char line[RUBI_LINE_MAX];
        RubiMsgArgs a = {0};
        a.path = "SEPLUGINS/rubi/rubi_ja16.rfnt";
        rubi_screen_init(&msg, NULL, NULL, 16);
        rubi_message_text(RUBI_MSG_FONT_MISSING, &a, line, sizeof(line));
        rubi_screen_message(&msg, line, 1, 1);
        for (int y = 0; y < 272; y++)
            memcpy(shown + y * 512, frame + y * 480, 480 * 4);
        if (rubi_screen_draw(&msg, &fb, &backup) < 1 || write_ppm(&fb, prefix, "message"))
            return 1;
    }
    /* the message-only band over the frozen frame */
    {
        char line[RUBI_LINE_MAX];
        RubiMsgArgs a = {"P9", 1800, 2754, NULL, NULL};
        for (int y = 0; y < 272; y++)
            memcpy(shown + y * 512, frame + y * 480, 480 * 4);
        rubi_message_text(RUBI_MSG_OPEN_NO_MEMORY, &a, line, sizeof(line));
        if (rubi_band_show(&fb, band, sizeof(band), line) || write_ppm(&fb, prefix, "band"))
            return 1;
    }
    printf("sample: text %d rows, %d readings, %d characters; panel %d lines (scroll up to %d); missing %d\n",
           scr.text.n_rows, scr.text.n_rubies, scr.text.n_chars, scr.body.n_lines, rubi_body_max_scroll(&scr.body),
           scr.fonts.n_missing);
    for (int i = 0; i < scr.fonts.n_missing; i++)
        printf("  missing U+%04X\n", (unsigned)scr.fonts.missing[i]);
    free(ja_data);
    free(la_data);
    return 0;
}
