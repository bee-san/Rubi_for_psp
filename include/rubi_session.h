/* The session line (design §12): boot.txt's second fixed-size line, after the 160 B vjoboot1 record, overwritten in
 * place like it:
 *
 *     rubisess1 open=0 note=-                                         (64 B: spaces, then '\n')
 *
 * open=1 is written after the freeze and open=0 before the release, both while the game is frozen, and in the reboot
 * phase; a start that finds open=1 (the console stopped with the overlay open) keeps the overlay off for that session.
 * note= is a short code the next working open says once (design §12's messages); the watchdog's note is kept in RAM
 * and written with the reboot phase's write. Rubi for Vita's parser reads only the first line, so this line is
 * invisible to it. Platform-neutral and host-tested; the settings part owns the notes' wording and adds codes here. */
#ifndef RUBI_SESSION_H
#define RUBI_SESSION_H
#define RUBI_SESSION_BYTES 64
#define RUBI_SESSION_OFFSET 160 /* RUBI_BOOT_RECORD_BYTES */

enum {
    RUBI_NOTE_NONE = 0,
    RUBI_NOTE_WATCHDOG, /* wd: the overlay stopped responding and was closed */
    RUBI_NOTE_BUSY,     /* busy: the game did not reach a frame within 0.5 s */
    RUBI_NOTE_MEMORY,   /* mem: not enough memory to open */
    RUBI_NOTE_OPEN,     /* open: the console stopped with the overlay open; the overlay was off for a session */
    RUBI_NOTE_UI,       /* ui: rubi_ui.prx could not be loaded or is from another build */
    RUBI_NOTES
};

/* The line's 64 bytes (no NUL). Returns RUBI_SESSION_BYTES. */
int rubi_session_format(int open, int note, char out[RUBI_SESSION_BYTES]);
/* Finds the session line in boot.txt's text[0..len): 0 and its fields, or -1 when there is none (an older file). */
int rubi_session_parse(const char *text, int len, int *open, int *note);
const char *rubi_note_code(int note);
/* What the next working open says, in the design's words (§12); core/notes.c, in the UI module. */
const char *rubi_note_message(int note);
#endif
