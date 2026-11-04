/* The boot decision as the resident module uses it (plugin/boot.c): Rubi for Vita's vjo_boot_decide with the PSP's
 * stages in Rubi's numbering (1 started, 2 hooks, 3 RubiMain runs, 4 ok) and inert for a start that unloads itself. */
#include <string.h>
#include "check.h"
#include "boot_guard.h"

static VjoBootRecord after(const VjoBootRecord *prev)
{
    VjoBootRecord r;
    vjo_boot_decide(prev, 1, &r);
    return r;
}

int main(void)
{
    VjoBootRecord r, p;
    char line[VJO_BOOT_RECORD_MAX];
    /* first start after an install: normal */
    r = after(NULL);
    CHECK(r.mode == VJO_BOOT_NORMAL && r.seq == 1 && r.stage == 1 && r.failures == 0);
    /* a normal start that reached ok: the next is normal */
    vjo_boot_mark(&r, 4);
    p = after(&r);
    CHECK(p.mode == VJO_BOOT_NORMAL && p.failures == 0 && p.seq == 2);
    /* a normal start that stopped before ok (the game crashed, or quit in its first 10 s): the next is safe */
    vjo_boot_mark(&p, 3);
    r = after(&p);
    CHECK(r.mode == VJO_BOOT_SAFE && r.failures == 1);
    /* the safe start unloads itself (inert): complete, so the next is normal again */
    r.inert = 1;
    CHECK(vjo_boot_complete(&r));
    p = after(&r);
    CHECK(p.mode == VJO_BOOT_NORMAL && p.failures == 1);
    /* ... which fails again: safe, failures 2, and every start after it stays safe */
    r = after(&p);
    CHECK(r.mode == VJO_BOOT_SAFE && r.failures == 2);
    r.inert = 1;
    p = after(&r);
    CHECK(p.mode == VJO_BOOT_SAFE && p.failures == 2);
    /* format and parse round-trip, as boot.txt holds it */
    CHECK(vjo_boot_format(&p, line, sizeof(line)) > 0);
    CHECK(!strncmp(line, "vjoboot1 seq=", 13));
    memset(&r, 0, sizeof(r));
    CHECK(vjo_boot_parse(line, (int)strlen(line), &r) == 0 && r.seq == p.seq && r.mode == p.mode && r.failures == 2);
    CHECK(vjo_boot_parse("garbage", 7, &r) != 0);
    DONE();
}
