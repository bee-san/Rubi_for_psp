/* The resident module's shared state (plugin/). Everything here lives in the module's own pages (P1). */
#ifndef RUBI_PLUGIN_H
#define RUBI_PLUGIN_H
#include <pspkerneltypes.h>
#include <stdint.h>
#include "../include/rubi_ledger.h"
#include "../include/rubi_paths.h"
#include "../include/rubi_discid.h"

#define RUBI_VERSION "0.0.1"
#ifdef RUBI_SELFTEST
#define RUBI_BUILD "selftest"
#else
#define RUBI_BUILD "release"
#endif

/* Ledger items of the resident module (plugin/mem.c). */
enum { RUBI_ITEM_RESIDENT_MODULE, RUBI_ITEM_RESIDENT_STACK, RUBI_ITEM_HOOK_BLOCK, RUBI_RESIDENT_ITEMS };

typedef struct {
    char dir[RUBI_PATH_MAX];     /* data directory, with its trailing slash */
    char disc_id[RUBI_DISCID_SIZE];
    int safe;                    /* this start is a safe one (no hooks, no thread) */
    int ppsspp;                  /* the platform is PPSSPP (design §14): set before any probe */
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

/* discid.c */
void rubi_discid_read(char out[RUBI_DISCID_SIZE]);

/* mem.c: the only callers of the kernel's allocators (AGENTS.md, memory rule 5). */
void rubi_mem_init(void);
SceUID rubi_thread_create(int item, const char *name, SceKernelThreadEntry entry, int prio, int stack);
int rubi_thread_delete(int item, SceUID thid, int stack);
#endif
