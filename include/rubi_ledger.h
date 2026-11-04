/* The memory ledger: current and peak bytes per named item and per pool, each item's budget and each pool's limit
 * from include/rubi_ledger_budget.h. A take that would put an item over its budget or its pool over its limit is
 * refused and not counted, so a wrong size or a sequencing bug fails the allocation (and the caller degrades)
 * instead of overrunning the pool. Plain C, no libc, and not thread-safe by itself: the wrappers (plugin/mem.c,
 * ui/mem.c) suspend interrupts around every call, so RubiMain and RubiUi can share one ledger. Never called from a
 * hook on a game thread. docs/design.md §3.5. */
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
#define RUBI_LEDGER_E_OVER_POOL   -3 /* the pool would exceed its limit; nothing counted */

/* The firmware rounds every allocation up to 256 B [cited: uOFW src/kd/sysmem/partition.c:562]; the wrappers count
 * what it takes. */
#define RUBI_ALLOC_ROUND 256u
static inline uint32_t rubi_alloc_rounded(uint32_t bytes)
{
    return bytes > 0xFFFFFFFFu - (RUBI_ALLOC_ROUND - 1u) ? 0xFFFFFFFFu : (bytes + RUBI_ALLOC_ROUND - 1u) & ~(RUBI_ALLOC_ROUND - 1u);
}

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
    uint32_t pool_limit[RUBI_POOLS]; /* 0: no limit */
    uint32_t refused; /* takes refused, for the log */
} RubiLedger;

/* items[0..n) describe the items; n is clamped to RUBI_LEDGER_MAX_ITEMS. No pool has a limit until one is set. */
void rubi_ledger_init(RubiLedger *l, const RubiLedgerItem *items, int n);
/* A pool's limit (0: none). */
void rubi_ledger_set_limit(RubiLedger *l, int pool, uint32_t limit);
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
