/* The running game's disc ID (design §5.1): PARAM.SFO's DISC_ID, else UMD_DATA.BIN, on disc0:. Both IDs of a title
 * (PSN and UMD) are in the catalogue, so either finds its profile; which one a PSN package's disc0: gives is checked on
 * a PSP (design §17). */
#include <pspkernel.h>
#include "rubi.h"

void rubi_discid_read(char out[RUBI_DISCID_SIZE])
{
    char buf[64];
    static uint8_t sfo[1024]; /* bss of the module, read once at start */
    int n = rubi_io_read("disc0:/PSP_GAME/PARAM.SFO", sfo, sizeof(sfo));
    if (n > 0 && rubi_discid_from_sfo(sfo, n, out))
        return;
    n = rubi_io_read("disc0:/UMD_DATA.BIN", buf, sizeof(buf));
    if (n > 0 && rubi_discid_from_umd_data(buf, n, out))
        return;
    out[0] = 0;
}
