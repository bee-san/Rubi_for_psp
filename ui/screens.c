/* The overlay's screens (ui/screens.h). */
#include "screens.h"

#include <string.h>

#include "../include/rubi_fmt.h"
#include "utf.h" /* Rubi for Vita core/utf.h */

#define D_TEXT 0x000Fu   /* the four shown text rows, one bit each */
#define D_SEP 0x0010u
#define D_BODY 0x0020u
#define D_STATUS 0x0040u
#define D_FOOTER 0x0080u
#define D_BOX 0x0100u    /* the box drawer's edges, cursor and hint */
#define D_ALL 0x8000u    /* the whole screen */
#define BAND_TOP (RUBI_LAYOUT_STATUS_Y - 2) /* the status line's and the footer's opaque band */
#define HINT_H 16        /* the box drawer's hint line, a band at the top */
#define CURSOR_ARM 5     /* the box cursor's cross */
#define BOX_ALPHA 90     /* Rubi's region box: yellow at 0.35 */
#define ELLIPSIS "\xE2\x80\xA6"

/* ---- messages */
int rubi_format_thousands(uint32_t v, char *out, int cap)
{
    char t[16];
    int n = 0, k = 0, len;
    do {
        if (n && n % 3 == 0)
            t[k++] = ',';
        t[k++] = (char)('0' + v % 10u);
        v /= 10u;
        n++;
    } while (v);
    len = k < cap - 1 ? k : cap - 1;
    for (int i = 0; i < len; i++)
        out[i] = t[k - 1 - i];
    if (cap > 0)
        out[len < 0 ? 0 : len] = 0;
    return len < 0 ? 0 : len;
}

int rubi_message_text(int id, const RubiMsgArgs *a, char *out, int cap)
{
    char fr[16], nd[16];
    const char *part = a && a->partition ? a->partition : "?", *path = a && a->path ? a->path : "";
    const char *detail = a && a->detail ? a->detail : "";
    int n;
    if (!out || cap <= 0)
        return 0;
    rubi_format_thousands(a ? a->free_kib : 0, fr, sizeof(fr));
    rubi_format_thousands(a ? a->need_kib : 0, nd, sizeof(nd));
    switch (id) {
    case RUBI_MSG_OCR_OFF_MEMORY:
        n = rubi_fmt(out, cap, "OCR off: not enough memory (%s: %s KiB free, %s KiB needed)", part, fr, nd);
        break;
    case RUBI_MSG_OPEN_NO_MEMORY:
        n = rubi_fmt(out, cap, "Rubi: not enough memory to open (%s: %s KiB free, %s KiB needed)", part, fr, nd);
        break;
    case RUBI_MSG_LAST_NO_MEMORY:
        n = rubi_fmt(out, cap, "Last L + R: not enough memory (log.txt)");
        break;
    case RUBI_MSG_RECORD_RESET:
        n = rubi_fmt(out, cap, "Rubi's start record was reset");
        break;
    case RUBI_MSG_LAST_BUSY:
        n = rubi_fmt(out, cap, "Last L + R: the game did not reach a frame within 0.5 s (loading?)");
        break;
    case RUBI_MSG_LAST_WATCHDOG:
        n = rubi_fmt(out, cap, "Last time the overlay stopped responding and was closed (log.txt)");
        break;
    case RUBI_MSG_LAST_SAFE_START:
        n = rubi_fmt(out, cap, "Rubi was off last time: the game before it did not end through Quit (the PSP was "
                               "turned off, or the game stopped). It is on again.");
        break;
    case RUBI_MSG_LAST_OPEN_FOUND:
        n = rubi_fmt(out, cap, "The overlay was off last time: the PSP stopped while it was open (log.txt)");
        break;
    case RUBI_MSG_CONFIG:
        n = rubi_fmt(out, cap, "config.ini: %s", detail);
        break;
    case RUBI_MSG_FONT_MISSING:
        n = rubi_fmt(out, cap, "Font file missing: %s", path);
        break;
    case RUBI_MSG_FONT_DAMAGED:
        n = rubi_fmt(out, cap, "Font file damaged: %s", path);
        break;
    case RUBI_MSG_NO_DICTIONARY:
        n = rubi_fmt(out, cap, "No dictionary: copy plaintext.vjdict to dict/");
        break;
    case RUBI_MSG_MODEL_MISSING:
        n = rubi_fmt(out, cap, "OCR off: %s is missing or damaged", path);
        break;
    case RUBI_MSG_HOOKS_MISSING:
        n = rubi_fmt(out, cap, "Hooks off: hooks.bin is missing");
        break;
    case RUBI_MSG_HOOK_MISMATCH:
        n = rubi_fmt(out, cap, "OCR: this title's hook does not match this version (log.txt)");
        break;
    case RUBI_MSG_VERSION_MISMATCH:
        n = rubi_fmt(out, cap, "Reinstall Rubi: rubi.prx and rubi_ui.prx are from different builds");
        break;
    case RUBI_MSG_CARD_NOT_SAVED:
        n = rubi_fmt(out, cap, "Card not saved: %s", detail);
        break;
    case RUBI_MSG_STICK_REMOVED:
        n = rubi_fmt(out, cap, "Memory Stick removed: the overlay was closed");
        break;
    default:
        out[0] = 0;
        return 0;
    }
    vjo_utf8_trim_partial(out); /* a cut path or detail ends at a whole character */
    (void)n;
    return (int)strlen(out);
}

