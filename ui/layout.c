/* The overlay's layout (ui/layout.h). */
#include "layout.h"

#include <string.h>

#include "linebreak.h" /* Rubi for Vita core/linebreak.h */
#include "utf.h"       /* Rubi for Vita core/utf.h */

#define FLAG_BASE 1u     /* in a reading's base */
#define FLAG_BREAK 2u    /* a row may break before it */
#define FLAG_NEWLINE 4u  /* '\n' */
#define FLAG_SPACE 8u    /* a space: never drawn, may hang past a row's end */
#define FLAG_KANA 16u    /* hiragana or katakana: a reading may overhang it */
#define CONTENT_W (RUBI_LAYOUT_W - 2 * RUBI_LAYOUT_MARGIN)
#define ELLIPSIS 0x2026u

/* ---- fonts and cells */
void rubi_fonts_init(RubiFonts *f, const RubiFont *ja, const RubiFont *latin, int ja_px)
{
    memset(f, 0, sizeof(*f));
    if (ja && latin && ja->n > 0 && latin->n > 0) { /* one without the other cannot lay a line out: neither */
        f->ja = ja;
        f->latin = latin;
    }
    f->ja_px = ja_px == 12 || ja_px == 14 ? ja_px : 16;
}

int rubi_fonts_builtin_only(const RubiFonts *f)
{
    return !f->ja && !f->latin;
}

static void note_missing(RubiFonts *f, uint32_t cp)
{
    for (int i = 0; i < f->n_missing; i++)
        if (f->missing[i] == cp)
            return;
    if (f->n_missing < RUBI_MISSING_MAX)
        f->missing[f->n_missing++] = cp;
    else
        f->more = 1;
}

static int zero_width(uint32_t cp)
{
    return cp == '\r' || (cp < 0x20 && cp != '\t' && cp != '\n') || (cp >= 0x7F && cp < 0xA0) ||
           (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x2028 && cp <= 0x202E) || (cp >= 0x2060 && cp <= 0x206F) ||
           cp == 0xFEFF || (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0xE0100 && cp <= 0xE01EF) ||
           (cp >= 0x0300 && cp <= 0x036F) || cp == 0x3099 || cp == 0x309A || (cp >= 0xD800 && cp <= 0xDFFF);
}

static int wide(uint32_t cp)
{
    return cp >= 0x1100 && !(cp >= 0xFF61 && cp <= 0xFFDC) && !(cp >= 0x2000 && cp <= 0x206F);
}

static int is_space(uint32_t cp)
{
    return cp == ' ' || cp == '\t' || cp == 0x3000 || cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A);
}

static int is_kana(uint32_t cp)
{
    return (cp >= 0x3041 && cp <= 0x309F) || (cp >= 0x30A0 && cp <= 0x30FF) || (cp >= 0xFF66 && cp <= 0xFF9D);
}

static int from(const RubiFont *font, int px, uint32_t cp, RubiCell *cell)
{
    if (!font || !rubi_font_find(font, px, cp, &cell->g))
        return 0;
    cell->px = px;
    cell->advance = cell->g.advance;
    cell->ascent = cell->g.ascent;
    cell->descent = cell->g.h - cell->g.ascent;
    return 1;
}

void rubi_cell(RubiFonts *f, uint32_t cp, int px, RubiCell *cell)
{
    RubiGlyph m;
    memset(cell, 0, sizeof(*cell));
    px = px < 1 ? 1 : px > RUBI_FONT_MAX_PX ? RUBI_FONT_MAX_PX : px; /* a span's size from the caller */
    if (cp == '\t')
        cp = ' ';
    if (rubi_fonts_builtin_only(f)) {
        const char *sub;
        cell->px = RUBI_FONT_BUILTIN_PX;
        cell->ascent = 7;
        cell->descent = 1;
        if (zero_width(cp) || cp == '\n')
            return;
        if (from(&rubi_font_builtin, RUBI_FONT_BUILTIN_PX, cp, cell))
            return;
        sub = rubi_font_builtin_ascii(cp);
        if (sub && sub[0] && !sub[1] && from(&rubi_font_builtin, RUBI_FONT_BUILTIN_PX, (uint8_t)sub[0], cell))
            return;
        cell->advance = 6;
        cell->box = 1;
        note_missing(f, cp);
        return;
    }
    cell->px = px;
    if (zero_width(cp) || cp == '\n') {
        if (!rubi_font_metrics(f->ja, px, &m) && !rubi_font_metrics(f->latin, px, &m))
            m.ascent = (uint8_t)(px - px / 8), m.h = (uint8_t)px;
        cell->ascent = m.ascent;
        cell->descent = m.h - m.ascent;
        return;
    }
    /* a 12 px span is English: the English set first (at font_px_ja = 12 the Japanese file has 12 px too) */
    if (px == RUBI_LAYOUT_EN_PX ? from(f->latin, px, cp, cell) || from(f->ja, px, cp, cell)
                                : from(f->ja, px, cp, cell) || from(f->latin, px, cp, cell))
        return;
    /* the English set lacks it: the Japanese size (design §6.3) */
    if (px != f->ja_px && px != RUBI_LAYOUT_RUBY_PX && from(f->ja, f->ja_px, cp, cell))
        return;
    /* the Japanese file lacks it and the English set has it (♥, −): its 12 px glyph on the same baseline */
    if (px == f->ja_px && from(f->latin, RUBI_LAYOUT_EN_PX, cp, cell))
        return;
    /* nobody has it: a box of the size's cell */
    if (!rubi_font_metrics(f->ja, px, &m) && !rubi_font_metrics(f->latin, px, &m)) {
        m.ascent = (uint8_t)(px - px / 8);
        m.h = (uint8_t)px;
    }
    cell->advance = wide(cp) ? px : (px + 1) / 2;
    cell->ascent = m.ascent;
    cell->descent = m.h - m.ascent;
    cell->box = 1;
    note_missing(f, cp);
}

