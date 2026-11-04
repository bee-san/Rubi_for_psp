/* The budget header's pools fit their limits (tools/check_ledger.py checks the same with the built modules). */
#include "check.h"
#include "rubi_ledger_budget.h"

_Static_assert(RUBI_WORST_KERNEL <= RUBI_LIMIT_KERNEL, "kernel pool over its limit");
_Static_assert(RUBI_WORST_GAME <= RUBI_LIMIT_GAME, "game pool over its limit");
_Static_assert(RUBI_WORST_EXTRA <= RUBI_LIMIT_EXTRA, "extra pool over its limit");
_Static_assert(RUBI_HOOK_SITES_MAX * (RUBI_HOOK_TRAMPOLINE + RUBI_HOOK_SLOT) + RUBI_HOOK_HEADER <= RUBI_BUDGET_HOOK_BLOCK,
               "hook block too small for its sites");

int main(void)
{
    CHECK(RUBI_BUDGET_FRAME_BACKUP == 522240u);
    CHECK(RUBI_WORST_EXTRA == 2595147u);
    CHECK(RUBI_WORST_EXTRA_OCR == 1098059u);
    CHECK(RUBI_WORST_KERNEL == 53248u);
    DONE();
}
