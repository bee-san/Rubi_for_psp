/* The boot record: Rubi for Vita's vjoboot1 line and decision (third_party/Rubi_for_vita core/boot_guard.c), with
 * the PSP's stages in Rubi's numbering: 1 started, 2 hooks installed, 4 ok (design §12; 3 is not used). */
#include <pspkernel.h>
#include <string.h>
#include "rubi.h"
#include "boot_guard.h"
#include "../include/rubi_bootrec.h"

#define RUBI_BOOT_API 1

static VjoBootRecord rec;

static void write_record(void)
{
    char path[RUBI_PATH_MAX + 16], line[RUBI_BOOT_RECORD_BYTES];
    int n = rubi_bootrec_fixed(&rec, line);
    if (n <= 0)
        return;
    rubi_path(path, sizeof(path), "boot.txt");
    rubi_io_write_in_place(path, line, n);
}

int rubi_boot_init(void)
{
    char path[RUBI_PATH_MAX + 16], text[VJO_BOOT_RECORD_MAX];
    VjoBootRecord prev;
    int n, have;
    rubi_path(path, sizeof(path), "boot.txt");
    n = rubi_io_read(path, text, sizeof(text) - 1);
    have = n > 0 && vjo_boot_parse(text, n, &prev) == 0;
    vjo_boot_decide(have ? &prev : NULL, RUBI_BOOT_API, &rec);
    write_record();
    return rec.mode == VJO_BOOT_SAFE;
}

void rubi_boot_mark(int stage)
{
    if (vjo_boot_mark(&rec, stage))
        write_record();
}

/* L + R held at start: a fresh record, as after an install (Rubi's decision with no previous record). */
void rubi_boot_reset(void)
{
    vjo_boot_decide(NULL, RUBI_BOOT_API, &rec);
    write_record();
}

int rubi_boot_sticky(void) { return rec.mode == VJO_BOOT_SAFE && rec.failures >= VJO_BOOT_STICKY_FAILURES; }

void rubi_boot_inert(void)
{
    rec.inert = 1;
    write_record();
}
