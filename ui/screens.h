/* The overlay's screens (docs/design.md §6.2, §12, ADR-0012, docs/overlay.md): what is on the screen in each state, drawn
 * in §6.2's order (the dimmed frame and the status line, then the text, the entry, the readings as they arrive), only
 * what changed since the last draw (each change marks the areas it touches, and only those rectangles are restored
 * from the frame backup and redrawn); every message of §12's table; and the message-only tier's band.
 *
 * States: reading (the text, the entry panel, the status line, the footer), a message (one or more lines over the
 * dimmed frame: a missing font, builds that do not match, the Memory Stick removed), and the box drawer (□'s region,
 * Cancel's box). Platform-neutral: no allocation, no PSP call; the caller passes the shown framebuffer (through its
 * uncached mirror) and the frame backup, and keeps the texts it passes alive until it replaces them. */
#ifndef RUBI_SCREENS_H
#define RUBI_SCREENS_H
#include <stddef.h>
#include <stdint.h>
#include "layout.h"
#include "nav.h"

/* ---- §12's messages */
enum {
    RUBI_MSG_OCR_OFF_MEMORY,   /* status line: OCR off: not enough memory (P9: 2,900 KiB free, 3,379 KiB needed) */
    RUBI_MSG_OPEN_NO_MEMORY,   /* the band: Rubi: not enough memory to open (P9: 1,800 KiB free, 2,754 KiB needed) */
    RUBI_MSG_LAST_NO_MEMORY,   /* a note: Last L + R: not enough memory (log.txt) */
    RUBI_MSG_RECORD_RESET,     /* a note: Rubi's start record was reset */
    RUBI_MSG_LAST_BUSY,        /* a note: Last L + R: the game did not reach a frame within 0.5 s (loading?) */
    RUBI_MSG_LAST_WATCHDOG,    /* a note: Last time the overlay stopped responding and was closed (log.txt) */
    RUBI_MSG_LAST_SAFE_START,  /* a note: Rubi was off last time: ... It is on again. */
    RUBI_MSG_LAST_OPEN_FOUND,  /* a note: The overlay was off last time: the PSP stopped while it was open (log.txt) */
    RUBI_MSG_CONFIG,           /* after the entry, red: config.ini: <detail> (Rubi's wording, from the settings) */
    RUBI_MSG_FONT_MISSING,     /* the message screen, built-in font: Font file missing: <path> */
    RUBI_MSG_FONT_DAMAGED,     /* the message screen, built-in font: Font file damaged: <path> */
    RUBI_MSG_NO_DICTIONARY,    /* the entry panel: No dictionary: copy plaintext.vjdict to dict/ */
    RUBI_MSG_MODEL_MISSING,    /* status line: OCR off: <path> is missing or damaged */
    RUBI_MSG_HOOKS_MISSING,    /* status line: Hooks off: hooks.bin is missing */
    RUBI_MSG_HOOK_MISMATCH,    /* △'s source line: OCR: this title's hook does not match this version (log.txt) */
    RUBI_MSG_VERSION_MISMATCH, /* the message screen: Reinstall Rubi: rubi.prx and rubi_ui.prx are from different builds */
    RUBI_MSG_CARD_NOT_SAVED,   /* status line: Card not saved: <detail, Rubi's> */
    RUBI_MSG_STICK_REMOVED,    /* the message screen for 2 s, then the close: Memory Stick removed: the overlay was closed */
    RUBI_MSG_COUNT
};
enum {
    RUBI_PLACE_STATUS,  /* the status line (rubi_screen_status) */
    RUBI_PLACE_BAND,    /* the message-only tier's band (rubi_band_show) */
    RUBI_PLACE_NOTE,    /* the top of the entry panel, in red, at the open that reports it (rubi_screen_note) */
    RUBI_PLACE_WARNING, /* after the entry, in red (rubi_screen_warning) */
    RUBI_PLACE_PANEL,   /* in the entry panel, in place of an entry (rubi_screen_no_entry) */
    RUBI_PLACE_SCREEN   /* the message screen (rubi_screen_message) */
};

typedef struct {
    const char *partition;     /* "P9", "P11", "P8", "P1" */
    uint32_t free_kib, need_kib;
    const char *path;          /* the file the message names */
    const char *detail;        /* config.ini's warning, or the card's status after "Card not saved: " */
} RubiMsgArgs;

/* The message's text into out (cap bytes, NUL-terminated, cut at a whole character); returns its length. */
int rubi_message_text(int id, const RubiMsgArgs *a, char *out, int cap);
int rubi_message_place(int id);
int rubi_message_error(int id);         /* drawn in Rubi's error colour */
unsigned rubi_message_hold_ms(int id);  /* how long it stays before the caller goes on (2 s: the band, the stick) */

/* "2,900": thousands separated by commas, as the messages write KiB. Returns the length. */
int rubi_format_thousands(uint32_t v, char *out, int cap);

/* ---- the message-only band (design §12): 16 opaque rows over the frozen frame, their pixels saved first */
#define RUBI_BAND_Y 0
#define RUBI_BAND_ROWS 16
/* The bytes the band's rows take (fb's width x 16 rows): 30,720 B at 480 px and 8888, within the tier's 32 KiB. */
size_t rubi_band_bytes(const RubiFb *fb);
/* Saves the rows into buf (cap bytes), then draws the band and text (one line, the built-in font). Returns 0, or -1
 * (fb not usable, or buf too small: nothing is drawn or saved). */
int rubi_band_show(const RubiFb *fb, void *buf, size_t cap, const char *text);
/* Puts the saved rows back from buf (cap bytes, as rubi_band_show filled it). Returns 0, or -1 (nothing restored). */
int rubi_band_restore(const RubiFb *fb, const void *buf, size_t cap);

