/* The budget header's pools fit their limits (tools/check_ledger.py checks the same with the built modules). */
#include "check.h"
#include "rubi_ledger_budget.h"

_Static_assert(RUBI_WORST_KERNEL <= RUBI_LIMIT_KERNEL, "kernel pool over its limit");
_Static_assert(RUBI_WORST_GAME <= RUBI_LIMIT_GAME, "game pool over its limit");
_Static_assert(RUBI_WORST_EXTRA <= RUBI_LIMIT_EXTRA, "extra pool over its limit");
_Static_assert(RUBI_WORST_EXTRA_OCR >= RUBI_WORST_EXTRA_READ, "the OCR job must be the largest job (RUBI_WORST_EXTRA)");
_Static_assert(RUBI_WORST_EXTRA_PROBE <= RUBI_WORST_EXTRA, "the debug probe must need less than an open");
_Static_assert(RUBI_HOOK_SITES_MAX * (RUBI_HOOK_TRAMPOLINE + RUBI_HOOK_SLOT) + RUBI_HOOK_HEADER <= RUBI_BUDGET_G_HOOK_BLOCK,
               "hook block too small for its sites");

int main(void)
{
    /* the design's figures (docs/design.md §3.3, §3.4) */
    CHECK(RUBI_BUDGET_XB_FRAME_BACKUP == 522240u);
    CHECK(RUBI_WORST_EXTRA_BASE == 1312768u);
    CHECK(RUBI_WORST_EXTRA_OCR == 1098059u);
    CHECK(RUBI_WORST_EXTRA_READ == 458752u);
    CHECK(RUBI_WORST_EXTRA == 2410827u);
    CHECK(RUBI_TIER_NO_OCR == 1771520u);
    CHECK(RUBI_TIER_MESSAGE == 364544u);
    CHECK(RUBI_WORST_EXTRA + RUBI_RESERVE_P9 == 3459403u);
    CHECK(RUBI_WORST_KERNEL == 74240u); /* design §3.3's 70,144 B with the display part's 52 KiB module row */
    /* the debug build's probe phase: the test module, its entry threads, a 32 KiB thread, the read buffer, a 565 frame */
    CHECK(RUBI_BUDGET_XP_FRAME == 278528u);
    CHECK(RUBI_WORST_EXTRA_PROBE == 708608u);
    CHECK(RUBI_MODULE_PROBE_DECLARED == 327680u);
    DONE();
}
