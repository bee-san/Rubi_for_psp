#include "../include/rubi_session.h"
#include "../include/rubi_fmt.h"

static const char *const codes[RUBI_NOTES] = {"-", "wd", "busy", "mem", "open", "ui"};

const char *rubi_note_code(int note) { return note >= 0 && note < RUBI_NOTES ? codes[note] : "-"; }

int rubi_session_format(int open, int note, char out[RUBI_SESSION_BYTES])
{
    char line[RUBI_SESSION_BYTES];
    int n = rubi_fmt(line, sizeof(line), "rubisess1 open=%d note=%s", open ? 1 : 0, rubi_note_code(note)), i;
    for (i = 0; i < RUBI_SESSION_BYTES - 1; i++)
        out[i] = i < n ? line[i] : ' ';
    out[RUBI_SESSION_BYTES - 1] = '\n';
    return RUBI_SESSION_BYTES;
}

static int starts(const char *s, int n, const char *w)
{
    int i;
    for (i = 0; w[i]; i++)
        if (i >= n || s[i] != w[i])
            return 0;
    return i;
}

int rubi_session_parse(const char *text, int len, int *open, int *note)
{
    int pos = 0;
    *open = 0;
    *note = RUBI_NOTE_NONE;
    while (pos < len) {
        int end = pos, k;
        while (end < len && text[end] != '\n')
            end++;
        if ((k = starts(text + pos, end - pos, "rubisess1 "))) {
            int i = pos + k;
            while (i < end) {
                int j = i, m;
                while (j < end && text[j] != ' ')
                    j++;
                if ((m = starts(text + i, j - i, "open=")) && j - i == m + 1)
                    *open = text[i + m] == '1';
                else if ((m = starts(text + i, j - i, "note="))) {
                    int c;
                    for (c = 0; c < RUBI_NOTES; c++) {
                        const char *w = codes[c];
                        int l = 0;
                        while (w[l])
                            l++;
                        if (j - i - m == l && starts(text + i + m, l, w))
                            *note = c;
                    }
                }
                i = j + 1;
            }
            return 0;
        }
        pos = end + 1;
    }
    return -1;
}
