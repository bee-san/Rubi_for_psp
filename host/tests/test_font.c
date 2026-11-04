/* The font reader (ui/font.c) on the synthetic test fonts tools/make_font.py writes into the build directory (the
 * release fonts are never in the repository): its lookups, the built-in font, every rejection on crafted files, and a
 * mutation fuzz loop whose survivors are looked up and drawn (ASan checks every read stays inside the buffer). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "../../ui/font.h"
#include "../../ui/render.h"

#ifndef RUBI_TEST_FONTS
#error RUBI_TEST_FONTS: the directory tools/make_font.py test wrote
#endif

static uint8_t *read_file(const char *name, size_t *len)
{
    char path[512];
    FILE *f;
    uint8_t *data;
    long n;
    snprintf(path, sizeof(path), "%s/%s", RUBI_TEST_FONTS, name);
    f = fopen(path, "rb");
    if (!f) {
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

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The header's size and checksum made right again, so a crafted change reaches the check after them. */
static void reseal(uint8_t *d, size_t len)
{
    put32(d + 12, (uint32_t)len);
    put32(d + 16, rubi_font_checksum(d + RUBI_FONT_HEADER, len - RUBI_FONT_HEADER));
}

static void lookups(const uint8_t *ja_data, size_t ja_len, const uint8_t *la_data, size_t la_len)
{
    RubiFont ja, latin;
    RubiGlyph g;
    CHECK(rubi_font_load(&ja, ja_data, ja_len) == RUBI_FONT_OK);
    CHECK(rubi_font_load(&latin, la_data, la_len) == RUBI_FONT_OK);
    CHECK(ja.n == 2 && latin.n == 4);
    CHECK(ja.strike[0].px == 16 && ja.strike[0].w == 16 && ja.strike[0].h == 16 && ja.strike[0].ascent == 14);
    CHECK(ja.strike[1].px == 16 && ja.strike[1].w == 8 && ja.strike[1].advance == 8);
    CHECK(latin.strike[0].px == 12 && latin.strike[0].w == 12 && latin.strike[0].h == 12); /* the button symbols */
    CHECK(latin.strike[1].px == 12 && latin.strike[1].w == 6 && latin.strike[1].h == 12);
    CHECK(latin.strike[2].px == 8 && latin.strike[2].w == 8 && latin.strike[3].w == 4);
    CHECK(rubi_font_find(&latin, 12, 0x25CB, &g) && g.w == 12 && g.advance == 12); /* ○ at full width */
    /* 灰 (U+7070): the 16 px full-width strike, a box of the synthetic font (top row all set) */
    CHECK(rubi_font_find(&ja, 16, 0x7070, &g) && g.w == 16 && g.advance == 16 && g.bits);
    CHECK(g.bits[0] == 0xFF && g.bits[1] == 0xFF && (g.bits[2] & 0x80) && (g.bits[3] & 1));
    CHECK(rubi_font_find(&ja, 16, 'A', &g) && g.w == 8 && g.advance == 8);
    CHECK(rubi_font_find(&ja, 16, ' ', &g) && g.bits[0] == 0 && g.bits[15] == 0); /* a space is blank */
    CHECK(!rubi_font_find(&ja, 12, 'A', &g));                                      /* no 12 px strike there */
    CHECK(!rubi_font_find(&latin, 12, 0x7070, &g));     /* the 12 px set lacks kanji: the layout's fallback */
    CHECK(rubi_font_find(&latin, 12, 0x2026, &g) && g.w == 6);
    CHECK(rubi_font_find(&latin, 8, 0x304B, &g) && g.w == 8 && g.ascent == 7); /* か in the readings */
    CHECK(rubi_font_find(&latin, 8, 'a', &g) && g.w == 4);
    CHECK(!rubi_font_find(&ja, 16, 0x1F600, &g) && !rubi_font_find(&ja, 16, 0, &g));
    CHECK(!rubi_font_find(NULL, 16, 'A', &g));
    CHECK(rubi_font_metrics(&ja, 16, &g) && g.w == 16 && !g.bits);
    CHECK(!rubi_font_metrics(&ja, 8, &g));
    /* every glyph of every strike lies inside the buffer */
    for (int s = 0; s < ja.n; s++)
        CHECK(ja.strike[s].bits + (size_t)ja.strike[s].count * ja.strike[s].glyph_bytes <= ja_data + ja_len);
}

static void builtin(void)
{
    RubiGlyph g;
    int n = 0;
    for (uint32_t cp = 0; cp < 0x100; cp++)
        n += rubi_font_find(&rubi_font_builtin, RUBI_FONT_BUILTIN_PX, cp, &g);
    CHECK(n == 95);
    CHECK(rubi_font_find(&rubi_font_builtin, 8, 'A', &g) && g.w == 6 && g.h == 8 && g.ascent == 7 && g.advance == 6);
    CHECK(g.bits[0] == 0x00 && g.bits[1] == 0x60 && g.bits[4] == 0xF0); /* misc-fixed 5x8's A */
    CHECK(!rubi_font_find(&rubi_font_builtin, 8, 0x7F, &g) && !rubi_font_find(&rubi_font_builtin, 8, 0x1F, &g));
    CHECK(!rubi_font_find(&rubi_font_builtin, 16, 'A', &g));
    CHECK(!strcmp(rubi_font_builtin_ascii(0x2026), "..."));
    CHECK(!strcmp(rubi_font_builtin_ascii(0x25CB), "o") && !strcmp(rubi_font_builtin_ascii(0x00D7), "x"));
    CHECK(rubi_font_builtin_ascii(0x7070) == NULL);
}

