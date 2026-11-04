/* The overlay's layout at 480 x 272 (docs/design.md §6.4, docs/overlay.md): the text area (rows of an 8 px readings
 * row over a Japanese row, about 29 characters a row at 16 px, four rows shown), the entry panel drawing Rubi for
 * Vita's vjo_styled_entry output from its spans, single-line runs for the status line and the footer, and the glyph
 * choice behind all of them. Platform-neutral: no allocation, no PSP call; every buffer is the caller's (the structs
 * below are fixed-size and hold no pointer into memory of their own).
 *
 * Glyphs. A character is drawn at the size its span asks for from the fonts that have that size: the Japanese file at
 * ja_px, the English set (rubi_latin.rfnt) at 12 px, the readings at 8 px. A 12 px character the English set lacks
 * (the Japanese of a definition, such as VNDB's "Haizawa Kazuki (灰沢 一樹)") is drawn at the Japanese size, and its
 * line takes that height, as the kanji lines mix 16 px kanji with 12 px English. A character no font has is drawn as
 * a box and recorded once in RubiFonts.missing for the log. Without any font file (a message only), the built-in
 * 6 x 8 ASCII font draws everything, with its ASCII stand-ins for the few symbols the messages use.
 *
 * Readings (the owner's request; Rubi for Vita has none over its text). A reading is centred over its word (a VjoRuby
 * range). One wider than its base by at most one reading character (8 px) overhangs: onto a neighbouring kana of the
 * same row that is in no reading's base, by at most half of that kana on each side, or onto the 8 px margin at a
 * row's start or end; otherwise the base is spaced out to the reading's width (the space spread 1:2:1 around its
 * characters). So no two readings ever overlap. A reading wider than a row, one whose base is wider than a row or
 * holds a space, and one too wide for its base's cells to be spaced to are left out (RubiTextLayout.dropped_rubies,
 * for the log). Line breaks follow Rubi's core/linebreak.c (vjo_break_next), never inside a reading's base. */
#ifndef RUBI_UI_LAYOUT_H
#define RUBI_UI_LAYOUT_H
#include <stddef.h>
#include <stdint.h>
#include "font.h"
#include "render.h"
#include "furigana.h" /* VjoRuby (Rubi for Vita core/furigana.h) */
#include "styled.h"   /* VjoStyled, VJO_RGB_* (Rubi for Vita core/styled.h) */

/* ---- the screen's areas (16 px Japanese; docs/overlay.md has the other sizes) */
#define RUBI_LAYOUT_W 480
#define RUBI_LAYOUT_H 272
#define RUBI_LAYOUT_MARGIN 8         /* left and right; the text and the panel are 464 px wide */
#define RUBI_LAYOUT_TOP 2            /* above the first readings row */
#define RUBI_LAYOUT_ROWS 4           /* text rows shown at once */
#define RUBI_LAYOUT_ROW_GAP 2        /* below each Japanese row */
#define RUBI_LAYOUT_RUBY_PX 8
#define RUBI_LAYOUT_EN_PX 12
#define RUBI_LAYOUT_STATUS_Y 243     /* the status line's top (12 px) */
#define RUBI_LAYOUT_FOOTER_Y 258     /* the footer's top (12 px) */
#define RUBI_LAYOUT_PANEL_BOTTOM 240 /* the entry panel ends above the status line */
#define RUBI_LAYOUT_LINE_GAP 1       /* below each line of the panel */

/* Rubi for Vita's colours (core/styled.h) and the overlay's own. */
#define RUBI_RGB_BAND 0x08080Au      /* Rubi's bands: 0.03, 0.03, 0.04 */
#define RUBI_RGB_SEPARATOR 0x4C4C4Cu /* Rubi's separator: white at 0.3 over black */
#define RUBI_DIM_PANEL 26            /* the game behind the overlay: Rubi's panel, black at 0.9 (keep 26 / 256) */
#define RUBI_DIM_REGION 166          /* behind the box drawer: Rubi's region layer, black at 0.35 */

/* ---- fonts and glyphs */
#define RUBI_MISSING_MAX 16
typedef struct {
    const RubiFont *ja;    /* rubi_ja16.rfnt (or 14, 12), loaded; NULL without it */
    const RubiFont *latin; /* rubi_latin.rfnt; NULL without it */
    int ja_px;             /* 16, 14 or 12 */
    /* The code points drawn as boxes since the caller last cleared them, each once, for the log; `more` when there
     * were others. */
    uint32_t missing[RUBI_MISSING_MAX];
    int n_missing, more;
} RubiFonts;

