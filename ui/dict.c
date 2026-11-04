/* The overlay's dictionary on Rubi for Vita's lookup code: see dict.h. */
#include "dict.h"

#include <string.h>
#include "entries.h"    /* Rubi: vjo_rank_badge */
#include "local_dict.h" /* Rubi: vjo_local_session_size, vjo_local_names_valid */
#include "port.h"       /* Rubi: vjo_snprintf */
#include "utf.h"
#include "../include/rubi_ledger_budget.h"

/* The block is the budget row, and Rubi's own bound for a lookup with its session (core/local_dict.c
 * SessionLookupFits: 62,622 of 65,536 B on the PSP) is what the row was sized by. */
typedef char DictBlockIsItsBudget[(RUBI_DICT_BLOCK == RUBI_BUDGET_XB_DICT_ARENA &&
                                   RUBI_DICT_BLOCK == VJO_LOCAL_RESULT_BUDGET) ? 1 : -1];

/* shell/overlay.cpp's lines for no entry (render: line_no_entry, line_no_japanese) */
static const char line_no_entry[] = "No dictionary entry starts at this character.";
static const char line_no_japanese[] = "No Japanese characters in this text.";

static uint64_t now_us(const RubiDict *d)
{
    return d->platform.now_us ? d->platform.now_us(d->platform.ud) : 0;
}

int rubi_dict_set_dir(VjoConfig *cfg, const char *data_dir)
{
    size_t a = strlen(data_dir), b = sizeof(RUBI_DICT_FOLDER);
    if (a + b > sizeof(cfg->local_dictionary_dir))
        return -1;
    memcpy(cfg->local_dictionary_dir, data_dir, a);
    memcpy(cfg->local_dictionary_dir + a, RUBI_DICT_FOLDER, b); /* with its NUL */
    return 0;
}

int rubi_dict_open(RubiDict *d, void *block, size_t size, const VjoConfig *cfg)
{
    size_t session = (vjo_local_session_size() + 7u) & ~(size_t)7u;
    memset(d, 0, sizeof(*d));
    /* the session and a lookup at its largest: Rubi's 64 KiB (local_dict.c SessionLookupFits) */
    if (!block || ((uintptr_t)block & 7u) || size < RUBI_DICT_BLOCK || !cfg)
        return VJO_E_OOM;
    memset(block, 0, session); /* Rubi: zero the session before first use */
    rubi_dict_io_init(&d->io, &d->platform);
    d->platform.local_session = (VjoLocalSession *)block;
    vjo_arena_init(&d->arena, (uint8_t *)block + session, size - session);
    d->cfg = cfg;
    d->open = 1;
    return VJO_OK;
}

/* The index-th name of a valid local_dictionaries list (Rubi's syntax: names separated by commas, spaces and tabs
 * around them), into name; 0 past the last. */
static int nth_name(const char *names, int index, char *name, size_t cap)
{
    const char *s = names;
    for (int i = 0;; i++) {
        const char *start, *end;
        while (*s == ' ' || *s == '\t')
            s++;
        start = s;
        while (*s && *s != ',')
            s++;
        end = s;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t'))
            end--;
        if (i == index) {
            size_t n = (size_t)(end - start);
            if (n == 0 || n >= cap)
                return 0;
            memcpy(name, start, n);
            name[n] = 0;
            return 1;
        }
        if (!*s)
            return 0;
        s++;
    }
}

int rubi_dict_missing(RubiDict *d, char *first, size_t cap)
{
    int count, missing = 0;
    if (first && cap)
        first[0] = 0;
    if (!d->open || !vjo_local_names_valid(d->cfg->local_dictionaries))
        return -1;
    count = vjo_local_names_count(d->cfg->local_dictionaries);
    for (int i = 0; i < count; i++) {
        char name[64], path[256];
        int n;
        if (!nth_name(d->cfg->local_dictionaries, i, name, sizeof(name)))
            return -1;
        /* the path as local_dict.c open_file builds it */
        n = vjo_snprintf(path, sizeof(path), "%s/%s", d->cfg->local_dictionary_dir, name);
        if (n > 0 && (size_t)n < sizeof(path) && rubi_dict_io_exists(path))
            continue;
        if (!missing++ && first && cap) {
            size_t k = strlen(name);
            if (k >= cap)
                k = cap - 1;
            memcpy(first, name, k);
            first[k] = 0;
        }
    }
    return missing;
}

