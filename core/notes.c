/* What the next working open says for a session line's note (design §12): the UI module's only; the resident module
 * keeps the codes (core/session.c). */
#include "../include/rubi_session.h"

const char *rubi_note_message(int note)
{
    switch (note) {
    case RUBI_NOTE_WATCHDOG: return "Last time the overlay stopped responding and was closed (log.txt)";
    case RUBI_NOTE_BUSY: return "Last L + R: the game did not reach a frame within 0.5 s (loading?)";
    case RUBI_NOTE_MEMORY: return "Last L + R: not enough memory (log.txt)";
    case RUBI_NOTE_OPEN: return "The PSP stopped with the overlay open last time; it was off for that game";
    case RUBI_NOTE_UI: return "Reinstall Rubi: rubi_ui.prx is missing or from another build (log.txt)";
    default: return "";
    }
}