int rubi_message_place(int id)
{
    switch (id) {
    case RUBI_MSG_OPEN_NO_MEMORY: return RUBI_PLACE_BAND;
    case RUBI_MSG_LAST_NO_MEMORY:
    case RUBI_MSG_RECORD_RESET:
    case RUBI_MSG_LAST_BUSY:
    case RUBI_MSG_LAST_WATCHDOG:
    case RUBI_MSG_LAST_SAFE_START:
    case RUBI_MSG_LAST_OPEN_FOUND: return RUBI_PLACE_NOTE;
    case RUBI_MSG_CONFIG: return RUBI_PLACE_WARNING;
    case RUBI_MSG_NO_DICTIONARY: return RUBI_PLACE_PANEL;
    case RUBI_MSG_FONT_MISSING:
    case RUBI_MSG_FONT_DAMAGED:
    case RUBI_MSG_VERSION_MISMATCH:
    case RUBI_MSG_STICK_REMOVED: return RUBI_PLACE_SCREEN;
    default: return RUBI_PLACE_STATUS;
    }
}

int rubi_message_error(int id)
{
    return id >= 0 && id < RUBI_MSG_COUNT; /* every one of §12's is a problem: Rubi's error colour */
}

unsigned rubi_message_hold_ms(int id)
{
    return id == RUBI_MSG_OPEN_NO_MEMORY || id == RUBI_MSG_STICK_REMOVED ? 2000u : 0u;
}

/* ---- the band */
size_t rubi_band_bytes(const RubiFb *fb)
{
    if (!rubi_fb_ok(fb) || fb->height < RUBI_BAND_Y + RUBI_BAND_ROWS)
        return 0;
    return (size_t)fb->width * RUBI_BAND_ROWS * (size_t)rubi_fb_bytes_per_pixel(fb->format);
}

static uint8_t *row_ptr(const RubiFb *fb, int y)
{
    return (uint8_t *)fb->pixels + (size_t)y * (size_t)fb->stride * (size_t)rubi_fb_bytes_per_pixel(fb->format);
}

int rubi_band_show(const RubiFb *fb, void *buf, size_t cap, const char *text)
{
    size_t need = rubi_band_bytes(fb), row;
    RubiCanvas c;
    RubiFonts builtin;
    RubiRect band;
    if (!need || !buf || cap < need)
        return -1;
    row = need / RUBI_BAND_ROWS;
    for (int y = 0; y < RUBI_BAND_ROWS; y++)
        memcpy((uint8_t *)buf + (size_t)y * row, row_ptr(fb, RUBI_BAND_Y + y), row);
    rubi_canvas_init(&c, fb);
    band.x = 0, band.y = RUBI_BAND_Y, band.w = fb->width, band.h = RUBI_BAND_ROWS;
    rubi_fill(&c, band, RUBI_RGB_BAND);
    rubi_fonts_init(&builtin, NULL, NULL, 16);
    if (text)
        rubi_run_draw(&c, &builtin, RUBI_LAYOUT_MARGIN, RUBI_BAND_Y + 4 + 7, text, strlen(text), RUBI_FONT_BUILTIN_PX,
                      VJO_RGB_ERROR, fb->width - 2 * RUBI_LAYOUT_MARGIN);
    return 0;
}

