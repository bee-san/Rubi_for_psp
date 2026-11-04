#include "check.h"
#include "rubi_ledger.h"

int main(void)
{
    static const RubiLedgerItem items[] = {
        {"module", RUBI_POOL_KERNEL, 16384},
        {"stack", RUBI_POOL_KERNEL, 4096},
        {"hook", RUBI_POOL_GAME, 4096},
        {"font", RUBI_POOL_EXTRA, 1000},
        {"bad pool", 7, 100},
    };
    RubiLedger l;
    rubi_ledger_init(&l, items, 5);
    CHECK(rubi_ledger_take(&l, 0, 16384) == RUBI_LEDGER_OK);
    CHECK(rubi_ledger_take(&l, 1, 4096) == RUBI_LEDGER_OK);
    CHECK(rubi_ledger_pool_current(&l, RUBI_POOL_KERNEL) == 20480);
    /* over budget: refused, nothing counted */
    CHECK(rubi_ledger_take(&l, 1, 1) == RUBI_LEDGER_E_OVER_BUDGET);
    CHECK(rubi_ledger_current(&l, 1) == 4096 && l.refused == 1);
    CHECK(rubi_ledger_take(&l, 3, 1001) == RUBI_LEDGER_E_OVER_BUDGET);
    CHECK(rubi_ledger_take(&l, 3, 0xFFFFFFFFu) == RUBI_LEDGER_E_OVER_BUDGET);
    CHECK(rubi_ledger_pool_current(&l, RUBI_POOL_EXTRA) == 0);
    /* unknown items and pools */
    CHECK(rubi_ledger_take(&l, 4, 1) == RUBI_LEDGER_E_UNKNOWN);
    CHECK(rubi_ledger_take(&l, 9, 1) == RUBI_LEDGER_E_UNKNOWN);
    CHECK(rubi_ledger_take(&l, -1, 1) == RUBI_LEDGER_E_UNKNOWN);
    CHECK(rubi_ledger_pool_current(&l, 3) == 0 && rubi_ledger_pool_current(&l, -1) == 0);
    /* give back: never below zero, peaks stay */
    CHECK(rubi_ledger_take(&l, 3, 600) == RUBI_LEDGER_OK);
    CHECK(rubi_ledger_take(&l, 3, 400) == RUBI_LEDGER_OK);
    rubi_ledger_give(&l, 3, 600);
    CHECK(rubi_ledger_current(&l, 3) == 400 && rubi_ledger_peak(&l, 3) == 1000);
    rubi_ledger_give(&l, 3, 5000);
    CHECK(rubi_ledger_current(&l, 3) == 0 && rubi_ledger_pool_current(&l, RUBI_POOL_EXTRA) == 0);
    CHECK(rubi_ledger_pool_peak(&l, RUBI_POOL_EXTRA) == 1000);
    /* the extra pool reads 0 after a close: every take given back */
    CHECK(rubi_ledger_pool_current(&l, RUBI_POOL_EXTRA) == 0);
    /* names */
    CHECK(rubi_ledger_pool_name(RUBI_POOL_GAME)[0] == 'g' && rubi_ledger_pool_name(9)[0] == '?');
    /* n is clamped */
    rubi_ledger_init(&l, items, 99);
    CHECK(l.n == RUBI_LEDGER_MAX_ITEMS);
    rubi_ledger_init(&l, items, -3);
    CHECK(l.n == 0 && rubi_ledger_take(&l, 0, 1) == RUBI_LEDGER_E_UNKNOWN);
    /* pool limits: a take within its item's budget is still refused over the pool's limit */
    {
        static const RubiLedgerItem two[] = {{"a", RUBI_POOL_EXTRA, 1000}, {"b", RUBI_POOL_EXTRA, 1000}};
        RubiLedger p;
        rubi_ledger_init(&p, two, 2);
        rubi_ledger_set_limit(&p, RUBI_POOL_EXTRA, 1500);
        CHECK(rubi_ledger_take(&p, 0, 1000) == RUBI_LEDGER_OK);
        CHECK(rubi_ledger_take(&p, 1, 600) == RUBI_LEDGER_E_OVER_POOL);
        CHECK(rubi_ledger_current(&p, 1) == 0 && rubi_ledger_pool_current(&p, RUBI_POOL_EXTRA) == 1000);
        CHECK(rubi_ledger_take(&p, 1, 500) == RUBI_LEDGER_OK);
        CHECK(rubi_ledger_pool_current(&p, RUBI_POOL_EXTRA) == 1500 && p.refused == 1);
        rubi_ledger_give(&p, 0, 1000);
        CHECK(rubi_ledger_take(&p, 1, 400) == RUBI_LEDGER_OK);
        rubi_ledger_set_limit(&p, 9, 1); /* ignored */
        CHECK(rubi_alloc_rounded(1) == 256 && rubi_alloc_rounded(256) == 256 && rubi_alloc_rounded(257) == 512);
        CHECK(rubi_alloc_rounded(0) == 0 && rubi_alloc_rounded(0xFFFFFFFFu) == 0xFFFFFFFFu);
    }
    rubi_ledger_give(NULL, 0, 1);
    CHECK(rubi_ledger_take(NULL, 0, 1) == RUBI_LEDGER_E_UNKNOWN);
    DONE();
}
