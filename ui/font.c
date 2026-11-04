/* The .rfnt reader (ui/font.h). Every field is read a byte at a time (no unaligned loads on the PSP's MIPS core) and
 * checked against the buffer before any pointer into it is kept. */
#include "font.h"

#include <string.h>

static uint32_t u16le(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

uint32_t rubi_font_checksum(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static int fail(RubiFont *f, int rc)
{
    memset(f, 0, sizeof(*f));
    return rc;
}

int rubi_font_load(RubiFont *f, const void *buf, size_t len)
{
    const uint8_t *b = (const uint8_t *)buf;
    uint32_t strikes;
    uint64_t table_end;
    if (!f)
        return RUBI_FONT_E_SHORT;
    memset(f, 0, sizeof(*f));
    if (!b || len < RUBI_FONT_HEADER)
        return RUBI_FONT_E_SHORT;
    if (memcmp(b, RUBI_FONT_MAGIC, 4) != 0)
        return RUBI_FONT_E_MAGIC;
    if (u16le(b + 4) != RUBI_FONT_VERSION || u16le(b + 6) != RUBI_FONT_HEADER || u16le(b + 10) != 0)
        return RUBI_FONT_E_VERSION;
    strikes = u16le(b + 8);
    if (strikes < 1 || strikes > RUBI_FONT_MAX_STRIKES)
        return RUBI_FONT_E_VERSION;
    table_end = RUBI_FONT_HEADER + (uint64_t)strikes * RUBI_FONT_STRIKE_BYTES;
    if (len < table_end)
        return RUBI_FONT_E_SHORT;
    if ((uint64_t)u32le(b + 12) != (uint64_t)len)
        return RUBI_FONT_E_SIZE;
    if (rubi_font_checksum(b + RUBI_FONT_HEADER, len - RUBI_FONT_HEADER) != u32le(b + 16))
        return RUBI_FONT_E_CHECKSUM;
    for (uint32_t s = 0; s < strikes; s++) {
        const uint8_t *e = b + RUBI_FONT_HEADER + (size_t)s * RUBI_FONT_STRIKE_BYTES;
        RubiStrike *k = &f->strike[s];
        uint32_t px = e[0], w = e[1], h = e[2], ascent = e[3], advance = e[4], count = u32le(e + 8);
        uint32_t index_off = u32le(e + 12), bits_off = u32le(e + 16), row_bytes = (w + 7u) / 8u, prev = 0;
        uint64_t glyph_bytes = (uint64_t)row_bytes * h;
        if (px < 1 || px > RUBI_FONT_MAX_PX || w < 1 || w > RUBI_FONT_MAX_CELL || h < 1 || h > RUBI_FONT_MAX_CELL ||
            ascent > h || advance < 1 || advance > RUBI_FONT_MAX_PX || e[5] != 0 || count < 1 || index_off % 4u)
            return fail(f, RUBI_FONT_E_STRIKE);
        /* both of the strike's regions after the strike table and inside the buffer */
        if (index_off < table_end || (uint64_t)index_off + (uint64_t)count * 4u > (uint64_t)len ||
            bits_off < table_end || (uint64_t)bits_off + (uint64_t)count * glyph_bytes > (uint64_t)len)
            return fail(f, RUBI_FONT_E_STRIKE);
        for (uint32_t i = 0; i < count; i++) {
            uint32_t cp = u32le(b + index_off + (size_t)i * 4u);
            if (cp > 0x10FFFFu || (i && cp <= prev))
                return fail(f, RUBI_FONT_E_INDEX);
            prev = cp;
        }
        k->index = b + index_off;
        k->bits = b + bits_off;
        k->count = count;
        k->first = u32le(b + index_off);
        k->glyph_bytes = (uint16_t)glyph_bytes;
        k->px = (uint8_t)px;
        k->w = (uint8_t)w;
        k->h = (uint8_t)h;
        k->ascent = (uint8_t)ascent;
        k->advance = (uint8_t)advance;
        k->row_bytes = (uint8_t)row_bytes;
    }
    f->n = (int)strikes;
    return RUBI_FONT_OK;
}

const char *rubi_font_error(int rc)
{
    switch (rc) {
    case RUBI_FONT_OK: return "ok";
    case RUBI_FONT_E_SHORT: return "too short";
    case RUBI_FONT_E_MAGIC: return "not a Rubi font";
    case RUBI_FONT_E_VERSION: return "another version";
    case RUBI_FONT_E_SIZE: return "truncated or padded";
    case RUBI_FONT_E_CHECKSUM: return "damaged";
    case RUBI_FONT_E_STRIKE: return "bad strike";
    case RUBI_FONT_E_INDEX: return "bad index";
    default: return "unknown error";
    }
}

/* The glyph number of cp in k, or -1. */
static int64_t lookup(const RubiStrike *k, uint32_t cp)
{
    uint32_t lo = 0, hi = k->count;
    if (!k->index)
        return cp >= k->first && cp - k->first < k->count ? (int64_t)(cp - k->first) : -1;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u, v = u32le(k->index + (size_t)mid * 4u);
        if (v == cp)
            return mid;
        if (v < cp)
            lo = mid + 1u;
        else
            hi = mid;
    }
    return -1;
}

static void describe(const RubiStrike *k, RubiGlyph *g)
{
    g->bits = NULL;
    g->w = k->w;
    g->h = k->h;
    g->row_bytes = k->row_bytes;
    g->ascent = k->ascent;
    g->advance = k->advance;
    g->px = k->px;
}

int rubi_font_find(const RubiFont *f, int px, uint32_t cp, RubiGlyph *g)
{
    if (!f || !g)
        return 0;
    for (int s = 0; s < f->n && s < RUBI_FONT_MAX_STRIKES; s++) {
        const RubiStrike *k = &f->strike[s];
        int64_t i;
        if (k->px != px || (i = lookup(k, cp)) < 0)
            continue;
        describe(k, g);
        g->bits = k->bits + (size_t)i * k->glyph_bytes;
        return 1;
    }
    return 0;
}

int rubi_font_metrics(const RubiFont *f, int px, RubiGlyph *g)
{
    if (!f || !g)
        return 0;
    for (int s = 0; s < f->n && s < RUBI_FONT_MAX_STRIKES; s++)
        if (f->strike[s].px == px) {
            describe(&f->strike[s], g);
            return 1;
        }
    return 0;
}

const char *rubi_font_builtin_ascii(uint32_t cp)
{
    /* What the messages and the footer use beyond ASCII (docs/fonts.md lists them). */
    static const struct {
        uint32_t cp;
        const char *ascii;
    } map[] = {
        {0x00A0, " "},   {0x00B7, "."},   {0x00D7, "x"},   {0x2010, "-"},   {0x2013, "-"},   {0x2014, "-"},
        {0x2018, "'"},   {0x2019, "'"},   {0x201C, "\""},  {0x201D, "\""},  {0x2022, "*"},   {0x2025, ".."},
        {0x2026, "..."}, {0x2190, "<"},   {0x2191, "^"},   {0x2192, ">"},   {0x2193, "v"},   {0x221A, "v"},
        {0x25A1, "#"},   {0x25B2, "^"},   {0x25B3, "^"},   {0x25B6, ">"},   {0x25BC, "v"},   {0x25C0, "<"},
        {0x25CB, "o"},   {0x3000, " "},   {0x3001, ","},   {0x3002, "."},   {0xFF5E, "~"},
    };
    for (unsigned i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (map[i].cp == cp)
            return map[i].ascii;
    return NULL;
}