/* fonts with the two files: both, or (one of them NULL or empty) neither: then the built-in font draws everything. */
void rubi_fonts_init(RubiFonts *f, const RubiFont *ja, const RubiFont *latin, int ja_px);
/* 1 when neither file is there: everything is drawn with the built-in font. */
int rubi_fonts_builtin_only(const RubiFonts *f);

/* What draws a character: its glyph (bits NULL for a box or nothing), the size it is drawn at (the English set's
 * fallback: the Japanese size), its advance and its vertical metrics. */
typedef struct {
    RubiGlyph g;
    int px;      /* the size drawn at */
    int advance; /* 0: not drawn (CR, zero-width characters) */
    int ascent, descent;
    int box;     /* no font has it: a box of the cell is drawn */
} RubiCell;
/* The cell of cp asked for at px. Records a box's code point in f->missing. */
void rubi_cell(RubiFonts *f, uint32_t cp, int px, RubiCell *cell);
/* Draws the cell with its pen at (x, baseline) in rgb. */
void rubi_cell_draw(const RubiCanvas *c, const RubiCell *cell, int x, int baseline, uint32_t rgb);

/* ---- single lines: the status line, the footer, messages */
/* The advance of n bytes of UTF-8 at px, and the line's ascent and descent (either may be NULL). */
int rubi_run_measure(RubiFonts *f, const char *s, size_t n, int px, int *ascent, int *descent);
/* Draws them with the pen at (x, baseline), at most max_w wide: what does not fit is cut at a whole character and
 * ends with "…" (or the built-in font's "..."). Returns the advance drawn. */
int rubi_run_draw(const RubiCanvas *c, RubiFonts *f, int x, int baseline, const char *s, size_t n, int px,
                  uint32_t rgb, int max_w);

/* ---- the text area */
#define RUBI_TEXT_MAX_CHARS 1024 /* laid out (a PSP text box is under 200; a whole-screen read a few hundred) */
#define RUBI_TEXT_MAX_ROWS 64
#define RUBI_TEXT_MAX_RUBIES 256

enum { RUBI_RUBY_FITS = 0, RUBI_RUBY_OVERHANG = 1, RUBI_RUBY_SPACED = 2 };

typedef struct {
    uint16_t first, count; /* its base's characters */
    int16_t x;             /* the reading's left edge, content x (0 = the left margin's end) */
    uint16_t w;            /* the reading's width */
    uint8_t row, mode;     /* RUBI_RUBY_* */
    uint16_t index;        /* in the caller's VjoRuby array */
} RubiRubyBox;

typedef struct {
    const char *text; /* the caller's; kept, not copied */
    size_t len;       /* the bytes laid out (the whole text, or up to RUBI_TEXT_MAX_CHARS characters) */
    int truncated;    /* the text had more characters than that */
    int ja_px, row_h; /* row_h: readings + Japanese + gap */
    int n_chars, n_rows, n_rubies;
    int dropped_rubies; /* readings left out: wider than a row, or than their base can be spaced to (for the log) */
    int scroll;       /* the first text row shown */
    /* per character, in reading order (a CR has none) */
    uint16_t byte[RUBI_TEXT_MAX_CHARS], unit[RUBI_TEXT_MAX_CHARS];
    int16_t x[RUBI_TEXT_MAX_CHARS];   /* content x of its cell */
    uint8_t row[RUBI_TEXT_MAX_CHARS]; /* its row */
    uint8_t w[RUBI_TEXT_MAX_CHARS];   /* its advance, spacing included */
    int16_t gx[RUBI_TEXT_MAX_CHARS];  /* where its glyph is drawn inside the cell (a spaced base's offset) */
    uint8_t flags[RUBI_TEXT_MAX_CHARS];
    uint16_t row_first[RUBI_TEXT_MAX_ROWS], row_count[RUBI_TEXT_MAX_ROWS];
    RubiRubyBox ruby[RUBI_TEXT_MAX_RUBIES];
    const VjoRuby *rubies; /* the caller's readings (sorted byte ranges of text, readings in their own memory) */
    /* the earlier-line view's neighbours (design §6.4): one dimmed row each, the caller's text; NULL for none */
    const char *before, *after;
    size_t before_len, after_len;
} RubiTextLayout;

/* Lays text[0, len) out at the fonts' Japanese size, with nr readings (sorted, non-overlapping byte ranges of text;
 * others are skipped). The row of the earlier-line view's neighbours: `before`'s last row and `after`'s first (NULL
 * or empty: none). Scroll is reset to the top. */
void rubi_text_layout(RubiTextLayout *L, RubiFonts *f, const char *text, size_t len, const VjoRuby *rubies, int nr,
                      const char *before, const char *after);