void rubi_cell_draw(const RubiCanvas *c, const RubiCell *cell, int x, int baseline, uint32_t rgb)
{
    if (cell->box) {
        RubiRect r;
        r.x = x + 1;
        r.y = baseline - cell->ascent + 1;
        r.w = cell->advance - 2;
        r.h = cell->ascent + cell->descent - 2;
        rubi_outline(c, r, rgb);
    } else if (cell->g.bits) {
        rubi_glyph(c, x, baseline - cell->g.ascent, cell->g.bits, cell->g.w, cell->g.h, cell->g.row_bytes, rgb);
    }
}

/* ---- single lines */
/* The cells of a run, one call each; the built-in font's multi-character stand-ins ("...") expanded. */
typedef struct {
    RubiFonts *f;
    const char *s;
    size_t n, i;
    int px;
    const char *sub; /* the stand-in being expanded */
} RunIter;

static int run_next(RunIter *it, RubiCell *cell)
{
    for (;;) {
        uint32_t cp;
        if (it->sub && *it->sub) {
            rubi_cell(it->f, (uint8_t)*it->sub++, it->px, cell);
            return 1;
        }
        it->sub = NULL;
        if (it->i >= it->n)
            return 0;
        cp = vjo_utf8_next(it->s, it->n, &it->i);
        if (cp == '\n')
            cp = ' ';
        if (rubi_fonts_builtin_only(it->f)) {
            RubiGlyph g;
            const char *sub = rubi_font_builtin_ascii(cp);
            if (!rubi_font_find(&rubi_font_builtin, RUBI_FONT_BUILTIN_PX, cp, &g) && sub && sub[0] && sub[1]) {
                it->sub = sub;
                continue;
            }
        }
        rubi_cell(it->f, cp, it->px, cell);
        return 1;
    }
}

int rubi_run_measure(RubiFonts *f, const char *s, size_t n, int px, int *ascent, int *descent)
{
    RunIter it = {f, s, n, 0, px, NULL};
    RubiCell cell;
    int w = 0, a = 0, d = 0;
    rubi_cell(f, ' ', px, &cell);
    a = cell.ascent, d = cell.descent;
    while (s && run_next(&it, &cell)) {
        w += cell.advance;
        a = cell.ascent > a ? cell.ascent : a;
        d = cell.descent > d ? cell.descent : d;
    }
    if (ascent)
        *ascent = a;
    if (descent)
        *descent = d;
    return w;
}

int rubi_run_draw(const RubiCanvas *c, RubiFonts *f, int x, int baseline, const char *s, size_t n, int px,
                  uint32_t rgb, int max_w)
{
    RunIter it = {f, s, n, 0, px, NULL};
    RubiCell cell;
    int pen = 0, total, ell = 0;
    if (!s)
        return 0;
    total = rubi_run_measure(f, s, n, px, NULL, NULL);
    if (total > max_w) { /* room for the mark; none at all: nothing is drawn */
        ell = rubi_run_measure(f, "\xE2\x80\xA6", 3, px, NULL, NULL);
        if (ell > max_w)
            return 0;
    }
    while (run_next(&it, &cell)) {
        if (total > max_w && pen + cell.advance + ell > max_w)
            break;
        rubi_cell_draw(c, &cell, x + pen, baseline, rgb);
        pen += cell.advance;
    }
    if (total > max_w) {
        RunIter e = {f, "\xE2\x80\xA6", 3, 0, px, NULL};
        while (run_next(&e, &cell)) {
            rubi_cell_draw(c, &cell, x + pen, baseline, rgb);
            pen += cell.advance;
        }
    }
    return pen;
}

