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
    r.seq = VJO_BOOT_MAX_SEQ;
    r.failures = VJO_BOOT_MAX_FAILURES;
    r.api = 9999;
    CHECK(rubi_bootrec_fixed(&r, out) == RUBI_BOOT_RECORD_BYTES);
    CHECK(vjo_boot_parse(out, RUBI_BOOT_RECORD_BYTES, &back) == 0 && back.seq == VJO_BOOT_MAX_SEQ);
    DONE();
}
