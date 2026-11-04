#include "../include/rubi_dprobe.h"
#include "../include/rubi_fmt.h"

static const char *const step_names[RUBI_STEPS] = {
    "none", "frame", "read", "nub", "load p1", "load p8", "load p9", "load p11",
    "thread p1", "thread p8", "thread p9", "thread p11",
};

int rubi_probe_slot(int pid)
{
    switch (pid) {
    case 1: return 0;
    case 8: return 1;
    case 9: return 2;
    case 11: return 3;
    default: return -1;
    }
}

const char *rubi_probe_step_name(int step)
{
    return step >= 0 && step < RUBI_STEPS ? step_names[step] : "?";
}

/* Skips the literal word at *p; -1 when it is not there. */
static int expect(const char **p, const char *end, const char *word)
{
    const char *s = *p;
    while (*word) {
        if (s >= end || *s != *word)
            return -1;
        s++;
        word++;
    }
    *p = s;
    return 0;
}

static int parse_uint(const char **p, const char *end, uint32_t base, uint32_t *out)
{
    uint32_t v = 0, d;
    int digits = 0;
    while (*p < end) {
        char c = **p;
        if (c >= '0' && c <= '9')
            d = (uint32_t)(c - '0');
        else if (base == 16u && c >= 'a' && c <= 'f')
            d = (uint32_t)(c - 'a') + 10u;
        else if (base == 16u && c >= 'A' && c <= 'F')
            d = (uint32_t)(c - 'A') + 10u;
        else
            break;
        if (v > (0xFFFFFFFFu - d) / base)
            return -1;
        v = v * base + d;
        digits++;
        (*p)++;
    }
    if (!digits)
        return -1;
    *out = v;
    return 0;
}

int rubi_probe_record_parse(const char *text, int n, RubiProbeRecord *r)
{
    const char *p = text, *end = text;
    uint32_t run, step, skip;
    if (!text || !r || n <= 0)
        return -1;
    while (end < text + n && *end != '\n' && *end)
        end++;
    if (expect(&p, end, "rubiprobe1 run=") || parse_uint(&p, end, 10u, &run) ||
        expect(&p, end, " step=") || parse_uint(&p, end, 10u, &step) ||
        expect(&p, end, " skip=0x") || parse_uint(&p, end, 16u, &skip))
        return -1;
    while (p < end && *p == ' ')
        p++;
    if (p != end || step >= (uint32_t)RUBI_STEPS)
        return -1;
    r->run = run;
    r->step = (int)step;
    r->skip = skip;
    return 0;
}

int rubi_probe_record_format(const RubiProbeRecord *r, char out[RUBI_PROBE_RECORD_BYTES])
{
    int n = rubi_fmt(out, RUBI_PROBE_RECORD_BYTES, "rubiprobe1 run=%u step=%d skip=0x%x", (unsigned)r->run, r->step,
                     (unsigned)r->skip);
    while (n < RUBI_PROBE_RECORD_BYTES - 1)
        out[n++] = ' ';
    out[RUBI_PROBE_RECORD_BYTES - 1] = '\n';
    return RUBI_PROBE_RECORD_BYTES;
}

int rubi_probe_record_next(const RubiProbeRecord *prev, RubiProbeRecord *next)
{
    int unfinished = RUBI_STEP_NONE;
    next->run = 1;
    next->step = RUBI_STEP_NONE;
    next->skip = 0;
    if (prev) {
        next->run = prev->run == 0xFFFFFFFFu ? prev->run : prev->run + 1u;
        next->skip = prev->skip;
        if (prev->step > RUBI_STEP_NONE && prev->step < RUBI_STEPS) {
            unfinished = prev->step;
            next->skip |= 1u << prev->step;
        }
    }
    return unfinished;
}

int rubi_probe_step_skipped(const RubiProbeRecord *r, int step)
{
    return step > RUBI_STEP_NONE && step < RUBI_STEPS && ((r->skip >> step) & 1u);
}

/* The nearest-rank index of the p-th percentile of n sorted samples. */
static int rank(int p, int n)
{
    int k = (p * n + 99) / 100;
    return k < 1 ? 0 : k - 1;
}

