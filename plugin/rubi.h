/* The resident module's shared state (plugin/). Everything here lives in the module's own pages (P1). */
#ifndef RUBI_PLUGIN_H
#define RUBI_PLUGIN_H
#include <pspkerneltypes.h>
#include <stdint.h>
#include "../include/rubi_ledger.h"
#include "../include/rubi_paths.h"
#include "../include/rubi_discid.h"
#include "../include/rubi_freeze.h"
#include "../include/rubi_input.h"
#include "../include/rubi_api.h"
#include "../include/rubi_selftest.h"
#include "../include/rubi_probe.h"

#define RUBI_VERSION "0.0.1"
#if defined(RUBI_SELFTEST) && defined(RUBI_DEBUG)
#error "RUBI_SELFTEST and RUBI_DEBUG are two different builds"
#elif defined(RUBI_SELFTEST)
#define RUBI_BUILD "selftest"
#elif defined(RUBI_DEBUG)
#define RUBI_BUILD "debug" /* the -debug zip: the release build plus the memory probe (plugin/debug/dprobe.c) */
#else
#define RUBI_BUILD "release"
#endif

/* Ledger items of the resident module (plugin/mem.c). */
enum {
    RUBI_ITEM_RESIDENT_MODULE,
    RUBI_ITEM_RESIDENT_STACK,
    RUBI_ITEM_HOOK_BLOCK,
    RUBI_ITEM_LOAD_TMP,           /* the module manager's 512 B block in P1 during a load */
#ifdef RUBI_DEBUG
    RUBI_ITEM_PROBE_MODULE,       /* the probe's test module, rubi_probe.prx */
    RUBI_ITEM_PROBE_ENTRY_STACK,  /* its start and stop threads' stacks */
    RUBI_ITEM_PROBE_THREAD_STACK, /* the probe's thread with a stackMpid */
    RUBI_ITEM_PROBE_READ_BUF,     /* the dictionary read test's buffer */
    RUBI_ITEM_PROBE_FRAME,        /* the frame test's framebuffer */
#endif
    RUBI_RESIDENT_ITEMS
};

/* RubiMain's event flag (evf_main) and the display hooks' (evf_freeze). */
#define RUBI_EV_WANT 0x1u    /* the chord fired */
#define RUBI_EV_WAKE 0x2u    /* something to look at now: the UI ended the open, the exit chord, a suspend */
#define RUBI_EV_READY 0x4u   /* RubiUi took its base buffers */
#define RUBI_EV_NOMEM 0x8u   /* RubiUi could not take them */
#define RUBI_EV_RELEASE 0x1u /* evf_freeze: the game may go on */

/* The display call that froze the game (for the log). */
enum { RUBI_CALL_NONE, RUBI_CALL_SETFB, RUBI_CALL_SETFB_NEXT, RUBI_CALL_WAIT_START, RUBI_CALL_WAIT, RUBI_CALL_WAIT_MULTI };

typedef struct {
    char dir[RUBI_PATH_MAX];     /* data directory, with its trailing slash */
    char disc_id[RUBI_DISCID_SIZE];
    int safe;                    /* this start is a safe one (no hooks, no thread) */
    int ppsspp;                  /* the platform is PPSSPP (design §14): set before any probe */
    volatile int started;        /* module_start has written its last line: RubiMain may log */
    RubiLedger ledger;
    uint32_t p2_start, p2_size;  /* P2's range: queried at start (PPSSPP: its default layout) */
    int overlay_off;             /* the overlay cannot open this session (L and R pass straight through) */
    const char *overlay_off_why;
    int hooks_display, hooks_ctrl; /* hooks installed */
    int note;                    /* the session line's note, kept in RAM until a write while frozen or at the exit */
    int session_open;            /* what the session line says now */
    int open_pending_write;      /* open=0 still to write (after a suspend's close, which writes nothing) */
    int ok_written;              /* stage 4 is in boot.txt */
    volatile int rebooting;      /* the reboot phase began: no new file or module call */
    volatile int io_busy;        /* file calls in flight; the reboot phase waits for them (at most 1 s) */
    volatile int resumed;        /* a suspend and resume happened since RubiMain last looked */
    volatile int close_request;  /* RUBI_CLOSE_* for the UI */
    RubiFreeze fz;
    RubiPad pad;
    RubiIntercept intercept;
    int use_intercept;           /* a CFW: the driver's intercept hides the game's buttons while frozen */
    int evf_freeze, evf_main;    /* event flags */
    int main_thread;
    int frozen_call;             /* RUBI_CALL_* */
    uint32_t vcount0;            /* sceDisplayGetVcount at start: frame 0 of the self-test script */
    int script_active;           /* self-test: the script stands in for the pad */
#ifdef RUBI_SELFTEST
    RubiScript script;
#endif
} RubiState;