int rubi_band_restore(const RubiFb *fb, const void *buf, size_t cap)
{
    size_t need = rubi_band_bytes(fb), row;
    if (!need || !buf || cap < need)
        return -1;
    row = need / RUBI_BAND_ROWS;
    for (int y = 0; y < RUBI_BAND_ROWS; y++)
        memcpy(row_ptr(fb, RUBI_BAND_Y + y), (const uint8_t *)buf + (size_t)y * row, row);
    return 0;
}

/* ---- the screen's state */
static RubiRect rect(int x, int y, int w, int h)
{
    RubiRect r;
    r.x = x, r.y = y, r.w = w, r.h = h;
    return r;
}

static int text_rows_shown(const RubiScreen *s)
{
    int t = rubi_text_rows_total(&s->text);
    return t < 1 ? 1 : t > RUBI_LAYOUT_ROWS ? RUBI_LAYOUT_ROWS : t;
}

static RubiGeometry geometry(const RubiScreen *s)
{
    return rubi_geometry(s->fonts.ja_px, text_rows_shown(s));
}

static void copy_line(char *dst, size_t cap, const char *src)
{
    size_t n = src ? strlen(src) : 0;
    if (n >= cap)
        n = cap - 1;
    memcpy(dst, src ? src : "", n);
    dst[n] = 0;
    vjo_utf8_trim_partial(dst);
}

/* The panel's parts: the notes, the entry or the line in its place, config.ini's warnings. */
static void rebuild_body(RubiScreen *s)
{
    RubiGeometry g = geometry(s);
    int scroll = s->body.scroll;
    rubi_body_clear(&s->body, s->fonts.ja_px, g.panel_top, g.panel_bottom);
    for (int i = 0; i < s->n_notes; i++)
        rubi_body_add_text(&s->body, s->notes[i], VJO_RGB_ERROR, RUBI_LAYOUT_EN_PX);
    if (s->entry)
        rubi_body_add_styled(&s->body, s->entry);
    else if (s->no_entry)
        rubi_body_add_text(&s->body, s->no_entry, VJO_RGB_DIM, RUBI_LAYOUT_EN_PX);
    for (int i = 0; i < s->n_warnings; i++)
        rubi_body_add_text(&s->body, s->warnings[i], VJO_RGB_ERROR, RUBI_LAYOUT_EN_PX);
    s->body.scroll = scroll;
    rubi_body_layout(&s->body, &s->fonts);
}

static void relayout_text(RubiScreen *s)
{
    int before = text_rows_shown(s);
    rubi_text_layout(&s->text, &s->fonts, s->page, s->page_len, s->rubies, s->n_rubies, s->before, s->after);
    if (s->hl_end > s->hl_start)
        rubi_text_follow(&s->text, s->hl_start);
    if (text_rows_shown(s) != before) { /* the panel moves */
        rebuild_body(s);
        s->dirty |= D_ALL;
    }
    s->dirty |= D_TEXT | D_SEP;
}

void rubi_screen_init(RubiScreen *s, const RubiFont *ja, const RubiFont *latin, int ja_px)
{
    memset(s, 0, sizeof(*s));
    rubi_fonts_init(&s->fonts, ja, latin, ja_px);
    s->state = RUBI_SCREEN_READING;
    rubi_text_layout(&s->text, &s->fonts, "", 0, NULL, 0, NULL, NULL);
    rebuild_body(s);
    s->dirty = D_ALL;
}

void rubi_screen_text(RubiScreen *s, const char *text, size_t len, const char *before, const char *after)
{
    s->page = text;
    s->page_len = text ? len : 0;
    s->before = before;
    s->after = after;
    s->rubies = NULL;
    s->n_rubies = 0;
    s->hl_start = s->hl_end = 0;
    relayout_text(s);
}

