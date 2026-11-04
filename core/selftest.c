#include "../include/rubi_selftest.h"
#include "../include/rubi_input.h"

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int same(const char *a, int alen, const char *b)
{
    int i;
    for (i = 0; i < alen; i++)
        if (!b[i] || lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
            return 0;
    return b[alen] == 0;
}

uint32_t rubi_selftest_button(const char *name, int len)
{
    static const struct {
        const char *name;
        uint32_t bit;
    } names[] = {
        {"l", RUBI_BTN_L}, {"r", RUBI_BTN_R}, {"start", RUBI_BTN_START}, {"select", RUBI_BTN_SELECT},
        {"up", RUBI_BTN_UP}, {"down", RUBI_BTN_DOWN}, {"left", RUBI_BTN_LEFT}, {"right", RUBI_BTN_RIGHT},
        {"cross", RUBI_BTN_CROSS}, {"circle", RUBI_BTN_CIRCLE}, {"square", RUBI_BTN_SQUARE},
        {"triangle", RUBI_BTN_TRIANGLE}, {"home", RUBI_BTN_HOME}, {"note", RUBI_BTN_NOTE},
    };
    unsigned i;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (same(name, len, names[i].name))
            return names[i].bit;
    return 0;
}

static int space(char c) { return c == ' ' || c == '\t' || c == '\r'; }

/* One "frame=N buttons=A|B" line in s[0..n): 1 and the step, or 0. */
static int parse_step(const char *s, int n, RubiScriptStep *st)
{
    int i = 6; /* after "frame=" */
    uint32_t frame = 0, buttons = 0;
    int digits = 0;
    while (i < n && s[i] >= '0' && s[i] <= '9' && digits < 9) {
        frame = frame * 10u + (uint32_t)(s[i++] - '0');
        digits++;
    }
    if (!digits || (i < n && !space(s[i])))
        return 0;
    while (i < n && space(s[i]))
        i++;
    if (n - i < 8 || !same(s + i, 8, "buttons="))
        return 0;
    i += 8;
    while (i < n && !space(s[i])) {
        int j = i;
        uint32_t bit;
        while (j < n && s[j] != '|' && !space(s[j]))
            j++;
        if (j > i) {
            if (j - i == 4 && same(s + i, 4, "none"))
                bit = 0;
            else if (!(bit = rubi_selftest_button(s + i, j - i)))
                return 0;
            buttons |= bit;
        }
        i = j < n && s[j] == '|' ? j + 1 : j;
    }
    while (i < n && space(s[i]))
        i++;
    if (i < n && s[i] != ';' && s[i] != '#')
        return 0;
    st->frame = frame;
    st->buttons = buttons;
    return 1;
}

/* "key = value" with key == want: the value's span, else 0. */
static int key_value(const char *s, int n, const char *want, const char **v, int *vlen)
{
    int i = 0, k = 0, e;
    while (i < n && !space(s[i]) && s[i] != '=')
        i++;
    if (!same(s, i, want))
        return 0;
    while (i < n && space(s[i]))
        i++;
    if (i >= n || s[i] != '=')
        return 0;
    i++;
    while (i < n && space(s[i]))
        i++;
    for (e = i; e < n && !space(s[e]) && s[e] != ';' && s[e] != '#'; e++)
        k++;
    *v = s + i;
    *vlen = k;
    return 1;
}

int rubi_selftest_parse(const char *text, int len, RubiScript *out)
{
    int pos = 0, line = 0;
    out->n = out->hang_ui = out->errors = out->first_bad = 0;
    while (text && pos < len) {
        int end = pos, n;
        const char *s, *v;
        int vlen;
        while (end < len && text[end] != '\n')
            end++;
        line++;
        s = text + pos;
        n = end - pos;
        pos = end + 1;
        while (n > 0 && space(*s)) {
            s++;
            n--;
        }
        while (n > 0 && space(s[n - 1]))
            n--;
        if (n == 0 || *s == ';' || *s == '#')
            continue;
        if (n >= 6 && same(s, 6, "frame=")) {
            RubiScriptStep st;
            if (!parse_step(s, n, &st) || out->n >= RUBI_SCRIPT_MAX ||
                (out->n && st.frame <= out->step[out->n - 1].frame)) {
                out->errors++;
                if (!out->first_bad)
                    out->first_bad = line;
                continue;
            }
            out->step[out->n++] = st;
        } else if (key_value(s, n, "hang_ui", &v, &vlen)) {
            static const char *const names[] = {"none", "block", "loop", "stuck", "draw", "close"};
            int k;
            out->hang_ui = RUBI_HANG_NONE;
            for (k = 1; k < (int)(sizeof(names) / sizeof(names[0])); k++)
                if (same(v, vlen, names[k]))
                    out->hang_ui = k;
        }
    }
    return out->n;
}

uint32_t rubi_selftest_buttons(const RubiScript *s, uint32_t frame, int *active)
{
    int lo = 0, hi;
    *active = 0;
    if (!s || s->n == 0 || frame < s->step[0].frame)
        return 0;
    *active = 1;
    hi = s->n - 1;
    while (lo < hi) { /* the last step at or before frame */
        int mid = (lo + hi + 1) / 2;
        if (s->step[mid].frame <= frame)
            lo = mid;
        else
            hi = mid - 1;
    }
    return s->step[lo].buttons;
}