/* ---- geometry */
RubiGeometry rubi_geometry(int ja_px, int rows)
{
    RubiGeometry g;
    if (ja_px != 12 && ja_px != 14)
        ja_px = 16;
    rows = rows < 1 ? 1 : rows > RUBI_LAYOUT_ROWS ? RUBI_LAYOUT_ROWS : rows;
    g.row_h = RUBI_LAYOUT_RUBY_PX + ja_px + RUBI_LAYOUT_ROW_GAP;
    g.rows = rows;
    g.text_bottom = RUBI_LAYOUT_TOP + rows * g.row_h;
    g.separator_y = g.text_bottom + 1;
    g.panel_top = g.separator_y + 3;
    g.panel_bottom = RUBI_LAYOUT_PANEL_BOTTOM;
    return g;
}

/* ---- the text area */
static int has_before(const RubiTextLayout *L)
{
    return L->before_len > 0;
}

static int has_after(const RubiTextLayout *L)
{
    return L->after_len > 0;
}

int rubi_text_rows_total(const RubiTextLayout *L)
{
    return L->n_rows + has_before(L) + has_after(L);
}

static int shown_rows(const RubiTextLayout *L)
{
    int t = rubi_text_rows_total(L);
    return t < 1 ? 1 : t > RUBI_LAYOUT_ROWS ? RUBI_LAYOUT_ROWS : t;
}

