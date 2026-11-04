/* The table rubi.prx and rubi_ui.prx share (design §3.1, ADR-0001). There are no NID exports between them: RubiMain
 * starts the UI module with argp pointing at a pointer to its RubiHost, and the UI module fills in its RubiUi
 * (host->ui). A module from another build is refused: size and api come first and never move, and the UI module writes
 * its own version into ui_api before it reads anything else. Everything here lives in the resident module (P1) except
 * the RubiUi, which lives in the UI module. */
#ifndef RUBI_API_H
#define RUBI_API_H
#include <stdint.h>
#include "rubi_fb.h"

#define RUBI_API_VERSION 1

/* Why RubiHost.close_request asks the UI to close. */
enum { RUBI_CLOSE_NONE = 0, RUBI_CLOSE_SUSPEND, RUBI_CLOSE_REBOOT };

/* RubiHost.ready's argument. */
enum { RUBI_READY_OK = 0, RUBI_READY_NO_MEMORY };

typedef struct {
    uint32_t buttons; /* positive logic, the kernel buffer (HOME included), PSP_CTRL_* */
    uint8_t lx, ly;   /* the analog nub, 128 centred */
    uint32_t time_us;
} RubiInput;

/* The UI module's side. The resident module never calls into the UI module (a call into a module the watchdog gave
 * up on, or that RubiMain is about to unload, is not safe): RubiUi polls RubiHost.close_request instead. */
typedef struct RubiUi {
    uint32_t size, api;
    int thread; /* RubiUi's UID: RubiMain's watchdog watches it */
} RubiUi;

typedef struct RubiHost {
    uint32_t size;   /* sizeof(RubiHost) */
    uint32_t api;    /* RUBI_API_VERSION */
    uint32_t ui_api; /* written by the UI module first: its own RUBI_API_VERSION */
    int32_t ui_status; /* the UI module's start: 0, or the firmware's error that stopped it (RubiUi not created) */

    /* who and where */
    const char *data_dir; /* "ms0:/SEPLUGINS/rubi/", with its slash */
    const char *disc_id;  /* "ULJM05467" */
    int ppsspp;           /* the platform is PPSSPP (design §14): the calls it lacks are skipped */
    int selftest;         /* a RUBI_SELFTEST=1 build */
    int hang_ui;          /* self-test only: RubiUi stops after the open (RUBI_HANG_*) for the watchdog test */
    uint32_t p2_start, p2_size; /* P2's range, for the frame checks */

    /* memory: the partition the preflight chose, the tier and what it allows */
    int partition;
    int tier;              /* RUBI_OPEN_* */
    uint32_t limit;        /* the bytes the UI module may hold in the extra pool, its image and stacks included */
    int32_t largest;       /* the partition's largest free block at the preflight */
    uint32_t full_need;    /* the full tier's need there (worst case + reserve), for the "OCR off" message */
    uint32_t reserve;      /* the partition's reserve (design §3.4), for the message-only tier's message */
    int note;              /* RUBI_NOTE_* to say once at this open (the session line's), or 0 */
    /* blocks from the chosen partition's low end (plugin/mem.c); the UI module's ledger counts them (ui/mem.c) */
    void *(*alloc)(const char *name, uint32_t bytes, int *uid);
    void (*free)(int uid);

    /* the frozen frame, filled by the UI module after its checks (pixels: the uncached mirror) */
    RubiFb frame;

    /* the text ring's read call (the hooks part fills it in; NULL until then) */
    int (*ring_read)(void *out, int cap, int newest_first_index);
    /* the pad as the overlay sees it: the kernel buffer, or the self-test script */
    int (*input)(RubiInput *out);
    /* the log: lines go into the resident module's ring and are written while the game is frozen */
    void (*log)(const char *line);
    int (*log_flush)(void);
    /* around every file write: io_begin returns 0 once the game is ending (the reboot phase lets a write in flight
     * finish, at most 1 s, and refuses new ones: design §12) */
    int (*io_begin)(void);
    void (*io_end)(void);

    /* the freeze (design §6.1) */
    int (*state)(void);                   /* RUBI_FZ_* */
    void (*ready)(int how);               /* RubiUi took its base buffers (RUBI_READY_*): RubiMain arms */
    int (*may_draw)(void);                /* before every framebuffer write */
    void (*heartbeat)(void);              /* around every blocking call */
    void (*busy)(uint32_t ms);            /* the next step may take this long (0: done) */
    void (*opened)(void);                 /* the frame is validated and drawn: open=1 (while frozen) */
    int (*close_request)(void);           /* RUBI_CLOSE_*: a suspend or the exit asks the UI to close now */
    /* the close (design §6.5): open=0 and, the first time, ok (while frozen, not for a suspend), then the release;
     * reason is RUBI_END_*. RubiMain unloads the UI module once RubiUi has exited. */
    void (*end)(int reason, int write_marks);

    RubiUi *ui; /* the UI module's table, set by its module_start */
} RubiHost;
#endif
