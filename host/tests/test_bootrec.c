/* boot.txt's record is always RUBI_BOOT_RECORD_BYTES and Rubi's parser reads it back (design §12). */
#include <string.h>
#include "check.h"
#include "rubi_bootrec.h"

int main(void)
{
    VjoBootRecord r, back;
    char out[RUBI_BOOT_RECORD_BYTES + 1];
    int seq;
    vjo_boot_decide(NULL, 1, &r);
    for (seq = 0; seq < 3; seq++) {
        memset(out, 'x', sizeof(out));
        CHECK(rubi_bootrec_fixed(&r, out) == RUBI_BOOT_RECORD_BYTES);
        CHECK(out[RUBI_BOOT_RECORD_BYTES - 1] == '\n' && out[RUBI_BOOT_RECORD_BYTES] == 'x');
        CHECK(memchr(out, '\n', RUBI_BOOT_RECORD_BYTES - 1) == NULL);
        CHECK(vjo_boot_parse(out, RUBI_BOOT_RECORD_BYTES, &back) == 0);
        CHECK(back.seq == r.seq && back.mode == r.mode && back.stage == r.stage && back.failures == r.failures);
        /* an older, longer file left after the record: the parser stops at the first newline */
        vjo_boot_decide(&back, 1, &r);
    }
    /* the power-off rule (design §12): a session that reached stage 2 with open=0 and was switched off */
    {
        VjoBootRecord a, b, c, d, e, f, g;
        int i;
        /* power-off, then power-off: one safe start each time, and never sticky */
        vjo_boot_decide(NULL, 1, &a);
        for (i = 0; i < 4; i++) {
            vjo_boot_mark(&a, RUBI_BOOT_STAGE_HOOKS); /* the hooks went in, then the power went off: no ok */
            vjo_boot_decide(&a, 1, &b);
            CHECK(b.mode == VJO_BOOT_SAFE && b.failures == 1);  /* Rubi's decision alone */
            CHECK(rubi_boot_poweroff_adjust(&a, 1, 0, &b) == 1 && b.failures == 0 && b.mode == VJO_BOOT_SAFE);
            b.inert = 1; /* the safe start unloads itself: complete */
            vjo_boot_decide(&b, 1, &a);
            CHECK(rubi_boot_poweroff_adjust(&b, 1, 0, &a) == 0); /* a safe start's record is never adjusted */
            CHECK(a.mode == VJO_BOOT_NORMAL && a.failures == 0);
        }
        /* power-off, then a crash at start (before stage 2): the crash counts one failure, as Rubi counts it */
        vjo_boot_decide(NULL, 1, &a);
        vjo_boot_mark(&a, RUBI_BOOT_STAGE_HOOKS);
        vjo_boot_decide(&a, 1, &b);
        rubi_boot_poweroff_adjust(&a, 1, 0, &b);
        b.inert = 1;
        vjo_boot_decide(&b, 1, &c); /* normal; it crashes at stage 1 */
        vjo_boot_decide(&c, 1, &d);
        CHECK(rubi_boot_poweroff_adjust(&c, 1, 0, &d) == 0 && d.mode == VJO_BOOT_SAFE && d.failures == 1);
        d.inert = 1;
        vjo_boot_decide(&d, 1, &e); /* normal again; a second crash at start makes safe mode sticky */
        CHECK(e.mode == VJO_BOOT_NORMAL && e.failures == 1);
        vjo_boot_decide(&e, 1, &f);
        CHECK(rubi_boot_poweroff_adjust(&e, 1, 0, &f) == 0 && f.failures == 2);
        f.inert = 1;
        vjo_boot_decide(&f, 1, &g);
        CHECK(g.mode == VJO_BOOT_SAFE && g.failures == 2);
        /* not a power-off: the overlay was open (open=1), the session line is missing, or the start completed */
        vjo_boot_decide(NULL, 1, &a);
        a.failures = 1;
        vjo_boot_mark(&a, RUBI_BOOT_STAGE_HOOKS);
        vjo_boot_decide(&a, 1, &b);
        CHECK(rubi_boot_poweroff_adjust(&a, 1, 1, &b) == 0 && b.failures == 2);
        CHECK(rubi_boot_poweroff_adjust(&a, 0, 0, &b) == 0 && b.failures == 2);
        vjo_boot_mark(&a, VJO_BOOT_STAGE_OK);
        vjo_boot_decide(&a, 1, &b);
        CHECK(rubi_boot_poweroff_adjust(&a, 1, 0, &b) == 0 && b.mode == VJO_BOOT_NORMAL && b.failures == 0);
        CHECK(rubi_boot_poweroff_adjust(NULL, 1, 0, &b) == 0);
    }
    r.seq = VJO_BOOT_MAX_SEQ;
    r.failures = VJO_BOOT_MAX_FAILURES;
    r.api = 9999;
    CHECK(rubi_bootrec_fixed(&r, out) == RUBI_BOOT_RECORD_BYTES);
    CHECK(vjo_boot_parse(out, RUBI_BOOT_RECORD_BYTES, &back) == 0 && back.seq == VJO_BOOT_MAX_SEQ);
    DONE();
}