static void rejections(const uint8_t *good, size_t len)
{
    RubiFont f;
    uint8_t *d = (uint8_t *)malloc(len + 16);
    const uint8_t *strike0 = good + RUBI_FONT_HEADER;
    /* the last strike's bitmaps end the file: one glyph more runs past it */
    const uint32_t last = RUBI_FONT_HEADER + RUBI_FONT_STRIKE_BYTES * ((uint32_t)good[8] - 1u);
    uint32_t index_off = get32(strike0 + 12), bits_off = get32(strike0 + 16), count = get32(strike0 + 8);
    uint32_t last_count = get32(good + last + 8);
    struct {
        const char *what;
        int rc;
    } r;
#define CRAFT(label, expect, edit)                                                                                     \
    do {                                                                                                               \
        size_t n = len;                                                                                                \
        memcpy(d, good, len);                                                                                          \
        edit;                                                                                                          \
        r.what = label;                                                                                                \
        r.rc = rubi_font_load(&f, d, n);                                                                               \
        if (r.rc != (expect))                                                                                          \
            fprintf(stderr, "%s: %d (%s), expected %d\n", r.what, r.rc, rubi_font_error(r.rc), (expect));             \
        CHECK(r.rc == (expect) && f.n == 0);                                                                           \
    } while (0)
    CRAFT("empty", RUBI_FONT_E_SHORT, n = 0);
    CRAFT("header only", RUBI_FONT_E_SHORT, n = RUBI_FONT_HEADER - 1);
    CRAFT("magic", RUBI_FONT_E_MAGIC, d[0] = 'X');
    CRAFT("version", RUBI_FONT_E_VERSION, d[4] = 2);
    CRAFT("header size", RUBI_FONT_E_VERSION, d[6] = 31);
    CRAFT("no strikes", RUBI_FONT_E_VERSION, d[8] = 0);
    CRAFT("nine strikes", RUBI_FONT_E_VERSION, d[8] = 9);
    CRAFT("flags", RUBI_FONT_E_VERSION, d[10] = 1);
    CRAFT("truncated", RUBI_FONT_E_SIZE, n = len - 1);
    CRAFT("padded", RUBI_FONT_E_SIZE, (d[len] = 0, n = len + 1));
    CRAFT("damaged byte", RUBI_FONT_E_CHECKSUM, d[len - 3] ^= 0x40);
    CRAFT("cell width 0", RUBI_FONT_E_STRIKE, (d[RUBI_FONT_HEADER + 1] = 0, reseal(d, n)));
    CRAFT("cell width 33", RUBI_FONT_E_STRIKE, (d[RUBI_FONT_HEADER + 1] = 33, reseal(d, n)));
    CRAFT("cell height 33", RUBI_FONT_E_STRIKE, (d[RUBI_FONT_HEADER + 2] = 33, reseal(d, n)));
    CRAFT("ascent over height", RUBI_FONT_E_STRIKE, (d[RUBI_FONT_HEADER + 3] = 17, reseal(d, n)));
    CRAFT("advance 0", RUBI_FONT_E_STRIKE, (d[RUBI_FONT_HEADER + 4] = 0, reseal(d, n)));
    CRAFT("px 0", RUBI_FONT_E_STRIKE, (d[RUBI_FONT_HEADER] = 0, reseal(d, n)));
    CRAFT("strike flags", RUBI_FONT_E_STRIKE, (d[RUBI_FONT_HEADER + 5] = 1, reseal(d, n)));
    CRAFT("no glyphs", RUBI_FONT_E_STRIKE, (put32(d + RUBI_FONT_HEADER + 8, 0), reseal(d, n)));
    CRAFT("one glyph too many", RUBI_FONT_E_STRIKE, (put32(d + last + 8, last_count + 1), reseal(d, n)));
    CRAFT("count overflowing 32 bits", RUBI_FONT_E_STRIKE,
          (put32(d + RUBI_FONT_HEADER + 8, 0x40000001u), reseal(d, n)));
    CRAFT("index past the end", RUBI_FONT_E_STRIKE, (put32(d + RUBI_FONT_HEADER + 12, (uint32_t)len), reseal(d, n)));
    CRAFT("index in the header", RUBI_FONT_E_STRIKE, (put32(d + RUBI_FONT_HEADER + 12, 16), reseal(d, n)));
    CRAFT("index misaligned", RUBI_FONT_E_STRIKE, (put32(d + RUBI_FONT_HEADER + 12, index_off + 2), reseal(d, n)));
    CRAFT("bitmaps past the end", RUBI_FONT_E_STRIKE,
          (put32(d + RUBI_FONT_HEADER + 16, bits_off + 0x7FFFFFF0u), reseal(d, n)));
    CRAFT("bitmaps wrapping 32 bits", RUBI_FONT_E_STRIKE,
          (put32(d + RUBI_FONT_HEADER + 16, 0xFFFFFFF0u), reseal(d, n)));
    CRAFT("index out of order", RUBI_FONT_E_INDEX,
          (put32(d + index_off + 4, get32(d + index_off)), reseal(d, n)));
    CRAFT("code point past U+10FFFF", RUBI_FONT_E_INDEX,
          (put32(d + index_off + 4 * (count - 1), 0x110000u), reseal(d, n)));
#undef CRAFT
    CHECK(rubi_font_load(&f, NULL, len) == RUBI_FONT_E_SHORT);
    CHECK(rubi_font_load(&f, good, len) == RUBI_FONT_OK);
    CHECK(!strcmp(rubi_font_error(RUBI_FONT_E_CHECKSUM), "damaged"));
    free(d);
}