void rubi_screen_rubies(RubiScreen *s, const VjoRuby *rubies, int n)
{
    s->rubies = rubies;
    s->n_rubies = rubies ? n : 0;
    relayout_text(s);
}

/* The dirty bits of the shown rows bytes [a, b) are on. */
static unsigned slots_of(const RubiScreen *s, size_t a, size_t b)
{
    unsigned bits = 0;
    int r0, r1;
    if (b <= a)
        return 0;
    r0 = rubi_text_row_of(&s->text, a);
    r1 = rubi_text_row_of(&s->text, b - 1);
    for (int r = r0; r >= 0 && r <= r1; r++) {
        int slot = rubi_text_slot(&s->text, r);
        if (slot >= 0)
            bits |= 1u << slot;
    }
    return bits;
}

void rubi_screen_highlight(RubiScreen *s, size_t start, size_t end)
{
    unsigned old = slots_of(s, s->hl_start, s->hl_end);
    if (start == s->hl_start && end == s->hl_end)
        return;
    s->hl_start = start;
    s->hl_end = end;
    if (end > start && rubi_text_follow(&s->text, start))
        s->dirty |= D_TEXT; /* scrolled: every shown row */
    else
        s->dirty |= old | slots_of(s, start, end);
}

void rubi_screen_entry(RubiScreen *s, const VjoStyled *entry, const char *no_entry)
{
    s->entry = entry;
    s->no_entry = no_entry;
    s->body.scroll = 0;
    rebuild_body(s);
    s->dirty |= D_BODY;
}

void rubi_screen_note(RubiScreen *s, const char *text)
{
    if (!text || !*text)
        s->n_notes = 0;
    else if (s->n_notes < RUBI_NOTES_MAX)
        copy_line(s->notes[s->n_notes++], RUBI_LINE_MAX, text);
    rebuild_body(s);
    s->dirty |= D_BODY;
}

void rubi_screen_warning(RubiScreen *s, const char *text)
{
    if (!text || !*text)
        s->n_warnings = 0;
    else if (s->n_warnings < RUBI_WARNINGS_MAX)
        copy_line(s->warnings[s->n_warnings++], RUBI_LINE_MAX, text);
    rebuild_body(s);
    s->dirty |= D_BODY;
}

int rubi_screen_scroll(RubiScreen *s, int lines)
{
    if (!rubi_body_scroll(&s->body, lines))
        return 0;
    s->dirty |= D_BODY;
    return 1;
}

void rubi_screen_status(RubiScreen *s, int slot, const char *text, int error)
{
    if (slot < 0 || slot >= RUBI_STATUS_SLOTS)
        return;
    copy_line(s->status[slot], RUBI_STATUS_MAX, text);
    s->status_error[slot] = (uint8_t)(error != 0);
    s->status_seq[slot] = s->status[slot][0] ? ++s->seq : 0;
    s->dirty |= D_STATUS;
}

/* The newest status slot with text, -1 for none. */
static int status_shown(const RubiScreen *s)
{
    int best = -1;
    for (int i = 0; i < RUBI_STATUS_SLOTS; i++)
        if (s->status[i][0] && (best < 0 || s->status_seq[i] > s->status_seq[best]))
            best = i;
    return best;
}

void rubi_screen_footer(RubiScreen *s, int enter_circle, int highlight_word, int mining, const char *close_name)
{
    char line[RUBI_LINE_MAX];
    copy_line(s->close_name, sizeof(s->close_name), close_name && *close_name ? close_name : "L+R");
    const char *enter = enter_circle ? "\xE2\x97\x8B" : "\xC3\x97", *cancel = enter_circle ? "\xC3\x97" : "\xE2\x97\x8B";
    char card[24] = "";
    s->enter_circle = enter_circle != 0;
    if (mining)
        rubi_fmt(card, sizeof(card), " %s card", enter);
    /* design §6.4: ←→ word ↑↓ row ○ card × box □ region △ source  L+R close */
    rubi_fmt(line, sizeof(line), "\xE2\x86\x90\xE2\x86\x92 %s \xE2\x86\x91\xE2\x86\x93 row%s %s box "
                                 "\xE2\x96\xA1 region \xE2\x96\xB3 source  %s close",
             highlight_word ? "word" : "char", card, cancel, s->close_name);
    if (strcmp(line, s->footer) != 0) {
        copy_line(s->footer, sizeof(s->footer), line);
        s->dirty |= D_FOOTER;
    }
}

