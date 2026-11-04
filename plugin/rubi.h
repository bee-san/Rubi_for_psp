/* The resident module's shared state (plugin/). Everything here lives in the module's own pages (P1). */
#ifndef RUBI_PLUGIN_H
#define RUBI_PLUGIN_H
#include <pspkerneltypes.h>
#include <stdint.h>
#include "../include/rubi_ledger.h"
#include "../include/rubi_paths.h"
#include "../include/rubi_discid.h"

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
#ifdef RUBI_DEBUG
    RUBI_ITEM_LOAD_TMP,           /* the module manager's 512 B block in P1 during a load */
    RUBI_ITEM_PROBE_MODULE,       /* the probe's test module, rubi_probe.prx */
    RUBI_ITEM_PROBE_ENTRY_STACK,  /* its start and stop threads' stacks */
    RUBI_ITEM_PROBE_THREAD_STACK, /* the probe's thread with a stackMpid */
    RUBI_ITEM_PROBE_READ_BUF,     /* the dictionary read test's buffer */
    RUBI_ITEM_PROBE_FRAME,        /* the frame test's framebuffer */
#endif
    RUBI_RESIDENT_ITEMS
};

typedef struct {
    char dir[RUBI_PATH_MAX];     /* data directory, with its trailing slash */
    char disc_id[RUBI_DISCID_SIZE];
    int safe;                    /* this start is a safe one (no hooks, no thread) */
    int ppsspp;                  /* the platform is PPSSPP (design §14): set before any probe */
    volatile int started;        /* module_start has written its last line: RubiMain may log */
    RubiLedger ledger;
} RubiState;

extern RubiState g_rubi;

/* log.c: lines go into a 2 KiB ring in the module's bss; rubi_log_flush appends it to log.txt. */
void rubi_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int rubi_log_flush(void);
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
#ifdef RUBI_DEBUG
#include "../include/rubi_probe.h"
const RubiProbeOps *rubi_probe_ops(void); /* probe.c's calls, for the debug probe's own lines */

/* debug/dprobe.c: the debug build's memory probe (design §17; docs/test-requests/release-probe.md). */
void rubi_debug_start(void); /* in module_start, after the start probe: the record, the frame and read tests */
void rubi_debug_main(void);  /* RubiMain: the nub, then every 10 s the partitions, at 10 s the load tests; never returns */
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
#endif
