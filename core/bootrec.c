#include "../include/rubi_bootrec.h"

int rubi_bootrec_fixed(const VjoBootRecord *r, char out[RUBI_BOOT_RECORD_BYTES])
{
    int n = vjo_boot_format(r, out, RUBI_BOOT_RECORD_BYTES); /* up to 159 bytes and a NUL */
    if (n <= 0)
        return -1;
    if (out[n - 1] == '\n')
        n--;
    while (n < RUBI_BOOT_RECORD_BYTES - 1)
        out[n++] = ' ';
    out[RUBI_BOOT_RECORD_BYTES - 1] = '\n';
    return RUBI_BOOT_RECORD_BYTES;
}

int rubi_boot_poweroff_adjust(const VjoBootRecord *prev, int has_session, int prev_open, VjoBootRecord *next)
{
    if (!prev || !next || !has_session || prev_open || prev->mode != VJO_BOOT_NORMAL || vjo_boot_complete(prev) ||
        prev->stage < RUBI_BOOT_STAGE_HOOKS || next->failures == prev->failures)
        return 0;
    next->failures = prev->failures; /* Rubi's decision gave it failures + 1 (boot_guard.c:42) */
    return 1;
}
