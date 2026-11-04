/* boot.txt: Rubi for Vita's vjoboot1 line and decision (third_party/Rubi_for_vita core/boot_guard.c), with the PSP's
 * stages in Rubi's numbering: 1 started, 2 hooks installed, 4 ok (design §12; 3 is not used); then the session line
 * (core/session.c: open=0/1 and the note). Both lines are written together, 224 B in place, every time: one write. */
#include <pspkernel.h>
#include <string.h>
#include "rubi.h"
#include "boot_guard.h"
#include "../include/rubi_bootrec.h"
#include "../include/rubi_session.h"

#define RUBI_BOOT_API 1
#define FILE_BYTES (RUBI_BOOT_RECORD_BYTES + RUBI_SESSION_BYTES)

static VjoBootRecord rec;
static int sess_open; /* what the session line says */

static void write_record(void)
{
    char path[RUBI_PATH_MAX + 16], buf[FILE_BYTES];
    if (rubi_bootrec_fixed(&rec, buf) <= 0)
        return;
    rubi_session_format(sess_open, g_rubi.note, buf + RUBI_BOOT_RECORD_BYTES);
    rubi_path(path, sizeof(path), "boot.txt");
    rubi_io_write_in_place(path, buf, FILE_BYTES);
}

int rubi_boot_init(void)
{
    char path[RUBI_PATH_MAX + 16], text[FILE_BYTES + 1];
    VjoBootRecord prev;
    int n, have, session, open = 0, note = RUBI_NOTE_NONE;
    rubi_path(path, sizeof(path), "boot.txt");
    n = rubi_io_read(path, text, FILE_BYTES);
    have = n > 0 && vjo_boot_parse(text, n, &prev) == 0;
    session = n > 0 && rubi_session_parse(text, n, &open, &note) == 0;
    if (session) {
        sess_open = open; /* kept as it is until a normal start acts on it (rubi_session_start) */
        g_rubi.note = note;
    }
    vjo_boot_decide(have ? &prev : NULL, RUBI_BOOT_API, &rec);
    if (have && rubi_boot_poweroff_adjust(&prev, session, open, &rec))
        rubi_log("boot.txt: hooks in, overlay closed, no exit (a power-off?): no failure counted");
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

/* A normal start: a session that stopped with the overlay open keeps the overlay off this time (text capture stays),
 * and the next session's first open says why (design §12). A write at start. */
void rubi_session_start(void)
{
    if (!sess_open)
        return;
    g_rubi.overlay_off = 1;
    g_rubi.overlay_off_why = "boot.txt says open=1: the PSP stopped with the overlay open last time";
    g_rubi.note = RUBI_NOTE_OPEN;
    sess_open = 0;
    write_record();
}

/* While the game is frozen: open=1 after the freeze (the note was said: cleared). */
void rubi_session_mark(int open)
{
    sess_open = open;
    write_record();
}

/* A close before a suspend writes nothing (the Memory Stick goes down with it): open=0 is written with the next write,
 * at the next freeze or at the exit, so no write happens while the game runs (design §6.6). */
void rubi_session_forget_open(void) { sess_open = 0; }

/* While frozen, before the release: open=0 and, the first time, ok: one write (design §6.5, §12). */
void rubi_session_close_marks(void)
{
    sess_open = 0;
    vjo_boot_mark(&rec, 4);
    g_rubi.ok_written = 1;
    write_record();
}

/* The game ends (the reboot phase on a CFW, sceKernelExitGame under PPSSPP): no new file or module call from Rubi's
 * threads, an in-flight write may finish (at most 1 s), then ok, open=0 and the note in place, and the log ring with
 * the lines kept since the last write (the watchdog's among them). */
void rubi_exit_marks(void)
{
    int i;
    if (g_rubi.rebooting)
        return;
    g_rubi.rebooting = 1;
    for (i = 0; i < 100 && (g_rubi.io_busy > 0 || rubi_log_flushing()); i++)
        sceKernelDelayThread(10000); /* a card, history.csv or log write in flight finishes, at most 1 s */
    if (g_rubi.io_busy > 0 || rubi_log_flushing())
        rubi_log("exit: a write was still in flight after 1 s");
    sess_open = 0;
    vjo_boot_mark(&rec, 4);
    write_record();
#ifndef RUBI_DEBUG
    /* the hooks never log (a game thread): what the overlay was doing is said here, e.g. an exit chord's cancel */
    rubi_log("exit: boot.txt ok, open=0, note=%s; the overlay was %s (last end: %s)", rubi_note_code(g_rubi.note),
             g_rubi.fz.state == RUBI_FZ_IDLE ? "closed" : g_rubi.fz.state == RUBI_FZ_RELEASED ? "closing" : "opening",
             rubi_fz_reason_name(g_rubi.fz.reason));
#else
    rubi_log("exit: boot.txt ok, open=0");
#endif
    rubi_log_flush();
}