void rubi_screen_message(RubiScreen *s, const char *text, int error, int close_hint)
{
    if (!text) {
        if (s->state == RUBI_SCREEN_MESSAGE) {
            s->state = RUBI_SCREEN_READING;
            s->dirty |= D_ALL;
        }
        return;
    }
    copy_line(s->message, sizeof(s->message), text);
    s->message_error = error;
    s->message_close_hint = close_hint;
    s->state = RUBI_SCREEN_MESSAGE;
    s->dirty |= D_ALL;
}

void rubi_screen_box(RubiScreen *s, const RubiBoxDraw *box)
{
    if (!box) {
        if (s->state == RUBI_SCREEN_BOX) {
            s->state = RUBI_SCREEN_READING;
            s->box = NULL;
            s->dirty |= D_ALL;
        }
        return;
    }
    s->box = box;
    if (s->state != RUBI_SCREEN_BOX) {
        s->state = RUBI_SCREEN_BOX;
        s->dirty |= D_ALL;
    } else {
        s->dirty |= D_BOX;
    }
}

void rubi_screen_invalidate(RubiScreen *s)
{
    s->dirty |= D_ALL;
}

const RubiTextLayout *rubi_screen_layout(const RubiScreen *s)
{
    return &s->text;
}

void rubi_screen_rows(const RubiScreen *s, VjoTextRows *rows)
{
    rows->position = rubi_text_position;
    rows->ctx = (void *)&s->text;
    rows->lines = (uint32_t)s->text.n_rows;
    rows->terminal_width = (float)s->fonts.ja_px;
}

/* ---- drawing */
static void background(RubiScreen *s, const RubiCanvas *c, const RubiFb *backup, RubiRect r, unsigned keep)
{
    (void)s;
    if (!backup || rubi_restore(c, backup, r, keep) != 0)
        rubi_fill(c, r, 0x000000);
}

static int en_px(const RubiScreen *s)
{
    return rubi_fonts_builtin_only(&s->fonts) ? RUBI_FONT_BUILTIN_PX : RUBI_LAYOUT_EN_PX;
}

/* A one-line run at a line top: its baseline from the English set's ascent. */
static int baseline_at(RubiScreen *s, int top)
{
    int ascent;
    rubi_run_measure(&s->fonts, " ", 1, en_px(s), &ascent, NULL);
    return top + ascent;
}

static void draw_reading(RubiScreen *s, const RubiCanvas *c, const RubiFb *backup, RubiRect r)
{
    RubiGeometry g = geometry(s);
    int st = status_shown(s);
    background(s, c, backup, r, RUBI_DIM_PANEL);
    rubi_fill(c, rect(0, BAND_TOP, RUBI_LAYOUT_W, RUBI_LAYOUT_H - BAND_TOP), RUBI_RGB_BAND);
    if (st >= 0) {
        /* on the English line's baseline, lowered for a taller character (a status's Japanese takes the Japanese
         * size) so that all of it stays inside the band, above the footer */
        int ascent, base = baseline_at(s, RUBI_LAYOUT_STATUS_Y);
        rubi_run_measure(&s->fonts, s->status[st], strlen(s->status[st]), en_px(s), &ascent, NULL);
        if (base - ascent < BAND_TOP)
            base = BAND_TOP + ascent;
        rubi_run_draw(c, &s->fonts, RUBI_LAYOUT_MARGIN, base, s->status[st], strlen(s->status[st]), en_px(s),
                      s->status_error[st] ? VJO_RGB_ERROR : VJO_RGB_DIM, RUBI_LAYOUT_W - 2 * RUBI_LAYOUT_MARGIN);
    }
    rubi_run_draw(c, &s->fonts, RUBI_LAYOUT_MARGIN, baseline_at(s, RUBI_LAYOUT_FOOTER_Y), s->footer, strlen(s->footer),
                  en_px(s), VJO_RGB_RANK, RUBI_LAYOUT_W - 2 * RUBI_LAYOUT_MARGIN);
    rubi_fill(c, rect(RUBI_LAYOUT_MARGIN, g.separator_y, RUBI_LAYOUT_W - 2 * RUBI_LAYOUT_MARGIN, 1),
              RUBI_RGB_SEPARATOR);
    rubi_text_draw(&s->text, &s->fonts, c, s->hl_start, s->hl_end);
    rubi_body_draw(&s->body, &s->fonts, c);
}