/* The character index of byte (the first at or after it), n_chars when none. */
static int char_at(const RubiTextLayout *L, size_t byte)
{
    int lo = 0, hi = L->n_chars;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (L->byte[mid] < byte)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

/* A reading's width at 8 px. */
static int reading_width(RubiFonts *f, const VjoRuby *r)
{
    size_t i = 0;
    int w = 0;
    RubiCell cell;
    while (r->reading && i < r->reading_len) {
        rubi_cell(f, vjo_utf8_next(r->reading, r->reading_len, &i), RUBI_LAYOUT_RUBY_PX, &cell);
        w += cell.advance;
    }
    return w;
}

/* How far a reading may overhang the character k (one side of it): half of a kana of no base, else nothing. */
static int overhang_room(const RubiTextLayout *L, int k)
{
    if (k < 0 || k >= L->n_chars || (L->flags[k] & (FLAG_BASE | FLAG_NEWLINE)) || !(L->flags[k] & FLAG_KANA))
        return 0;
    return L->w[k] / 2;
}

static void map_rubies(RubiTextLayout *L, RubiFonts *f, int nr)
{
    size_t last_end = 0;
    L->n_rubies = 0;
    /* first every base, so that a reading never overhangs the start of the next one */
    for (int i = 0; i < nr && L->n_rubies < RUBI_TEXT_MAX_RUBIES; i++) {
        const VjoRuby *r = &L->rubies[i];
        int first, end, count;
        RubiRubyBox *b;
        if (r->start >= r->end || r->end > L->len || r->start < last_end || !r->reading || !r->reading_len)
            continue;
        first = char_at(L, r->start);
        end = char_at(L, r->end);
        if (first >= L->n_chars || L->byte[first] != r->start || (end < L->n_chars && L->byte[end] != r->end))
            continue; /* not on character boundaries */
        count = 0;
        while (first + count < end && !(L->flags[first + count] & FLAG_NEWLINE))
            count++; /* a base across a line break: its reading goes over the part before it */
        if (!count || count > 255)
            continue;
        last_end = r->end;
        for (int k = first; k < first + count; k++)
            L->flags[k] |= FLAG_BASE;
        b = &L->ruby[L->n_rubies++];
        memset(b, 0, sizeof(*b));
        b->first = (uint16_t)first;
        b->count = (uint16_t)count;
        b->index = (uint16_t)i;
    }
    for (int i = 0; i < L->n_rubies; i++) {
        RubiRubyBox *b = &L->ruby[i];
        int first = b->first, count = b->count, base_w = 0, widest = 0, read_w = reading_width(f, &L->rubies[b->index]);
        int extra, left = 0, right = 0, lroom, rroom;
        for (int k = first; k < first + count; k++) {
            base_w += L->w[k];
            widest = L->w[k] > widest ? L->w[k] : widest;
        }
        extra = read_w - base_w;
        for (int k = first; k < first + count; k++)
            if (L->flags[k] & FLAG_SPACE)
                base_w = CONTENT_W + 1; /* a space in a base: rows may break there, so it cannot be one cluster */
        if (read_w > CONTENT_W || base_w > CONTENT_W || (extra > 0 && widest + (extra + count - 1) / count > 255)) {
            /* wider than a row (the reading or its base), a space in its base, or wider than its characters' cells
             * (8 bits each) can be spaced to: dropped, counted for the log, rather than drawn past the screen's edge
             * or over its neighbours */
            for (int k = first; k < first + count; k++)
                L->flags[k] &= (uint8_t)~FLAG_BASE;
            L->dropped_rubies++;
            memmove(b, b + 1, (size_t)(L->n_rubies - i - 1) * sizeof(*b));
            L->n_rubies--;
            i--;
            continue;
        }
        b->w = (uint16_t)read_w;
        b->mode = RUBI_RUBY_FITS;
        b->x = (int16_t)((base_w - read_w) / 2); /* relative to the base's start until the rows are set */
        if (extra <= 0)
            continue;
        /* a row's edge (the text's start or end, a line break) has the margin's 8 px; a kana of no base, half its
         * width; anything else nothing */
        lroom = first == 0 || (L->flags[first - 1] & FLAG_NEWLINE) ? RUBI_LAYOUT_RUBY_PX : overhang_room(L, first - 1);
        rroom = first + count >= L->n_chars || (L->flags[first + count] & FLAG_NEWLINE)
                    ? RUBI_LAYOUT_RUBY_PX : overhang_room(L, first + count);
        lroom = lroom > RUBI_LAYOUT_RUBY_PX ? RUBI_LAYOUT_RUBY_PX : lroom;
        rroom = rroom > RUBI_LAYOUT_RUBY_PX ? RUBI_LAYOUT_RUBY_PX : rroom;
        if (extra <= RUBI_LAYOUT_RUBY_PX) { /* at most one reading character over: centred where both sides allow */
            left = extra / 2 < lroom ? extra / 2 : lroom;
            right = extra - left < rroom ? extra - left : rroom;
            left = extra - right < lroom ? extra - right : lroom;
        }
        if (left + right == extra) {
            b->mode = RUBI_RUBY_OVERHANG;
            b->x = (int16_t)-left;
            continue;
        }
        /* spaced out: each base character's cell widened by its share, its glyph centred in it (1:2:1) */
        b->mode = RUBI_RUBY_SPACED;
        b->x = 0;
        for (int k = 0; k < count; k++) {
            int share = extra / count + (k < extra % count), w = L->w[first + k] + share;
            L->w[first + k] = (uint8_t)(w > 255 ? 255 : w);
            L->gx[first + k] = (int16_t)(share / 2);
        }
    }
}

/* The cluster starting at character k: a reading's whole base, else the character. */
static int cluster_at(const RubiTextLayout *L, int k)
{
    if (L->flags[k] & FLAG_BASE)
        for (int i = 0; i < L->n_rubies; i++)
            if (L->ruby[i].first == k)
                return L->ruby[i].count;
    return 1;
}

/* Puts the characters on rows, breaking where the flags allow (never inside a base); a row that overflows breaks at
 * its last allowed place, else before the cluster that overflows (Rubi keeps the layout's break then). A space may
 * hang past the row's end. Returns the first character that did not get a row (n_chars when all did). */
static int break_rows(RubiTextLayout *L)
{
    int row = 0, pen = 0, start = 0, k = 0;
    while (k < L->n_chars) {
        int cluster = cluster_at(L, k), cw = 0;
        if (L->flags[k] & FLAG_NEWLINE) {
            L->x[k] = (int16_t)pen;
            L->row[k] = (uint8_t)row;
            L->row_first[row] = (uint16_t)start;
            L->row_count[row] = (uint16_t)(k + 1 - start);
            start = ++k;
            pen = 0;
            if (++row >= RUBI_TEXT_MAX_ROWS) {
                L->n_rows = row;
                return start;
            }
            continue;
        }
        for (int i = 0; i < cluster; i++)
            cw += L->w[k + i];
        if (pen + cw > CONTENT_W && k > start && !(L->flags[k] & FLAG_SPACE)) {
            int j = k;
            while (j > start && !(L->flags[j] & FLAG_BREAK))
                j--;
            if (j == start)
                j = k;
            L->row_first[row] = (uint16_t)start;
            L->row_count[row] = (uint16_t)(j - start);
            start = k = j;
            pen = 0;
            if (++row >= RUBI_TEXT_MAX_ROWS) {
                L->n_rows = row;
                return start;
            }
            continue;
        }
        for (int i = 0; i < cluster; i++) {
            L->x[k + i] = (int16_t)pen;
            L->row[k + i] = (uint8_t)row;
            pen += L->w[k + i];
        }
        k += cluster;
    }
    if (start < L->n_chars || row == 0) { /* the last row (an empty text has one empty row) */
        L->row_first[row] = (uint16_t)start;
        L->row_count[row] = (uint16_t)(L->n_chars - start);
        row++;
    }
    L->n_rows = row;
    return L->n_chars;
}

static size_t last_line(const char *s, size_t *len)
{
    size_t n = s ? strlen(s) : 0, b = n;
    while (b && s[b - 1] != '\n')
        b--;
    *len = n - b;
    return b;
}

void rubi_text_layout(RubiTextLayout *L, RubiFonts *f, const char *text, size_t len, const VjoRuby *rubies, int nr,
                      const char *before, const char *after)
{
    VjoBreakState st;
    size_t i = 0;
    uint32_t units = 0;
    memset(L, 0, sizeof(*L));
    L->ja_px = f->ja_px;
    L->row_h = rubi_geometry(f->ja_px, 1).row_h;
    L->rubies = rubies;
    if (before && *before) {
        size_t b = last_line(before, &L->before_len);
        L->before = before + b;
    }
    if (after && *after) {
        const char *nl = strchr(after, '\n');
        L->after = after;
        L->after_len = nl ? (size_t)(nl - after) : strlen(after);
    }
    L->text = text ? text : "";
    if (!text)
        len = 0;
    memset(&st, 0, sizeof(st));
    while (i < len) {
        size_t at = i;
        uint32_t cp = vjo_utf8_next(text, len, &i);
        RubiCell cell;
        int k = L->n_chars;
        if (cp == '\r')
            continue; /* not rendered, no unit (Rubi's styled.c and text_rows.c) */
        if (k >= RUBI_TEXT_MAX_CHARS || at > 0xFFFF || units > 0xFFFF) {
            L->truncated = 1;
            len = at;
            break;
        }
        L->byte[k] = (uint16_t)at;
        L->unit[k] = (uint16_t)units;
        units += (uint32_t)vjo_utf16_units(cp);
        rubi_cell(f, cp, f->ja_px, &cell);
        L->w[k] = (uint8_t)(cell.advance > 255 ? 255 : cell.advance);
        L->flags[k] = (uint8_t)((vjo_break_next(&st, cp) ? FLAG_BREAK : 0) | (cp == '\n' ? FLAG_NEWLINE : 0) |
                                (is_space(cp) ? FLAG_SPACE : 0) | (is_kana(cp) ? FLAG_KANA : 0));
        if (cp == '\n')
            memset(&st, 0, sizeof(st)); /* a line's start */
        L->n_chars++;
    }
    L->len = len;
    if (rubies && nr > 0)
        map_rubies(L, f, nr);
    for (int r = 0; r < L->n_rubies; r++) /* no row may break inside a base */
        for (int k = L->ruby[r].first + 1; k < L->ruby[r].first + L->ruby[r].count; k++)
            L->flags[k] &= (uint8_t)~FLAG_BREAK;
    {
        int cut = break_rows(L);
        if (cut < L->n_chars) { /* out of rows: the text ends with the last full one */
            L->truncated = 1;
            L->len = L->byte[cut];
            L->n_chars = cut;
            while (L->n_rubies && L->ruby[L->n_rubies - 1].first + L->ruby[L->n_rubies - 1].count > cut)
                L->n_rubies--;
        }
    }
    for (int r = 0; r < L->n_rubies; r++) {
        RubiRubyBox *b = &L->ruby[r];
        b->row = L->row[b->first];
        b->x = (int16_t)(b->x + L->x[b->first]);
    }
}

int rubi_text_row_of(const RubiTextLayout *L, size_t byte)
{
    int k = char_at(L, byte);
    if (k >= L->n_chars)
        return L->n_chars ? L->row[L->n_chars - 1] : (L->n_rows ? 0 : -1);
    return L->row[k];
}

int rubi_text_slot(const RubiTextLayout *L, int row)
{
    int ci = row + has_before(L) - L->scroll;
    return ci >= 0 && ci < shown_rows(L) ? ci : -1;
}

int rubi_text_follow(RubiTextLayout *L, size_t byte)
{
    int row = rubi_text_row_of(L, byte), total = rubi_text_rows_total(L), shown = shown_rows(L), was = L->scroll;
    int ci, lo, hi;
    if (row < 0)
        return 0;
    ci = row + has_before(L);
    /* the cursor's row, and the neighbour's row with it when it is the text's first or last and both fit */
    lo = row == 0 ? 0 : ci;
    hi = row == L->n_rows - 1 ? total - 1 : ci;
    if (hi - lo + 1 > shown)
        lo = hi = ci;
    if (lo < L->scroll)
        L->scroll = lo;
    if (hi >= L->scroll + shown)
        L->scroll = hi - shown + 1;
    if (L->scroll > total - shown)
        L->scroll = total - shown;
    if (L->scroll < 0)
        L->scroll = 0;
    return L->scroll != was;
}

RubiRect rubi_text_area(const RubiTextLayout *L)
{
    RubiRect r;
    r.x = 0;
    r.y = 0;
    r.w = RUBI_LAYOUT_W;
    r.h = RUBI_LAYOUT_TOP + shown_rows(L) * L->row_h;
    return r;
}

RubiRect rubi_text_slot_rect(const RubiTextLayout *L, int slot)
{
    RubiRect r;
    r.x = 0;
    r.y = RUBI_LAYOUT_TOP + slot * L->row_h;
    r.w = RUBI_LAYOUT_W;
    r.h = L->row_h;
    if (slot == 0) { /* the area's top margin goes with the first row */
        r.y = 0;
        r.h += RUBI_LAYOUT_TOP;
    }
    return r;
}

int rubi_text_position(void *ctx, uint32_t unit, float *x, uint32_t *line)
{
    const RubiTextLayout *L = (const RubiTextLayout *)ctx;
    int lo = 0, hi = L->n_chars;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (L->unit[mid] < unit)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo >= L->n_chars || L->unit[lo] != unit)
        return -1;
    *x = (float)L->x[lo];
    *line = L->row[lo];
    return 0;
}

