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