int rubi_dict_lookup(RubiDict *d, const char *text, uint32_t generation, size_t cursor, RubiDictLookup *l)
{
    VjoOverlayData *out = &d->data;
    uint64_t t0;
    size_t len;
    int rc = VJO_OK;
    memset(l, 0, sizeof(*l));
    if (!d->open || !text)
        return l->rc = VJO_E_PARSE;
    rubi_dict_io_reset(&d->io);
    t0 = now_us(d);
    /* The previous entry goes (the caller draws the new one), as the Shell resets its result arena before a cursor's
     * lookup (shell/worker.c run_cursor_job). */
    vjo_arena_reset(&d->arena);
    memset(out, 0, sizeof(*out));
    out->ocr_text = out->filtered = out->sentence = text;
    out->list.header = text;
    d->text = text;
    d->cursor = cursor;
    d->looked_up = 1;
    d->platform.local_text_generation = generation;
    len = strlen(text);
    if (cursor < len)
        rc = vjo_overlay_lookup_at(&d->arena, &d->platform, d->cfg, cursor, out);
    l->rc = rc;
    /* Rubi's text for a failed lookup (core/client.c vjo_err_text), built once in the arena the failed lookup gave
     * back, and kept there with the error until the next lookup */
    d->error = rc ? vjo_err_text(&d->arena, VJO_STAGE_DICT, &out->err) : NULL;
    l->found = out->list.n_entries > 0;
    if (l->found) {
        size_t i = cursor, end = (size_t)out->list.entries[0].hl_end;
        l->match_end = end;
        while (i < end) {
            vjo_utf8_next(text, len, &i);
            l->chars++;
        }
        l->pages = out->pages ? out->pages->count : 1;
    } else {
        l->match_end = cursor < len ? vjo_utf8_cursor_step(text, len, cursor, 1) : cursor;
        if (l->match_end <= cursor && cursor < len)
            l->match_end = len; /* the last character */
    }
    l->io = d->io.counts;
    l->us = (uint32_t)(now_us(d) - t0);
    l->arena_used = (uint32_t)d->arena.used;
    l->arena_peak = (uint32_t)d->arena.peak;
    return rc;
}

void rubi_dict_body(RubiDict *d, VjoStyled *body, const RubiDictStyle *st)
{
    const VjoConfig *cfg = d->cfg;
    int warnings = st->warnings && cfg ? cfg->n_warnings : 0, en = st->en_px;
    if (warnings < 0)
        warnings = 0;
    if (warnings > VJO_CONFIG_MAX_WARNINGS)
        warnings = VJO_CONFIG_MAX_WARNINGS;
    if (d->open && d->looked_up && d->data.list.n_entries > 0) {
        /* shell/overlay.cpp render: the warnings keep their room at their longest, so a long entry is clipped in its
         * definition instead (vjo_styled_entry) */
        uint32_t room = (uint32_t)warnings * (1u + 12u + (uint32_t)sizeof(cfg->warnings[0]));
        if (body->len)
            vjo_styled_puts(body, "\n", VJO_RGB_DIM, en);
        if (room > body->cap - body->len)
            room = body->cap - body->len;
        body->cap -= room;
        vjo_styled_entry(body, &d->data.list, 0, st->ja_px, en, st->in_anki, st->show_rank);
        body->cap += room;
    } else if (d->open && d->looked_up && d->data.err.rc) {
        /* Rubi's text for the error, in the entry's place (design §6.6) */
        if (body->len)
            vjo_styled_puts(body, "\n", VJO_RGB_ERROR, en);
        vjo_styled_puts(body, d->error && d->error[0] ? d->error : VJO_DICT_NAME " lookup failed", VJO_RGB_ERROR, en);
    } else if (d->open && d->looked_up && d->text) {
        size_t len = strlen(d->text);
        if (body->len)
            vjo_styled_puts(body, "\n", VJO_RGB_DIM, en);
        vjo_styled_puts(body, cfg->japanese_only_selection && d->cursor >= len ? line_no_japanese : line_no_entry,
                        VJO_RGB_DIM, en);
    }
    for (int i = 0; i < warnings; i++) {
        if (body->len)
            vjo_styled_puts(body, "\n", VJO_RGB_ERROR, en);
        vjo_styled_puts(body, "config.ini: ", VJO_RGB_ERROR, en);
        vjo_styled_puts(body, cfg->warnings[i], VJO_RGB_ERROR, en);
    }
}

const VjoEntryList *rubi_dict_entries(const RubiDict *d)
{
    return d->open && d->looked_up && d->data.list.n_entries > 0 ? &d->data.list : NULL;
}

VjoPlatform *rubi_dict_platform(RubiDict *d)
{
    return d->open ? &d->platform : NULL;
}