extern RubiState g_rubi;

/* log.c: lines go into a 2 KiB ring in the module's bss; rubi_log_flush appends it to log.txt. */
void rubi_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int rubi_log_flush(void);
int rubi_log_flushing(void); /* a flush is writing (the exit waits for it) */
void rubi_log_trim_at_start(void);

/* io.c: whole-file helpers on the kernel's file API. */
int rubi_io_read(const char *path, void *buf, int cap);
int rubi_io_write(const char *path, const void *buf, int len); /* truncates */
int rubi_io_append(const char *path, const void *buf, int len);
int rubi_io_write_in_place(const char *path, const void *buf, int len); /* no truncation (design §12) */
int rubi_io_size(const char *path);                                     /* < 0 when absent */
int rubi_io_exists(const char *path);
void rubi_path(char *out, int cap, const char *name); /* g_rubi.dir + name */

/* boot.c: the boot record (Rubi's decision, design §12), a fixed 160 B overwritten in place. */
int rubi_boot_init(void);          /* reads, decides, writes stage 1; returns 1 for a safe start */
void rubi_boot_mark(int stage);    /* records a later stage (Rubi's numbering) and writes it */
void rubi_boot_inert(void);        /* this start unloads itself on purpose: complete */
int rubi_boot_sticky(void);        /* a safe start that stays safe until the record is reset (failures >= 2) */
void rubi_boot_reset(void);        /* L + R at start: a fresh record, written at once */

/* probe.c: the partitions' free sizes into the log (core/probe.c's rules: no free-size call for a missing partition). */
int rubi_probe_detect_ppsspp(int args);
void rubi_probe_log(const char *when);
const RubiProbeOps *rubi_probe_ops(void); /* probe.c's calls: the preflight's and the debug probe's */
void rubi_probe_p2(uint32_t *start, uint32_t *size);
#ifdef RUBI_DEBUG
/* debug/dprobe.c: the debug build's memory probe (design §17; docs/test-requests/release-probe.md). */
void rubi_debug_start(void); /* in module_start, after the start probe: the record, the frame and read tests */
void rubi_debug_step(void);  /* RubiMain, every period while no overlay is open: the nub first, then every 10 s the
                              * partitions, at 10 s the load tests (one step at a time, never during an open) */
#endif

/* discid.c */
void rubi_discid_read(char out[RUBI_DISCID_SIZE]);

/* mem.c: the only callers of the kernel's allocators (AGENTS.md, memory rule 5). */
void rubi_mem_init(void);
SceUID rubi_thread_create(int item, const char *name, SceKernelThreadEntry entry, int prio, int stack);
int rubi_thread_delete(int item, SceUID thid, int stack);
#ifdef RUBI_DEBUG
/* The probe's wrappers. Each refuses a partition its item's pool may not use (core/partition.c: never P2 or its aliases;
 * the extra pool only P9, P11, P8, or P1 under PPSSPP) with RUBI_MEM_E_PARTITION, and counts what it takes. */
