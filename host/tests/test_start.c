#include <string.h>
#include "check.h"
#include "rubi_start.h"

int main(void)
{
    int s, d, l;
    /* every combination: safe wins, then no disc, then L */
    for (s = 0; s < 2; s++)
        for (d = 0; d < 2; d++)
            for (l = 0; l < 2; l++) {
                int r = rubi_start_decide(s, d, l);
                if (s)
                    CHECK(r == RUBI_START_INERT_SAFE);
                else if (!d)
                    CHECK(r == RUBI_START_INERT_NO_DISC);
                else if (l)
                    CHECK(r == RUBI_START_INERT_L_HELD);
                else
                    CHECK(r == RUBI_START_RUN);
            }
    /* L + R resets and wins over L; L alone skips Rubi */
    CHECK(rubi_start_wants_reset(RUBI_START_BTN_L | RUBI_START_BTN_R) && !rubi_start_l_held(RUBI_START_BTN_L | RUBI_START_BTN_R));
    CHECK(!rubi_start_wants_reset(RUBI_START_BTN_L) && rubi_start_l_held(RUBI_START_BTN_L));
    CHECK(!rubi_start_wants_reset(RUBI_START_BTN_R) && !rubi_start_l_held(RUBI_START_BTN_R));
    CHECK(!rubi_start_wants_reset(0) && !rubi_start_l_held(0));
    CHECK(rubi_start_wants_reset(0xFFFFu));
    CHECK(rubi_start_reason(RUBI_START_RUN, 0)[0] == 0);
    CHECK(strstr(rubi_start_reason(RUBI_START_INERT_SAFE, 1), "until boot.txt is reset") != NULL);
    CHECK(strstr(rubi_start_reason(RUBI_START_INERT_SAFE, 0), "did not complete") != NULL);
    CHECK(strstr(rubi_start_reason(RUBI_START_INERT_NO_DISC, 0), "no disc ID") != NULL);
    DONE();
}