void rubi_stats(uint32_t *v, int n, RubiStats *s)
{
    uint32_t sum = 0;
    int i, j;
    s->n = s->min = s->mean = s->p50 = s->p90 = s->max = 0;
    if (!v || n <= 0)
        return;
    for (i = 1; i < n; i++) { /* insertion sort: n is the read test's 64 */
        uint32_t x = v[i];
        for (j = i; j > 0 && v[j - 1] > x; j--)
            v[j] = v[j - 1];
        v[j] = x;
    }
    for (i = 0; i < n; i++)
        sum = sum > 0xFFFFFFFFu - v[i] ? 0xFFFFFFFFu : sum + v[i];
    s->n = (uint32_t)n;
    s->min = v[0];
    s->max = v[n - 1];
    s->mean = sum / (uint32_t)n;
    s->p50 = v[rank(50, n)];
    s->p90 = v[rank(90, n)];
}

uint32_t rubi_rate_kibps(uint32_t bytes, uint32_t us)
{
    uint32_t kib = bytes >> 10, ms;
    if (!us)
        return 0;
    if (kib <= 4294u) /* kib * 1,000,000 stays below 2^32 */
        return kib * 1000000u / us;
    if (us < 1000u)
        return 0xFFFFFFFFu;
    ms = us / 1000u;
    return kib <= 4294967u ? kib * 1000u / ms : kib / ms * 1000u;
}

uint32_t rubi_lcg_next(uint32_t *state)
{
    *state = *state * 1664525u + 1013904223u;
    return *state;
}

void rubi_nub_init(RubiNub *nub)
{
    nub->n = nub->sum_x = nub->sum_y = nub->buttons = 0;
    nub->min_x = nub->min_y = 255;
    nub->max_x = nub->max_y = 0;
}

void rubi_nub_add(RubiNub *nub, uint8_t x, uint8_t y, uint32_t buttons)
{
    nub->n++;
    nub->sum_x += x;
    nub->sum_y += y;
    nub->buttons |= buttons;
    if (x < nub->min_x)
        nub->min_x = x;
    if (x > nub->max_x)
        nub->max_x = x;
    if (y < nub->min_y)
        nub->min_y = y;
    if (y > nub->max_y)
        nub->max_y = y;
}

static int off(int v) { return v < 128 ? 128 - v : v - 128; }

int rubi_nub_max_offset(const RubiNub *nub)
{
    int m = 0, a[4], i;
    if (!nub->n)
        return -1;
    a[0] = off(nub->min_x);
    a[1] = off(nub->max_x);
    a[2] = off(nub->min_y);
    a[3] = off(nub->max_y);
    for (i = 0; i < 4; i++)
        if (a[i] > m)
            m = a[i];
    return m;
}

int rubi_nub_line(const RubiNub *nub, uint32_t ms, char *out, int cap)
{
    if (!nub->n)
        return rubi_fmt(out, cap, "nub at rest: no samples in %u ms", (unsigned)ms);
    return rubi_fmt(out, cap, "nub at rest: %u samples in %u ms, x %u-%u mean %u, y %u-%u mean %u, at most %d from the "
                              "centre (128), buttons 0x%08x",
                    (unsigned)nub->n, (unsigned)ms, (unsigned)nub->min_x, (unsigned)nub->max_x,
                    (unsigned)(nub->sum_x / nub->n), (unsigned)nub->min_y, (unsigned)nub->max_y,
                    (unsigned)(nub->sum_y / nub->n), rubi_nub_max_offset(nub), (unsigned)nub->buttons);
}

const uint16_t rubi_bar_colours[RUBI_BARS] = {0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0x0000};

void rubi_bars565(uint16_t *px, int stride, int w, int h, int vertical)
{
    int x, y;
    if (!px || w <= 0 || h <= 0 || stride < w)
        return;
    for (y = 0; y < h; y++) {
        uint16_t *row = px + y * stride;
        if (vertical) {
            for (x = 0; x < w; x++)
                row[x] = rubi_bar_colours[x * RUBI_BARS / w];
        } else {
            uint16_t c = rubi_bar_colours[y * RUBI_BARS / h];
            for (x = 0; x < w; x++)
                row[x] = c;
        }
    }
}
