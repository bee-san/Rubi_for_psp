#include "../include/rubi_preflight.h"
#include "../include/rubi_ledger_budget.h"

#define PHYS(a) ((a) & 0x1FFFFFFFu)

uint32_t rubi_tier_bytes(int tier)
{
    switch (tier) {
    case RUBI_OPEN_FULL: return RUBI_WORST_EXTRA;
    case RUBI_OPEN_NO_OCR: return RUBI_TIER_NO_OCR;
    case RUBI_OPEN_MESSAGE: return RUBI_TIER_MESSAGE_ONLY;
    default: return 0;
    }
}

const char *rubi_tier_name(int tier)
{
    switch (tier) {
    case RUBI_OPEN_FULL: return "full";
    case RUBI_OPEN_NO_OCR: return "no OCR";
    case RUBI_OPEN_MESSAGE: return "message only";
    default: return "log only";
    }
}

static uint32_t reserve_of(int pid, int ppsspp)
{
    if (ppsspp)
        return RUBI_RESERVE_PPSSPP_P1;
    return pid == 9 ? RUBI_RESERVE_P9 : pid == 11 ? RUBI_RESERVE_P11 : RUBI_RESERVE_P8;
}

static int best_tier(int32_t largest, uint32_t reserve)
{
    int t;
    uint32_t have = largest > 0 ? (uint32_t)largest : 0;
    for (t = RUBI_OPEN_FULL; t < RUBI_OPEN_LOG_ONLY; t++)
        if (have >= reserve && have - reserve >= rubi_tier_bytes(t))
            return t;
    return RUBI_OPEN_LOG_ONLY;
}

static int overlaps(uint32_t a, uint32_t alen, uint32_t b, uint32_t blen)
{
    uint64_t a0 = PHYS(a), a1 = (uint64_t)PHYS(a) + alen, b0 = PHYS(b), b1 = (uint64_t)PHYS(b) + blen;
    return a0 < b1 && b0 < a1;
}

static void check_candidate(const RubiProbeOps *o, RubiCandidate *c, uint32_t p2_start, uint32_t p2_size)
{
    c->rc = o->query(o->ctx, c->pid, &c->start, &c->size, &c->attr);
    if (c->rc < 0)
        c->why = "does not exist";
    else if (c->size == 0)
        c->why = "size 0";
    else if (c->attr != RUBI_ATTR_EXTRA)
        c->why = "attribute is not 12";
    else if (p2_size && overlaps(c->start, c->size, p2_start, p2_size))
        c->why = "inside P2";
    else
        c->passed = 1;
}

void rubi_preflight(const RubiProbeOps *o, int ppsspp, uint32_t p2_start, uint32_t p2_size, RubiPreflight *out)
{
    static const int order[RUBI_PREFLIGHT_MAX] = {9, 11, 8};
    int i, best = RUBI_OPEN_LOG_ONLY;
    out->n = ppsspp ? 1 : RUBI_PREFLIGHT_MAX;
    out->chosen = out->partition = -1;
    out->tier = RUBI_OPEN_LOG_ONLY;
    out->limit = 0;
    out->full_need = 0;
    for (i = 0; i < out->n; i++) {
        RubiCandidate *c = &out->c[i];
        c->pid = ppsspp ? 1 : order[i];
        c->rc = 0;
        c->start = c->size = c->attr = 0;
        c->passed = 0;
        c->why = "";
        c->total_free = c->largest = -1;
        c->reserve = reserve_of(c->pid, ppsspp);
        c->tier = RUBI_OPEN_LOG_ONLY;
        if (ppsspp)
            c->passed = 1; /* PPSSPP has no query; its free-size calls return an error for a partition it lacks */
        else
            check_candidate(o, c, p2_start, p2_size);
        if (!c->passed)
            continue;
        c->total_free = o->total_free(o->ctx, c->pid);
        c->largest = o->max_free(o->ctx, c->pid);
        if (c->total_free < 0 || c->largest < 0) {
            c->passed = 0;
            c->why = "free size unavailable";
            continue;
        }
        c->tier = best_tier(c->largest, c->reserve);
        if (c->tier < best) {
            best = c->tier;
            out->chosen = i;
        }
    }
    for (i = 0; i < out->n; i++)
        if (out->c[i].passed && (!out->full_need || out->chosen == i))
            out->full_need = RUBI_WORST_EXTRA + out->c[i].reserve;
    if (out->chosen >= 0) {
        uint32_t bytes = rubi_tier_bytes(best);
        out->partition = out->c[out->chosen].pid;
        out->tier = best;
        out->limit = bytes < RUBI_LIMIT_EXTRA ? bytes : RUBI_LIMIT_EXTRA;
    }
}