/* The rows the area shows: the text's, plus one for each neighbour. */
int rubi_text_rows_total(const RubiTextLayout *L);
/* Scrolls so that the row of the character at `byte` is shown (and, at the text's top or bottom, its neighbour's).
 * Returns 1 when the scroll changed. */
int rubi_text_follow(RubiTextLayout *L, size_t byte);
/* The text row of the character at byte (or the one after it), -1 when it is not laid out. */
int rubi_text_row_of(const RubiTextLayout *L, size_t byte);
/* The screen row (0..RUBI_LAYOUT_ROWS-1) a text row is shown on now, -1 when it is scrolled away. */
int rubi_text_slot(const RubiTextLayout *L, int row);
/* The area's rectangle on the screen, and a screen row's (its readings and its Japanese row). */
RubiRect rubi_text_area(const RubiTextLayout *L);
RubiRect rubi_text_slot_rect(const RubiTextLayout *L, int slot);
/* Rubi for Vita's core/text_rows.h position callback over this layout: unit is a UTF-16 index of text, *x its cell's
 * content x and *line its row. ctx: the RubiTextLayout. */
int rubi_text_position(void *ctx, uint32_t unit, float *x, uint32_t *line);
/* Draws the shown rows inside the canvas's clip: the neighbours dimmed (VJO_RGB_RANK), the text in VJO_RGB_TEXT and
 * bytes [hl_start, hl_end) in VJO_RGB_HIGHLIGHT, the readings in VJO_RGB_READING, and the more-above / more-below
 * marks (▲ ▼) in the right margin. */
void rubi_text_draw(const RubiTextLayout *L, RubiFonts *f, const RubiCanvas *c, size_t hl_start, size_t hl_end);

/* ---- the entry panel: Rubi's styled entry, with notes before it and warnings after it */
#define RUBI_BODY_MAX_PARTS 12
#define RUBI_BODY_MAX_LINES 256

typedef struct {
    const VjoStyled *styled; /* the caller's vjo_styled_entry output (UTF-16 and spans), or NULL */
    const char *utf8;        /* or a UTF-8 line in one colour and size */
    uint32_t rgb;
    int px;
} RubiBodyPart;

typedef struct {
    RubiBodyPart part[RUBI_BODY_MAX_PARTS];
    int n_parts;
    int ja_px, top, bottom;   /* the panel's rows on the screen */
    int n_lines, scroll;      /* scroll: the first line shown */
    int truncated;            /* more lines than RUBI_BODY_MAX_LINES: those past it are not kept (▼ stays drawn) */
    uint8_t line_part[RUBI_BODY_MAX_LINES];
    uint16_t line_unit[RUBI_BODY_MAX_LINES];  /* where it starts in its part: a UTF-16 unit or a UTF-8 byte */
    uint16_t line_end[RUBI_BODY_MAX_LINES];   /* where it ends (its break or the part's end) */
    uint8_t line_ascent[RUBI_BODY_MAX_LINES], line_descent[RUBI_BODY_MAX_LINES];
} RubiBody;

void rubi_body_clear(RubiBody *b, int ja_px, int top, int bottom);
/* Appends a part (each starts a new line). 0 when the body is full. */
int rubi_body_add_styled(RubiBody *b, const VjoStyled *s);
int rubi_body_add_text(RubiBody *b, const char *utf8, uint32_t rgb, int px);
/* Lays the parts out in the panel's width; keeps the scroll in range. */
void rubi_body_layout(RubiBody *b, RubiFonts *f);
/* The most the panel can scroll, and a scroll by `lines` (negative: up). Returns 1 when the scroll changed. */
int rubi_body_max_scroll(const RubiBody *b);
int rubi_body_scroll(RubiBody *b, int lines);
RubiRect rubi_body_rect(const RubiBody *b);
/* The height of line i. */
int rubi_body_line_h(const RubiBody *b, int i);
/* Draws the lines shown inside the canvas's clip, with the more-above / more-below marks. */
void rubi_body_draw(const RubiBody *b, RubiFonts *f, const RubiCanvas *c);

/* ---- the areas' geometry for a Japanese size (16, 14 or 12) and the text rows shown (1..RUBI_LAYOUT_ROWS: the area
 * fits a short text, as Rubi's header does, and the panel takes the rest) */
#define RUBI_BODY_BLANK_H 6 /* an empty line of the panel (Rubi's blank line between entries) */
typedef struct {
    int row_h, rows, text_bottom, separator_y, panel_top, panel_bottom;
} RubiGeometry;
RubiGeometry rubi_geometry(int ja_px, int rows);
#endif