/* A neighbour's row, dimmed: `before`'s end (its start cut with "…" when wider than a row) or `after`'s start. */
static void draw_neighbour(const RubiTextLayout *L, RubiFonts *f, const RubiCanvas *c, const char *s, size_t n,
                           int from_end, int baseline)
{
    int w = rubi_run_measure(f, s, n, L->ja_px, NULL, NULL), ell;
    size_t i = 0;
    if (!from_end || w <= CONTENT_W) {
        rubi_run_draw(c, f, RUBI_LAYOUT_MARGIN, baseline, s, n, L->ja_px, VJO_RGB_RANK, CONTENT_W);
        return;
    }
    ell = rubi_run_measure(f, "\xE2\x80\xA6", 3, L->ja_px, NULL, NULL);
    while (i < n && rubi_run_measure(f, s + i, n - i, L->ja_px, NULL, NULL) + ell > CONTENT_W)
        vjo_utf8_next(s, n, &i);
    rubi_run_draw(c, f, RUBI_LAYOUT_MARGIN, baseline, "\xE2\x80\xA6", 3, L->ja_px, VJO_RGB_RANK, CONTENT_W);
    rubi_run_draw(c, f, RUBI_LAYOUT_MARGIN + ell, baseline, s + i, n - i, L->ja_px, VJO_RGB_RANK, CONTENT_W - ell);
}