static uint32_t rng = 0x12345678u;
static uint32_t next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

/* Mutations of a valid file: random bytes (resealed half the time, so the structural checks are reached), a strike
 * field set to an edge value, a truncation or an extension. Every accepted file is looked up and drawn. */
static void fuzz(const uint8_t *good, size_t len, int rounds)
{
    static uint32_t px[64 * 32];
    uint8_t *d = (uint8_t *)malloc(len + 64);
    int accepted = 0, rejected = 0;
    RubiFb fb;
    RubiCanvas c;
    fb.pixels = px, fb.width = 64, fb.height = 32, fb.stride = 64, fb.format = RUBI_PIX_8888;
    rubi_canvas_init(&c, &fb);
    for (int round = 0; round < rounds; round++) {
        size_t n = len;
        RubiFont f;
        int strikes = good[8];
        memcpy(d, good, len);
        switch (next() % 4) {
        case 0: /* bytes anywhere */
            for (int k = 1 + (int)(next() % 8); k > 0; k--)
                d[next() % n] = (uint8_t)next();
            break;
        case 1: { /* a strike's field */
            uint8_t *e = d + RUBI_FONT_HEADER + RUBI_FONT_STRIKE_BYTES * (next() % (uint32_t)strikes);
            static const uint32_t edges[] = {0, 1, 2, 3, 4, 31, 32, 33, 64, 65, 255, 0x7FFFFFFFu, 0x80000000u,
                                             0xFFFFFFFCu, 0xFFFFFFFFu};
            uint32_t v = edges[next() % (sizeof(edges) / sizeof(edges[0]))];
            int field = (int)(next() % 8);
            if (field < 5)
                e[field] = (uint8_t)v;
            else
                put32(e + 8 + 4 * (field - 5), v);
            break;
        }
        case 2: /* truncated */
            n = next() % len;
            break;
        default: /* extended with garbage */
            n = len + 1 + next() % 63;
            for (size_t i = len; i < n; i++)
                d[i] = (uint8_t)next();
            break;
        }
        if (n >= RUBI_FONT_HEADER && next() % 2)
            reseal(d, n);
        if (rubi_font_load(&f, d, n) != RUBI_FONT_OK) {
            rejected++;
            CHECK(f.n == 0);
            continue;
        }
        accepted++;
        for (int s = 0; s < f.n; s++) { /* everything a lookup can reach is inside the buffer */
            const RubiStrike *k = &f.strike[s];
            CHECK(k->index >= d && k->index + (size_t)k->count * 4u <= d + n);
            CHECK(k->bits >= d && k->bits + (size_t)k->count * k->glyph_bytes <= d + n);
        }
        for (int k = 0; k < 64; k++) {
            RubiGlyph g;
            uint32_t cp = k < 32 ? get32(d + get32(d + RUBI_FONT_HEADER + 12) % (uint32_t)(n - 3)) : next() % 0x11000u;
            int size = (int)(next() % 20);
            if (rubi_font_find(&f, size, cp, &g))
                rubi_glyph(&c, (int)(next() % 80) - 8, (int)(next() % 48) - 8, g.bits, g.w, g.h, g.row_bytes,
                           0xFFFFFF);
        }
    }
    printf("fuzz: %d rounds, %d accepted, %d rejected\n", rounds, accepted, rejected);
    CHECK(accepted > 0 && rejected > 0);
    free(d);
}

int main(void)
{
    size_t ja_len, la_len;
    uint8_t *ja = read_file("test_ja16.rfnt", &ja_len), *la = read_file("test_latin.rfnt", &la_len);
    lookups(ja, ja_len, la, la_len);
    builtin();
    rejections(ja, ja_len);
    rejections(la, la_len);
    fuzz(ja, ja_len, 4000);
    fuzz(la, la_len, 4000);
    free(ja);
    free(la);
    DONE();
}