/* ---- the status line: the newest of its slots (design §6.4, Rubi's body order) */
enum { RUBI_STATUS_LOOKUP, RUBI_STATUS_TEXT, RUBI_STATUS_QUEUE, RUBI_STATUS_CARD, RUBI_STATUS_SLOTS };
#define RUBI_STATUS_MAX 160
#define RUBI_TEXT_LOOKING_UP "Looking up words\xE2\x80\xA6"
#define RUBI_NOTES_MAX 4
#define RUBI_WARNINGS_MAX 8
#define RUBI_LINE_MAX 192

enum { RUBI_SCREEN_READING, RUBI_SCREEN_MESSAGE, RUBI_SCREEN_BOX };

typedef struct {
    RubiFonts fonts;
    int state;
    /* the text area */
    RubiTextLayout text;
    const char *page, *before, *after;
    size_t page_len;
    const VjoRuby *rubies;
    int n_rubies;
    size_t hl_start, hl_end;
    /* the entry panel */
    RubiBody body;
    const VjoStyled *entry;
    const char *no_entry;
    char notes[RUBI_NOTES_MAX][RUBI_LINE_MAX];
    int n_notes;
    char warnings[RUBI_WARNINGS_MAX][RUBI_LINE_MAX];
    int n_warnings;
    /* the status line and the footer */
    char status[RUBI_STATUS_SLOTS][RUBI_STATUS_MAX];
    uint8_t status_error[RUBI_STATUS_SLOTS];
    uint32_t status_seq[RUBI_STATUS_SLOTS], seq;
    char footer[RUBI_LINE_MAX];
    int enter_circle;   /* the system's confirm button is ○ (rubi_screen_footer) */
    char close_name[16]; /* the toggle that closes, as the footer and the message screen name it ("L+R") */
    /* a message */
    char message[RUBI_LINE_MAX * 2];
    int message_error, message_close_hint;
    /* the box drawer, as drawn */
    const RubiBoxDraw *box;
    RubiRect drawn_box, drawn_cursor;
    char drawn_hint[RUBI_LINE_MAX];
    uint32_t drawn_hint_rgb; /* the hint's first part's colour: a refused size is red */
    /* what to redraw */
    unsigned dirty;
    RubiDamage damage;
    int redraws; /* rectangles redrawn by the last rubi_screen_draw */
} RubiScreen;

/* A screen for an open: the two fonts (both, or with either NULL neither: the built-in font then), the Japanese size.
 * Nothing is shown until the first draw, which draws everything. */
void rubi_screen_init(RubiScreen *s, const RubiFont *ja, const RubiFont *latin, int ja_px);
/* The shown text (laid out without readings until rubi_screen_rubies), with the earlier-line view's neighbours (NULL:
 * none). The highlight is cleared. */
void rubi_screen_text(RubiScreen *s, const char *text, size_t len, const char *before, const char *after);
/* Its readings, as they arrive (the caller's array, sorted byte ranges of the text). */
void rubi_screen_rubies(RubiScreen *s, const VjoRuby *rubies, int n);
/* The highlighted bytes of the text (the word at the cursor, or its character while the lookup runs); the text area
 * scrolls to show them. */
void rubi_screen_highlight(RubiScreen *s, size_t start, size_t end);
/* The entry (Rubi's vjo_styled_entry output, the caller's; NULL for none) and, without one, the line in its place
 * ("No dictionary entry starts at this character.", RUBI_MSG_NO_DICTIONARY's text; NULL for none). The panel scrolls
 * back to the top. */
void rubi_screen_entry(RubiScreen *s, const VjoStyled *entry, const char *no_entry);
/* Notes at the top of the panel and config.ini's warnings after the entry (copied; "" or NULL clears them all). */
void rubi_screen_note(RubiScreen *s, const char *text);
void rubi_screen_warning(RubiScreen *s, const char *text);
/* Scrolls the panel (L, R); returns 1 when it moved. */
int rubi_screen_scroll(RubiScreen *s, int lines);
/* A status slot's text (copied; NULL or "" clears it); the line shows the newest slot set. */
void rubi_screen_status(RubiScreen *s, int slot, const char *text, int error);
/* The footer: the system's confirm and cancel buttons, the card only with mining on, Cancel's box, and the toggle that
 * closes (close_name: "L+R", "SELECT", "SELECT+R" ...; NULL: "L+R"). */
void rubi_screen_footer(RubiScreen *s, int enter_circle, int highlight_word, int mining, const char *close_name);
/* The message state (text: lines split at '\n'; close_hint: say that the toggle closes, by the footer's name); NULL
 * goes back to reading. */
void rubi_screen_message(RubiScreen *s, const char *text, int error, int close_hint);
/* The box drawer's state (the caller's RubiNav.box) while it is open; NULL goes back to reading. Call it again after
 * RUBI_ACT_BOX_CHANGED: only the box's edges, the cursor and the hint line are redrawn. */
void rubi_screen_box(RubiScreen *s, const RubiBoxDraw *box);
/* Everything again at the next draw. */
void rubi_screen_invalidate(RubiScreen *s);
/* Draws what changed into fb, the background from backup (the frame backup; NULL or unusable: black). Returns the
 * rectangles redrawn. */
int rubi_screen_draw(RubiScreen *s, const RubiFb *fb, const RubiFb *backup);
/* The text area's layout (for nav's rows: rubi_text_position over it) and the shown text's laid-out length. */
const RubiTextLayout *rubi_screen_layout(const RubiScreen *s);
void rubi_screen_rows(const RubiScreen *s, VjoTextRows *rows);
#endif