static void draw_mark(RubiFonts *f, const RubiCanvas *c, int up, int y_top, int y_bottom)
{
    RubiCell cell;
    rubi_cell(f, up ? 0x25B2u : 0x25BCu, RUBI_LAYOUT_EN_PX, &cell);
    rubi_cell_draw(c, &cell, RUBI_LAYOUT_W - RUBI_LAYOUT_MARGIN + (RUBI_LAYOUT_MARGIN - cell.advance) / 2,
                   up ? y_top + cell.ascent : y_bottom - cell.descent, VJO_RGB_RANK);
}

void rubi_text_draw(const RubiTextLayout *L, RubiFonts *f, const RubiCanvas *c, size_t hl_start, size_t hl_end)
{
    int shown = shown_rows(L), total = rubi_text_rows_total(L);
    RubiGlyph rm;
    int ruby_ascent = rubi_font_metrics(f->latin, RUBI_LAYOUT_RUBY_PX, &rm) ? rm.ascent : 7;
    int ja_ascent;
    RubiCell probe;
    rubi_cell(f, 0x3042, L->ja_px, &probe);
    ja_ascent = probe.ascent;
    for (int slot = 0; slot < shown; slot++) {
        int ci = L->scroll + slot, top = RUBI_LAYOUT_TOP + slot * L->row_h;
        int baseline = top + RUBI_LAYOUT_RUBY_PX + ja_ascent, row;
        RubiRect sr = rubi_text_slot_rect(L, slot);
        if (rubi_rect_empty(rubi_rect_and(sr, c->clip)))
            continue;
        if (has_before(L) && ci == 0) {
            draw_neighbour(L, f, c, L->before, L->before_len, 1, baseline);
            continue;
        }
        row = ci - has_before(L);
        if (row >= L->n_rows) {
            if (has_after(L))
                draw_neighbour(L, f, c, L->after, L->after_len, 0, baseline);
            continue;
        }
        for (int k = L->row_first[row]; k < L->row_first[row] + L->row_count[row]; k++) {
            RubiCell cell;
            size_t j = L->byte[k];
            uint32_t cp;
            if (L->flags[k] & (FLAG_NEWLINE | FLAG_SPACE))
                continue;
            cp = vjo_utf8_next(L->text, L->len, &j);
            rubi_cell(f, cp, L->ja_px, &cell);
            rubi_cell_draw(c, &cell, RUBI_LAYOUT_MARGIN + L->x[k] + L->gx[k], baseline,
                           L->byte[k] >= hl_start && L->byte[k] < hl_end ? VJO_RGB_HIGHLIGHT : VJO_RGB_TEXT);
        }
        for (int r = 0; r < L->n_rubies; r++) {
            const RubiRubyBox *b = &L->ruby[r];
            const VjoRuby *v = &L->rubies[b->index];
            if (b->row == row)
                rubi_run_draw(c, f, RUBI_LAYOUT_MARGIN + b->x, top + ruby_ascent, v->reading, v->reading_len,
                              RUBI_LAYOUT_RUBY_PX, VJO_RGB_READING, RUBI_LAYOUT_W);
        }
    }
    if (L->scroll > 0)
        draw_mark(f, c, 1, RUBI_LAYOUT_TOP + RUBI_LAYOUT_RUBY_PX, 0);
    if (L->scroll + shown < total)
        draw_mark(f, c, 0, 0, RUBI_LAYOUT_TOP + shown * L->row_h - RUBI_LAYOUT_ROW_GAP);
}

