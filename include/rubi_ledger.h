/* The memory ledger: current and peak bytes per named item and per pool, and each item's budget from
 * include/rubi_ledger_budget.h. A take that would put an item over its budget is refused and not counted, so a
 * wrong size fails the allocation (and the caller degrades) instead of overrunning the pool. Plain C, no libc.
 * Called only from our own threads (never from a hook on a game thread). docs/design.md §3.5. */
#ifndef RUBI_LEDGER_H
#define RUBI_LEDGER_H
#include <stdint.h>

#define RUBI_POOL_KERNEL 0 /* P1, from game start to exit */
#define RUBI_POOL_GAME   1 /* P2, code-hook titles only */
#define RUBI_POOL_EXTRA  2 /* P9 / P8 / P11 (P1 under PPSSPP), only while the overlay is open */
#define RUBI_POOLS       3

#define RUBI_LEDGER_MAX_ITEMS 16

#define RUBI_LEDGER_OK            0
#define RUBI_LEDGER_E_UNKNOWN    -1 /* no such item */
#define RUBI_LEDGER_E_OVER_BUDGET -2 /* the item would exceed its budget; nothing counted */

typedef struct {
    const char *name; /* for logs: "text ring" */
    uint8_t pool;     /* RUBI_POOL_* */
    uint32_t budget;  /* the most this item may hold at once, bytes */
} RubiLedgerItem;

typedef struct {
    const RubiLedgerItem *items;
    int n;
    uint32_t current[RUBI_LEDGER_MAX_ITEMS];
    uint32_t peak[RUBI_LEDGER_MAX_ITEMS];
    uint32_t pool_current[RUBI_POOLS];
    uint32_t pool_peak[RUBI_POOLS];
    uint32_t refused; /* takes refused over budget, for the log */
} RubiLedger;

/* items[0..n) describe the items; n is clamped to RUBI_LEDGER_MAX_ITEMS. */
void rubi_ledger_init(RubiLedger *l, const RubiLedgerItem *items, int n);
/* Counts bytes taken for item; RUBI_LEDGER_E_* when refused (then nothing is counted). */
int rubi_ledger_take(RubiLedger *l, int item, uint32_t bytes);
/* Counts bytes given back; never below zero. */
void rubi_ledger_give(RubiLedger *l, int item, uint32_t bytes);
uint32_t rubi_ledger_current(const RubiLedger *l, int item);
uint32_t rubi_ledger_peak(const RubiLedger *l, int item);
uint32_t rubi_ledger_pool_current(const RubiLedger *l, int pool);
uint32_t rubi_ledger_pool_peak(const RubiLedger *l, int pool);
const char *rubi_ledger_pool_name(int pool);
#endif