/* The bytes of s[0, n) that fit max_w on one line, broken after a space where there is one. */
static size_t wrap(RubiScreen *s, const char *t, size_t n, int px, int max_w)
{
    size_t i = 0, last_space = 0;
    while (i < n) {
        size_t j = i;
        vjo_utf8_next(t, n, &j);
        if (rubi_run_measure(&s->fonts, t, j, px, NULL, NULL) > max_w)
            return last_space ? last_space : (i ? i : j);
        if (t[i] == ' ')
            last_space = j;
        i = j;
    }
    return n;
}

static void draw_message(RubiScreen *s, const RubiCanvas *c, const RubiFb *backup, RubiRect r)
{
    int px = en_px(s), ascent, descent, lines = 0, line_h, y;
    const char *t = s->message;
    size_t n = strlen(t), i;
    int max_w = RUBI_LAYOUT_W - 2 * RUBI_LAYOUT_MARGIN;
    background(s, c, backup, r, RUBI_DIM_PANEL);
    rubi_run_measure(&s->fonts, " ", 1, px, &ascent, &descent);
    line_h = ascent + descent + 3;
    for (i = 0; i < n;) { /* count the lines, to centre them */
        size_t end = i, k;
        while (end < n && t[end] != '\n')
            end++;
        for (k = i; k < end || k == i;) {
            size_t w = wrap(s, t + k, end - k, px, max_w);
            lines++;
            k += w ? w : 1;
            if (k >= end)
                break;
        }
        i = end + 1;
    }
    y = (RUBI_LAYOUT_H - lines * line_h) / 2;
    for (i = 0; i < n;) {
        size_t end = i, k;
        while (end < n && t[end] != '\n')
            end++;
        for (k = i; k < end || k == i;) {
            size_t w = wrap(s, t + k, end - k, px, max_w);
            int width = rubi_run_measure(&s->fonts, t + k, w, px, NULL, NULL);
            rubi_run_draw(c, &s->fonts, (RUBI_LAYOUT_W - width) / 2, y + ascent, t + k, w, px,
                          s->message_error ? VJO_RGB_ERROR : VJO_RGB_TEXT, max_w);
            y += line_h;
            k += w ? w : 1;
            if (k >= end)
                break;
        }
        i = end + 1;
    }
    if (s->message_close_hint) {
        char hint[32];
        int n = rubi_fmt(hint, sizeof(hint), "%s close", s->close_name[0] ? s->close_name : "L+R");
        rubi_run_draw(c, &s->fonts, RUBI_LAYOUT_MARGIN, baseline_at(s, RUBI_LAYOUT_FOOTER_Y), hint, (size_t)n, px,
                      VJO_RGB_RANK, max_w);
    }
}