/* ---- the entry panel */
void rubi_body_clear(RubiBody *b, int ja_px, int top, int bottom)
{
    memset(b, 0, sizeof(*b));
    b->ja_px = ja_px;
    b->top = top < 0 ? 0 : top > RUBI_FB_MAX_SIDE ? RUBI_FB_MAX_SIDE : top;
    b->bottom = bottom < b->top ? b->top : bottom > RUBI_FB_MAX_SIDE ? RUBI_FB_MAX_SIDE : bottom;
}

int rubi_body_add_styled(RubiBody *b, const VjoStyled *s)
{
    if (b->n_parts >= RUBI_BODY_MAX_PARTS || !s || !s->text)
        return 0;
    memset(&b->part[b->n_parts], 0, sizeof(b->part[0]));
    b->part[b->n_parts++].styled = s;
    return 1;
}

int rubi_body_add_text(RubiBody *b, const char *utf8, uint32_t rgb, int px)
{
    if (b->n_parts >= RUBI_BODY_MAX_PARTS || !utf8)
        return 0;
    b->part[b->n_parts].styled = NULL;
    b->part[b->n_parts].utf8 = utf8;
    b->part[b->n_parts].rgb = rgb;
    b->part[b->n_parts].px = px;
    b->n_parts++;
    return 1;
}

static uint32_t part_len(const RubiBodyPart *p)
{
    if (p->styled) {
        uint32_t n = p->styled->len;
        return n > 0xFFFF ? 0xFFFF : n;
    }
    {
        size_t n = strlen(p->utf8);
        return n > 0xFFFF ? 0xFFFF : (uint32_t)n;
    }
}

/* The character at *pos of a part (advancing *pos), its colour and size. */
static uint32_t part_next(const RubiBodyPart *p, uint32_t *pos, uint32_t len, int *span, uint32_t *rgb, int *px)
{
    uint32_t at = *pos, cp;
    if (!p->styled) {
        size_t i = at;
        cp = vjo_utf8_next(p->utf8, len, &i);
        *pos = (uint32_t)i;
        *rgb = p->rgb;
        *px = p->px;
        return cp;
    }
    {
        const VjoStyled *s = p->styled;
        uint32_t u = s->text[at];
        cp = u;
        *pos = at + 1;
        if (u >= 0xD800 && u <= 0xDBFF && at + 1 < len && s->text[at + 1] >= 0xDC00 && s->text[at + 1] <= 0xDFFF) {
            cp = 0x10000u + ((u - 0xD800u) << 10) + (s->text[at + 1] - 0xDC00u);
            *pos = at + 2;
        }
        while (*span < s->n_spans && s->spans[*span].start + s->spans[*span].len <= at)
            (*span)++;
        if (*span < s->n_spans && s->spans[*span].start <= at) {
            *rgb = s->spans[*span].rgb;
            *px = s->spans[*span].px;
        } else {
            *rgb = VJO_RGB_DIM;
            *px = RUBI_LAYOUT_EN_PX;
        }
        return cp;
    }
}

/* The span index for a unit (spans are in order): the first that does not end before it. */
static int span_from(const RubiBodyPart *p, uint32_t at)
{
    int i = 0;
    if (!p->styled)
        return 0;
    while (i < p->styled->n_spans && p->styled->spans[i].start + p->styled->spans[i].len <= at)
        i++;
    return i;
}

/* The last place a line of the part starting at `from` may break in (from, to]: Rubi's core/linebreak.c. */
static uint32_t part_break(const RubiBodyPart *p, uint32_t len, uint32_t from_at, uint32_t to)
{
    if (p->styled)
        return vjo_break_last16(p->styled->text, len, from_at, to);
    return (uint32_t)vjo_break_last8(p->utf8, len, from_at, to);
}

