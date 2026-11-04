/* The log ring: 2 KiB in the module's bss. Lines are written to log.txt only at start, while the overlay is open
 * (the game is frozen) and as the game ends (design §11), never from a game thread. */
#include <pspkernel.h>
#include <stdarg.h>
#include <string.h>
#include "rubi.h"
#include "../include/rubi_fmt.h"
#include "../include/rubi_ledger_budget.h"

#define RING ((int)RUBI_LOG_RING) /* in the module's bss, inside the module's budget row */
#define LINE 192
#define LOG_KEEP (64 * 1024)

static char ring[RING];
static int used;
static int dropped;
static int flushing; /* a flush owns ring[0..its snapshot) while it writes */

/* RubiMain, RubiUi (through RubiHost.log), module_start and the exit may log at once: a line goes into the ring with
 * interrupts suspended (one copy of at most LINE bytes), never from a game thread. */
void rubi_log(const char *fmt, ...)
{
    char line[LINE];
    va_list ap;
    int n;
    unsigned s;
    uint32_t t = (uint32_t)sceKernelGetSystemTimeLow() / 1000u; /* ms since power-on, wraps after 71 minutes */
    n = rubi_fmt(line, LINE, "[%u.%03u] ", (unsigned)(t / 1000u), (unsigned)(t % 1000u));
    va_start(ap, fmt);
    n += rubi_vfmt(line + n, LINE - n, fmt, ap);
    va_end(ap);
    if (n > LINE - 2)
        n = LINE - 2;
    line[n++] = '\n';
    s = rubi_lock();
    if (used + n > RING)
        dropped++;
    else {
        memcpy(ring + used, line, (size_t)n);
        used += n;
    }
    rubi_unlock(s);
}

/* Appends the ring to log.txt. One flush at a time: the lines it wrote leave the ring, lines logged meanwhile stay. */
int rubi_log_flush(void)
{
    char path[RUBI_PATH_MAX + 16], note[64];
    int rc, n, k = 0;
    unsigned s = rubi_lock();
    if (flushing || (!used && !dropped)) {
        rubi_unlock(s);
        return 0;
    }
    if (dropped) {
        k = rubi_fmt(note, sizeof(note), "(%d log lines dropped: the ring was full)\n", dropped);
        if (used + k <= RING) {
            memcpy(ring + used, note, (size_t)k);
            used += k;
            dropped = 0;
        }
    }
    flushing = 1;
    n = used;
    rubi_unlock(s);
    rubi_path(path, sizeof(path), "log.txt");
    rc = rubi_io_append(path, ring, n);
    s = rubi_lock();
    memmove(ring, ring + n, (size_t)(used - n)); /* at most 2 KiB with interrupts suspended */
    used -= n;
    flushing = 0;
    rubi_unlock(s);
    return rc;
}

int rubi_log_flushing(void) { return flushing; }

/* At start, before the game runs: a log.txt over 64 KiB becomes log.old.txt (replacing the older one), one rename
 * and no copy (design §11). */
void rubi_log_trim_at_start(void)
{
    char path[RUBI_PATH_MAX + 16], old[RUBI_PATH_MAX + 16];
    rubi_path(path, sizeof(path), "log.txt");
    if (rubi_io_size(path) <= LOG_KEEP)
        return;
    rubi_path(old, sizeof(old), "log.old.txt");
    sceIoRemove(old);
    sceIoRename(path, old);
}