/* The box drawer's hint line and its colours: the question in Rubi's highlight, a refused size in red. */
static void box_hint(const RubiScreen *s, char *line, int cap, uint32_t *first_rgb, size_t *first_len)
{
    const RubiBoxDraw *b = s->box;
    RubiRect r;
    const char *enter = s->enter_circle ? "\xE2\x97\x8B" : "\xC3\x97", *cancel = s->enter_circle ? "\xC3\x97" : "\xE2\x97\x8B";
    *first_rgb = VJO_RGB_TEXT;
    *first_len = 0;
    if (!b || !rubi_box_rect(b, &r)) {
        rubi_fmt(line, cap, "Box: \xE2\x86\x90\xE2\x86\x92\xE2\x86\x91\xE2\x86\x93 or the nub, %s at each corner "
                            "\xC2\xB7 %s back", enter, cancel);
        return;
    }
    if (r.w < RUBI_BOX_MIN || r.h < RUBI_BOX_MIN) {
        int n = rubi_fmt(line, cap, "Box %d x %d (min. %d x %d)", r.w, r.h, RUBI_BOX_MIN, RUBI_BOX_MIN);
        *first_rgb = rubi_box_refused(b) ? VJO_RGB_ERROR : VJO_RGB_DIM;
        *first_len = (size_t)n;
        rubi_fmt(line + n, cap - n, " \xC2\xB7 \xE2\x86\x90\xE2\x86\x92\xE2\x86\x91\xE2\x86\x93 corner \xC2\xB7 %s undo",
                 cancel);
        return;
    }
    {
        int n = rubi_fmt(line, cap, "%s %d x %d", b->once ? "Read this box?" : "Use this box?", r.w, r.h);
        *first_rgb = VJO_RGB_HIGHLIGHT;
        *first_len = (size_t)n;
        rubi_fmt(line + n, cap - n, " \xC2\xB7 \xE2\x86\x90\xE2\x86\x92\xE2\x86\x91\xE2\x86\x93 corner \xC2\xB7 %s %s "
                                    "\xC2\xB7 %s undo", enter, b->once ? "read" : "use", cancel);
    }
}

static RubiRect cursor_rect(const RubiBoxDraw *b)
{
    int x = 0, y = 0;
    if (b)
        rubi_box_cursor(b, &x, &y);
    return rect(x - CURSOR_ARM, y - CURSOR_ARM, 2 * CURSOR_ARM + 1, 2 * CURSOR_ARM + 1);
}

static void draw_box(RubiScreen *s, const RubiCanvas *c, const RubiFb *backup, RubiRect r)
{
    char hint[RUBI_LINE_MAX];
    uint32_t first_rgb;
    size_t first_len;
    RubiRect box, cur = cursor_rect(s->box);
    int cx = cur.x + CURSOR_ARM, cy = cur.y + CURSOR_ARM, w;
    background(s, c, backup, r, RUBI_DIM_REGION);
    if (s->box && rubi_box_rect(s->box, &box)) {
        rubi_blend(c, box, VJO_RGB_HIGHLIGHT, BOX_ALPHA);
        rubi_outline(c, box, VJO_RGB_HIGHLIGHT);
    }
    rubi_fill(c, rect(cur.x, cy, cur.w, 1), VJO_RGB_HIGHLIGHT);
    rubi_fill(c, rect(cx, cur.y, 1, cur.h), VJO_RGB_HIGHLIGHT);
    rubi_fill(c, rect(0, 0, RUBI_LAYOUT_W, HINT_H), RUBI_RGB_BAND);
    box_hint(s, hint, sizeof(hint), &first_rgb, &first_len);
    w = rubi_run_draw(c, &s->fonts, RUBI_LAYOUT_MARGIN, baseline_at(s, 2), hint, first_len, en_px(s), first_rgb,
                      RUBI_LAYOUT_W - 2 * RUBI_LAYOUT_MARGIN);
    rubi_run_draw(c, &s->fonts, RUBI_LAYOUT_MARGIN + w, baseline_at(s, 2), hint + first_len, strlen(hint) - first_len,
                  en_px(s), VJO_RGB_TEXT, RUBI_LAYOUT_W - 2 * RUBI_LAYOUT_MARGIN - w);
}

/* The pixels a box change touches: the strips between the old and the new edges, outlines included (the inside of
 * both is unchanged). */
static void box_damage(RubiDamage *d, RubiRect o, RubiRect n)
{
    int ox1, oy1, nx1, ny1, x0, x1, y0, y1;
    if (rubi_rect_empty(o) || rubi_rect_empty(n)) {
        rubi_damage_add(d, o);
        rubi_damage_add(d, n);
        return;
    }
    ox1 = o.x + o.w, oy1 = o.y + o.h, nx1 = n.x + n.w, ny1 = n.y + n.h;
    x0 = o.x < n.x ? o.x : n.x, x1 = ox1 > nx1 ? ox1 : nx1;
    y0 = o.y < n.y ? o.y : n.y, y1 = oy1 > ny1 ? oy1 : ny1;
    rubi_damage_add(d, rect(x0, y0, x1 - x0, (o.y > n.y ? o.y : n.y) + 1 - y0));               /* top */
    rubi_damage_add(d, rect(x0, (oy1 < ny1 ? oy1 : ny1) - 1, x1 - x0, y1 - (oy1 < ny1 ? oy1 : ny1) + 1)); /* bottom */
    rubi_damage_add(d, rect(x0, y0, (o.x > n.x ? o.x : n.x) + 1 - x0, y1 - y0));               /* left */
    rubi_damage_add(d, rect((ox1 < nx1 ? ox1 : nx1) - 1, y0, x1 - (ox1 < nx1 ? ox1 : nx1) + 1, y1 - y0)); /* right */
}