/* Up to `chars` characters of s (stopping at a control character), whole, into out (cap bytes). */
static void log_text(char *out, size_t cap, const char *s, int chars)
{
    size_t len = strlen(s), i = 0;
    while (i < len && chars-- > 0) {
        size_t j = i;
        uint32_t cp = vjo_utf8_next(s, len, &j);
        if (cp < 0x20 || j >= cap)
            break;
        i = j;
    }
    memcpy(out, s, i);
    out[i] = 0;
}

/* The entry's dictionary: its file's title, else the "[name]" first line the converter gives a definition. */
static void entry_source(const VjoVocab *v, char *out, size_t cap)
{
    const char *m, *close, *nl;
    out[0] = 0;
    if (v->dictionary) {
        log_text(out, cap, v->dictionary, 31);
        return;
    }
    if (!v->n_meanings || !(m = v->meanings[0]) || m[0] != '[')
        return;
    nl = strchr(m, '\n');
    close = strchr(m, ']');
    if (close && (!nl || close < nl) && (size_t)(close - m - 1) < cap) {
        memcpy(out, m + 1, (size_t)(close - m - 1));
        out[close - m - 1] = 0;
    }
}

int rubi_dict_log_line(const RubiDict *d, const RubiDictLookup *l, char *out, size_t cap)
{
    char query[33], head[32], reading[32], source[32], dict[8], rank[VJO_RANK_BADGE_MAX];
    const VjoOverlayData *o = &d->data;
    const VjoEntry *e = rubi_dict_entries(d) ? &o->list.entries[0] : NULL;
    const char *text = d->text ? d->text : "";
    size_t len = strlen(text);
    int files, page = o->page, n;
    if (!d->open || !d->cfg) { /* a failed open or after the close: the lookup's rc, nothing else to say */
        n = vjo_snprintf(out, cap, "lookup: the dictionary is not open, rc=%d", l ? l->rc : 0);
        return n < 0 || !cap ? 0 : (size_t)n >= cap ? (int)cap - 1 : n;
    }
    files = vjo_local_names_count(d->cfg->local_dictionaries);
    int file = files == 1 ? 1 : o->pages && page >= 0 && page < o->pages->count ? o->pages->page[page].dict + 1 : 0;
    query[0] = head[0] = reading[0] = source[0] = rank[0] = 0;
    if (d->cursor <= len)
        log_text(query, sizeof(query), text + d->cursor, 8);
    if (e) {
        log_text(head, sizeof(head), e->vocab->spelling, 10);
        if (e->vocab->reading != e->vocab->spelling)
            log_text(reading, sizeof(reading), e->vocab->reading, 10);
        entry_source(e->vocab, source, sizeof(source));
        vjo_rank_badge(rank, e->vocab->rank, o->list.source);
    }
    if (!e)
        vjo_snprintf(dict, sizeof(dict), "-");
    else if (file)
        vjo_snprintf(dict, sizeof(dict), "%d/%d", file, files);
    else
        vjo_snprintf(dict, sizeof(dict), "?/%d", files);
    n = vjo_snprintf(out, cap,
                        "lookup cursor at %u: %d chars, dictionary %s, page %d/%d, %u reads %u B, rc=%d, %u ms; "
                        "\"%s\" -> %s%s%s%s%s%s%s%s; reads %u ms, %u seeks, arena %u/%u B",
                        (unsigned)d->cursor, l->chars, dict, page + 1, vjo_overlay_page_count(o), (unsigned)l->io.reads,
                        (unsigned)l->io.bytes, l->rc, (unsigned)(l->us / 1000u), query, e ? head : "no entry",
                        reading[0] ? " (" : "", reading, reading[0] ? ")" : "", source[0] ? " [" : "", source,
                        source[0] ? "]" : "", rank, (unsigned)(l->io.read_us / 1000u), (unsigned)l->io.seeks,
                        (unsigned)l->arena_peak, (unsigned)d->arena.size);
    /* what was written, not snprintf's whole length */
    return n < 0 || !cap ? 0 : (size_t)n >= cap ? (int)cap - 1 : n;
}

void rubi_dict_close(RubiDict *d)
{
    if (d->open)
        vjo_local_session_close(d->platform.local_session);
    /* Everything but the file slots: a file the session did not close stays visible (rubi_dict_io_open_files). */
    memset(&d->platform, 0, sizeof(d->platform));
    memset(&d->arena, 0, sizeof(d->arena));
    memset(&d->data, 0, sizeof(d->data));
    d->cfg = NULL;
    d->error = NULL;
    d->text = NULL;
    d->cursor = 0;
    d->looked_up = d->open = 0;
}
