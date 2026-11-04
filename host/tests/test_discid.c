#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "rubi_discid.h"

/* A minimal PARAM.SFO with one or two string entries. */
static int make_sfo(uint8_t *s, const char *key2, const char *val2)
{
    const char *k1 = "CATEGORY", *v1 = "UG";
    int keys = 20 + 2 * 16, klen = (int)strlen(k1) + 1 + (int)strlen(key2) + 1;
    int values = (keys + klen + 3) & ~3, n;
    memset(s, 0, 512);
    s[1] = 'P'; s[2] = 'S'; s[3] = 'F';
    s[4] = 1; s[5] = 1;
    s[8] = (uint8_t)keys; s[12] = (uint8_t)values; s[16] = 2;
    /* entry 0: CATEGORY */
    s[20] = 0; s[24] = 3; s[28] = 4; s[32] = 0;
    /* entry 1: key2 */
    s[36] = (uint8_t)(strlen(k1) + 1); s[40] = (uint8_t)(strlen(val2) + 1); s[44] = 16; s[48] = 4;
    memcpy(s + keys, k1, strlen(k1) + 1);
    memcpy(s + keys + strlen(k1) + 1, key2, strlen(key2) + 1);
    memcpy(s + values, v1, strlen(v1) + 1);
    memcpy(s + values + 4, val2, strlen(val2) + 1);
    n = values + 4 + 16;
    return n;
}

int main(void)
{
    char id[RUBI_DISCID_SIZE];
    uint8_t sfo[512];
    int n;
    CHECK(rubi_discid_from_umd_data("ULJM-05467|0000000000000001|0001|G", 34, id) && !strcmp(id, "ULJM05467"));
    CHECK(rubi_discid_from_umd_data("NPJH-50382", 10, id) && !strcmp(id, "NPJH50382"));
    CHECK(!rubi_discid_from_umd_data("ULJM05467|", 10, id) && id[0] == 0);
    CHECK(!rubi_discid_from_umd_data("ulj-05467|", 10, id));
    CHECK(!rubi_discid_from_umd_data("ULJM-0546", 9, id));
    CHECK(!rubi_discid_from_umd_data("ULJM-0546X", 10, id));
    CHECK(!rubi_discid_from_umd_data(NULL, 10, id));
    CHECK(rubi_discid_valid("ULJS00035") && !rubi_discid_valid("ULJS0003") && !rubi_discid_valid("ULJS000351"));
    n = make_sfo(sfo, "DISC_ID", "ULJM06022");
    CHECK(rubi_discid_from_sfo(sfo, n, id) && !strcmp(id, "ULJM06022"));
    n = make_sfo(sfo, "TITLE", "ULJM06022");
    CHECK(!rubi_discid_from_sfo(sfo, n, id) && id[0] == 0);
    n = make_sfo(sfo, "DISC_ID", "UL");
    CHECK(!rubi_discid_from_sfo(sfo, n, id));
    /* truncated files never read out of bounds: each cut is a heap copy of exactly that many bytes, so ASan sees a
     * read past it (a stack array would hide it: audit-rubi-psp-skeleton F7) */
    n = make_sfo(sfo, "DISC_ID", "ULJM06022");
    for (int cut = 0; cut <= n; cut++) {
        uint8_t *h = malloc(cut ? (size_t)cut : 1);
        memcpy(h, sfo, (size_t)cut);
        int ok = rubi_discid_from_sfo(h, cut, id);
        CHECK(cut == n ? ok == 1 : (ok == 0 || cut >= n - 7)); /* only a cut inside the value's padding can pass */
        free(h);
    }
    sfo[8] = 0xFF; sfo[9] = 0xFF;
    CHECK(!rubi_discid_from_sfo(sfo, n, id));
    sfo[0] = 1;
    CHECK(!rubi_discid_from_sfo(sfo, n, id));
    DONE();
}
