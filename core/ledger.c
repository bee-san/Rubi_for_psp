#include "../include/rubi_ledger.h"

static int known(const RubiLedger *l, int item)
{
    return l && l->items && item >= 0 && item < l->n && l->items[item].pool < RUBI_POOLS;
}

void rubi_ledger_init(RubiLedger *l, const RubiLedgerItem *items, int n)
{
    int i;
    if (!l)
        return;
    l->items = items;
    l->n = n < 0 ? 0 : (n > RUBI_LEDGER_MAX_ITEMS ? RUBI_LEDGER_MAX_ITEMS : n);
    for (i = 0; i < RUBI_LEDGER_MAX_ITEMS; i++)
        l->current[i] = l->peak[i] = 0;
    for (i = 0; i < RUBI_POOLS; i++)
        l->pool_current[i] = l->pool_peak[i] = l->pool_limit[i] = 0;
    l->refused = 0;
}

void rubi_ledger_set_limit(RubiLedger *l, int pool, uint32_t limit)
{
    if (l && pool >= 0 && pool < RUBI_POOLS)
        l->pool_limit[pool] = limit;
}

int rubi_ledger_take(RubiLedger *l, int item, uint32_t bytes)
{
    uint32_t cur;
    int pool;
    if (!known(l, item))
        return RUBI_LEDGER_E_UNKNOWN;
    cur = l->current[item];
    if (bytes > l->items[item].budget || cur > l->items[item].budget - bytes) {
        l->refused++;
        return RUBI_LEDGER_E_OVER_BUDGET;
    }
    pool = l->items[item].pool;
    if (l->pool_limit[pool] && (bytes > l->pool_limit[pool] || l->pool_current[pool] > l->pool_limit[pool] - bytes)) {
        l->refused++;
        return RUBI_LEDGER_E_OVER_POOL;
    }
    l->current[item] = cur + bytes;
    if (l->current[item] > l->peak[item])
        l->peak[item] = l->current[item];
    l->pool_current[pool] += bytes;
    if (l->pool_current[pool] > l->pool_peak[pool])
        l->pool_peak[pool] = l->pool_current[pool];
    return RUBI_LEDGER_OK;
}

void rubi_ledger_give(RubiLedger *l, int item, uint32_t bytes)
{
    int pool;
    if (!known(l, item))
        return;
    pool = l->items[item].pool;
    if (bytes > l->current[item])
        bytes = l->current[item];
    l->current[item] -= bytes;
    l->pool_current[pool] = bytes > l->pool_current[pool] ? 0 : l->pool_current[pool] - bytes;
}

uint32_t rubi_ledger_current(const RubiLedger *l, int item) { return known(l, item) ? l->current[item] : 0; }
uint32_t rubi_ledger_peak(const RubiLedger *l, int item) { return known(l, item) ? l->peak[item] : 0; }
uint32_t rubi_ledger_pool_current(const RubiLedger *l, int pool)
{
    return l && pool >= 0 && pool < RUBI_POOLS ? l->pool_current[pool] : 0;
}
uint32_t rubi_ledger_pool_peak(const RubiLedger *l, int pool)
{
    return l && pool >= 0 && pool < RUBI_POOLS ? l->pool_peak[pool] : 0;
}

const char *rubi_ledger_pool_name(int pool)
{
    switch (pool) {
    case RUBI_POOL_KERNEL: return "kernel";
    case RUBI_POOL_GAME: return "game";
    case RUBI_POOL_EXTRA: return "extra";
    default: return "?";
    }
}