static int same_rect(RubiRect a, RubiRect b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

int rubi_screen_draw(RubiScreen *s, const RubiFb *fb, const RubiFb *backup)
{
    RubiDamage *d = &s->damage;
    RubiRect all = rect(0, 0, RUBI_LAYOUT_W, RUBI_LAYOUT_H), box = rect(0, 0, 0, 0), cur;
    char hint[RUBI_LINE_MAX];
    uint32_t rgb;
    size_t first;
    rubi_damage_clear(d);
    s->redraws = 0;
    if (!rubi_fb_ok(fb))
        return 0;
    all.w = fb->width;
    all.h = fb->height;
    if (s->state == RUBI_SCREEN_BOX && s->box) {
        rubi_box_rect(s->box, &box);
        cur = cursor_rect(s->box);
        box_hint(s, hint, sizeof(hint), &rgb, &first);
        if (!(s->dirty & D_ALL)) {
            if (!same_rect(box, s->drawn_box))
                box_damage(d, s->drawn_box, box);
            if (!same_rect(cur, s->drawn_cursor)) {
                rubi_damage_add(d, s->drawn_cursor);
                rubi_damage_add(d, cur);
            }
            if (strcmp(hint, s->drawn_hint) != 0 || rgb != s->drawn_hint_rgb) /* a refusal changes only the colour */
                rubi_damage_add(d, rect(0, 0, RUBI_LAYOUT_W, HINT_H));
        }
        s->drawn_box = box;
        s->drawn_cursor = cur;
        copy_line(s->drawn_hint, sizeof(s->drawn_hint), hint);
        s->drawn_hint_rgb = rgb;
    }
    if (s->dirty & D_ALL || s->state == RUBI_SCREEN_MESSAGE) {
        if (s->dirty)
            rubi_damage_add(d, all);
    } else if (s->state == RUBI_SCREEN_READING) {
        RubiGeometry g = geometry(s);
        for (int slot = 0; slot < RUBI_LAYOUT_ROWS; slot++)
            if (s->dirty & (1u << slot) && slot < text_rows_shown(s))
                rubi_damage_add(d, rubi_text_slot_rect(&s->text, slot));
        if (s->dirty & D_SEP)
            rubi_damage_add(d, rect(0, g.text_bottom, RUBI_LAYOUT_W, g.panel_top - g.text_bottom));
        if (s->dirty & D_BODY)
            rubi_damage_add(d, rubi_body_rect(&s->body));
        if (s->dirty & D_STATUS) /* the band's rows above the footer: a status's tallest character stays in them */
            rubi_damage_add(d, rect(0, BAND_TOP, RUBI_LAYOUT_W, RUBI_LAYOUT_FOOTER_Y - BAND_TOP));
        if (s->dirty & D_FOOTER)
            rubi_damage_add(d, rect(0, RUBI_LAYOUT_FOOTER_Y, RUBI_LAYOUT_W, RUBI_LAYOUT_H - RUBI_LAYOUT_FOOTER_Y));
    }
    for (int i = 0; i < d->n; i++) {
        RubiCanvas c;
        rubi_canvas_init(&c, fb);
        rubi_canvas_clip(&c, d->r[i]);
        if (s->state == RUBI_SCREEN_MESSAGE)
            draw_message(s, &c, backup, d->r[i]);
        else if (s->state == RUBI_SCREEN_BOX)
            draw_box(s, &c, backup, d->r[i]);
        else
            draw_reading(s, &c, backup, d->r[i]);
    }
    s->dirty = 0;
    s->redraws = d->n;
    return d->n;
}