static void add_line(RubiBody *b, RubiFonts *f, int part, uint32_t start, uint32_t end)
{
    const RubiBodyPart *p = &b->part[part];
    uint32_t pos = start, len = part_len(p), rgb;
    int span = span_from(p, start), px, a = 0, d = 0, i;
    if (b->n_lines >= RUBI_BODY_MAX_LINES) {
        b->truncated = 1;
        return;
    }
    while (pos < end) {
        RubiCell cell;
        uint32_t cp = part_next(p, &pos, len, &span, &rgb, &px);
        rubi_cell(f, cp, px, &cell);
        if (!cell.advance && cell.box == 0 && cp != ' ')
            continue;
        a = cell.ascent > a ? cell.ascent : a;
        d = cell.descent > d ? cell.descent : d;
    }
    i = b->n_lines++;
    b->line_part[i] = (uint8_t)part;
    b->line_unit[i] = (uint16_t)start;
    b->line_end[i] = (uint16_t)end;
    b->line_ascent[i] = (uint8_t)a;
    b->line_descent[i] = (uint8_t)d;
}

void rubi_body_layout(RubiBody *b, RubiFonts *f)
{
    b->n_lines = 0;
    b->truncated = 0;
    for (int part = 0; part < b->n_parts && !b->truncated; part++) {
        const RubiBodyPart *p = &b->part[part];
        uint32_t len = part_len(p), start = 0;
        while (start < len) {
            uint32_t pos = start, line_end = len, next = len, rgb;
            int pen = 0, span = span_from(p, start), px;
            if (b->n_lines >= RUBI_BODY_MAX_LINES) { /* text left that has no line */
                b->truncated = 1;
                break;
            }
            while (pos < len) {
                uint32_t q = pos, cp = part_next(p, &pos, len, &span, &rgb, &px);
                RubiCell cell;
                if (cp == '\n') {
                    line_end = q;
                    next = pos;
                    break;
                }
                rubi_cell(f, cp, px, &cell);
                if (pen + cell.advance > CONTENT_W && q > start && !is_space(cp)) {
                    uint32_t brk = part_break(p, len, start, q);
                    line_end = next = brk > start && brk <= q ? brk : q;
                    break;
                }
                pen += cell.advance;
            }
            add_line(b, f, part, start, line_end);
            start = next;
        }
    }
    if (b->scroll > rubi_body_max_scroll(b))
        b->scroll = rubi_body_max_scroll(b);
    if (b->scroll < 0)
        b->scroll = 0;
}

int rubi_body_line_h(const RubiBody *b, int i)
{
    if (i < 0 || i >= b->n_lines)
        return 0;
    if (b->line_unit[i] == b->line_end[i])
        return RUBI_BODY_BLANK_H;
    return b->line_ascent[i] + b->line_descent[i] + RUBI_LAYOUT_LINE_GAP;
}

int rubi_body_max_scroll(const RubiBody *b)
{
    int h = 0, i = b->n_lines;
    while (i > 0 && h + rubi_body_line_h(b, i - 1) <= b->bottom - b->top) {
        h += rubi_body_line_h(b, i - 1);
        i--;
    }
    return i;
}

int rubi_body_scroll(RubiBody *b, int lines)
{
    int was = b->scroll, max = rubi_body_max_scroll(b);
    int64_t to = (int64_t)b->scroll + lines;
    b->scroll = to > max ? max : to < 0 ? 0 : (int)to;
    return b->scroll != was;
}

RubiRect rubi_body_rect(const RubiBody *b)
{
    RubiRect r;
    r.x = 0;
    r.y = b->top;
    r.w = RUBI_LAYOUT_W;
    r.h = b->bottom - b->top;
    return r;
}

void rubi_body_draw(const RubiBody *b, RubiFonts *f, const RubiCanvas *c)
{
    RubiCanvas panel = *c;
    int y = b->top, i;
    rubi_canvas_clip(&panel, rubi_body_rect(b));
    for (i = b->scroll; i < b->n_lines; i++) {
        const RubiBodyPart *p = &b->part[b->line_part[i]];
        uint32_t pos = b->line_unit[i], end = b->line_end[i], len = part_len(p), rgb;
        int h = rubi_body_line_h(b, i), pen = 0, span = span_from(p, pos), px;
        if (y + h > b->bottom)
            break;
        while (pos < end) {
            RubiCell cell;
            uint32_t cp = part_next(p, &pos, len, &span, &rgb, &px);
            rubi_cell(f, cp, px, &cell);
            if (!is_space(cp))
                rubi_cell_draw(&panel, &cell, RUBI_LAYOUT_MARGIN + pen, y + b->line_ascent[i], rgb);
            pen += cell.advance;
        }
        y += h;
    }
    if (b->scroll > 0)
        draw_mark(f, c, 1, b->top, 0);
    if (i < b->n_lines || b->truncated)
        draw_mark(f, c, 0, 0, b->bottom);
}
