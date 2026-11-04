/* Shared by the overlay's host tests: the synthetic test fonts tools/make_font.py writes into the build directory, a
 * framebuffer, and Rubi's styled entries built as the dictionary part will build them. */
#ifndef RUBI_UI_FIXTURES_H
#define RUBI_UI_FIXTURES_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../ui/screens.h"
#include "arena.h"
#include "entries.h"
#include "styled.h"

/* Each test uses some of these. */
#define FX static __attribute__((unused))

#ifndef RUBI_TEST_FONTS
#error RUBI_TEST_FONTS: the directory tools/make_font.py test wrote
#endif

FX uint8_t *fx_ja_data, *fx_ja12_data, *fx_latin_data;
FX size_t fx_latin_len;
FX RubiFont fx_ja, fx_ja12, fx_latin;

FX uint8_t *fx_read(const char *name, size_t *len)
{
    char path[512];
    FILE *f;
    uint8_t *data;
    long n;
    snprintf(path, sizeof(path), "%s/%s", RUBI_TEST_FONTS, name);
    if (!(f = fopen(path, "rb"))) {
        fprintf(stderr, "%s: cannot open\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = (uint8_t *)malloc((size_t)n);
    if (!data || fread(data, 1, (size_t)n, f) != (size_t)n)
        exit(1);
    fclose(f);
    *len = (size_t)n;
    return data;
}

/* The test fonts, loaded once. */
FX void fx_fonts(void)
{
    size_t a, b, c;
    if (fx_ja_data)
        return;
    fx_ja_data = fx_read("test_ja16.rfnt", &a);
    fx_ja12_data = fx_read("test_ja12.rfnt", &c);
    fx_latin_data = fx_read("test_latin.rfnt", &b);
    fx_latin_len = b;
    if (rubi_font_load(&fx_ja, fx_ja_data, a) || rubi_font_load(&fx_latin, fx_latin_data, b) ||
        rubi_font_load(&fx_ja12, fx_ja12_data, c)) {
        fprintf(stderr, "the test fonts do not load\n");
        exit(1);
    }
}

FX RubiRect fx_rect(int x, int y, int w, int h)
{
    RubiRect r;
    r.x = x, r.y = y, r.w = w, r.h = h;
    return r;
}

/* A VjoRuby over the n-th occurrence of base in s. */
FX VjoRuby fx_ruby(const char *s, const char *base, int nth, const char *reading)
{
    VjoRuby r;
    const char *p = s;
    for (int i = 0; i <= nth && p; i++)
        p = strstr(i ? p + 1 : p, base);
    if (!p) {
        fprintf(stderr, "no %s in %s\n", base, s);
        exit(1);
    }
    r.start = (size_t)(p - s);
    r.end = r.start + strlen(base);
    r.reading = reading;
    r.reading_len = strlen(reading);
    return r;
}

/* Rubi's styled entry for one word (and the other dictionaries' entries in `more`), as vjo_styled_entry builds it. */
FX uint8_t fx_arena_mem[64 * 1024];
FX void fx_entry(VjoStyled *out, const VjoVocab *v, const VjoVocab **more, int n_more, const char *source)
{
    static VjoEntry e;
    VjoEntryList l;
    VjoArena a;
    memset(&e, 0, sizeof(e));
    e.vocab = v;
    e.pos16 = e.hl_start = e.hl_end = -1;
    memset(&l, 0, sizeof(l));
    l.header = v->spelling;
    l.entries = &e;
    l.n_entries = 1;
    l.source = source;
    l.more = more;
    l.n_more = n_more;
    vjo_arena_init(&a, fx_arena_mem, sizeof(fx_arena_mem));
    if (vjo_styled_init(out, &a, VJO_BODY_UNITS, VJO_BODY_SPANS) != 0)
        exit(1);
    vjo_styled_entry(out, &l, 0, 16, 12, 0, 1);
}

/* A 480 x 272 8888 framebuffer (stride 512, as games give it) and a backup of the same frame. */
FX uint32_t fx_shown[512 * 272], fx_backup_px[480 * 272];
FX RubiFb fx_fb(void)
{
    RubiFb fb = {fx_shown, 480, 272, 512, RUBI_PIX_8888};
    return fb;
}
FX RubiFb fx_backup(void)
{
    RubiFb fb = {fx_backup_px, 480, 272, 480, RUBI_PIX_8888};
    for (int i = 0; i < 480 * 272; i++)
        fx_backup_px[i] = 0xFF000000u | (uint32_t)(i * 2654435761u >> 8);
    return fb;
}

/* FNV-1a of a rectangle's pixels (RGB). */
FX uint32_t fx_hash(const RubiFb *fb, RubiRect r)
{
    uint32_t h = 2166136261u;
    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++) {
            uint32_t v = rubi_pixel_rgb(fb->format, rubi_get_pixel(fb, x, y));
            for (int k = 0; k < 3; k++) {
                h ^= (v >> (8 * k)) & 255u;
                h *= 16777619u;
            }
        }
    return h;
}

/* Pixels of r drawn in rgb. */
FX int fx_count(const RubiFb *fb, RubiRect r, uint32_t rgb)
{
    int n = 0;
    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++)
            n += rubi_pixel_rgb(fb->format, rubi_get_pixel(fb, x, y)) == rgb;
    return n;
}
#endif