#define RUBI_MEM_E_PARTITION (-4)
SceUID rubi_block_alloc(int item, int pid, const char *name, uint32_t bytes, void **addr); /* PSP_SMEM_Low */
int rubi_block_free(int item, SceUID uid, uint32_t bytes);
/* A thread whose stack is in partition pid (SceKernelThreadOptParam's stackMpid). Delete it with rubi_thread_delete. */
SceUID rubi_thread_create_in(int item, const char *name, SceKernelThreadEntry entry, int prio, int stack, int pid);
/* A kernel module loaded with mpidtext = mpiddata = pid (its text, data and bss go there [cited: uOFW
 * modulemgr.c:1622-1640]), counted at its item's budget, its declared load peak; started and stopped with their
 * threads counted in stack_item for the call; unloaded (also when a failed start has unloaded it already). */
SceUID rubi_module_load(int item, const char *path, int pid);
int rubi_module_start(int stack_item, SceUID uid, SceSize args, void *argp, int *status);
int rubi_module_stop(int stack_item, SceUID uid, int *status);
int rubi_module_unload(int item, SceUID uid);
#endif
/* The UI module (design §3.1, §6.1): loaded into partition pid's low end, started with argp = &host, stopped and
 * unloaded after RubiUi has exited. The module manager's 512 B temporary block is counted while a call runs. */
SceUID rubi_mem_ui_load(const char *path, int pid);
int rubi_mem_ui_start(SceUID mod, RubiHost *host, int *status);
int rubi_mem_ui_unload(SceUID mod);
/* Blocks for the UI module from the chosen partition's low end (RubiHost.alloc/free); its ledger (ui/mem.c) counts them,
 * these count what is outstanding for the leak check. */
void rubi_mem_extra_set(int pid);
void *rubi_mem_extra_alloc(const char *name, uint32_t bytes, int *uid);
void rubi_mem_extra_free(int uid);
void rubi_mem_extra_free_all(void); /* the reap: what RubiUi left behind */
int rubi_mem_extra_outstanding(uint32_t *bytes);

/* sync.c: the critical section and $k1 (a syscall hook calls the kernel with $k1 = 0, so pointers to its own stack pass
 * the kernel's checks; the original function is called with the game's $k1). */
unsigned rubi_lock(void);
void rubi_unlock(unsigned s);
static inline uint32_t rubi_k1_set(uint32_t v)
{
    uint32_t old;
    __asm__ volatile("move %0, $27\n\tmove $27, %1" : "=&r"(old) : "r"(v));
    return old;
}
static inline void rubi_k1_restore(uint32_t v) { __asm__ volatile("move $27, %0" : : "r"(v)); }
uint32_t rubi_now_us(void); /* the system clock, low 32 bits */

/* hooks.c: the display and controller hooks (CFW syscall table or PPSSPP import stubs). */
int rubi_hooks_install(void);           /* 0 when every display and controller hook is in place */
uint32_t rubi_raw_buttons(uint8_t *lx, uint8_t *ly); /* the pad as it is (kernel buffer or the self-test script) */
void rubi_pad_release(int drain);       /* the open ended: drain or pass (from RubiMain or RubiUi) */
void rubi_hooks_intercept_restore(void);
void rubi_hooks_uninstall(void);        /* module_stop: everything given back */

/* overlay.c: RubiMain's side of the overlay (design §6). */
void rubi_overlay_init(void);
void rubi_overlay_step(void); /* one RubiMain period: load and arm, watch, or reap */
void rubi_overlay_suspend(void); /* the sysevent handler: close before a suspend, write nothing */

/* boot.c: the session line (design §12) and the exit's write */
void rubi_session_start(void);          /* a normal start: open=1 found keeps the overlay off this session */
void rubi_session_mark(int open);       /* while frozen */
void rubi_session_close_marks(void);    /* while frozen, at a close: open=0 and ok, one write */
void rubi_session_forget_open(void);    /* a suspend's close writes nothing: open=0 goes with the next write */
void rubi_exit_marks(void);             /* the reboot phase (CFW) or sceKernelExitGame (PPSSPP): ok, open=0, note */

/* sysevent.c */
void rubi_sysevent_install(void);
void rubi_sysevent_uninstall(void);
#endif
