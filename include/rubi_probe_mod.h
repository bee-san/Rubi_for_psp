/* The debug build's test module (probe/, rubi_probe.prx) and the request RubiMain passes it (design §17 item 2). The
 * module is a kernel module of the UI module's load peak, most of it bss; RubiMain loads it into each extra partition
 * with mpidtext/mpiddata, starts, stops and unloads it, and the module writes where its code, its bss and its start and
 * stop threads' stacks landed into RubiMain's RubiProbeOut. Both modules are kernel modules: one address space. */
#ifndef RUBI_PROBE_MOD_H
#define RUBI_PROBE_MOD_H
#include <stdint.h>

#define RUBI_PROBE_MOD_MAGIC 0x31425052u /* "RPB1" */
/* With its code and data, the module's load peak stays within RUBI_MODULE_PROBE_DECLARED (320 KiB): checked by
 * tools/check_ledger.py on the built module. */
#define RUBI_PROBE_MOD_BSS (312u * 1024u)

typedef struct {
    uint32_t magic;           /* RUBI_PROBE_MOD_MAGIC once module_start has written the rest */
    uint32_t text;            /* module_start's address */
    uint32_t bss, bss_end;    /* the module's bss */
    uint32_t start_sp;        /* a local of module_start: its thread's stack */
    int32_t start_stack_free; /* sceKernelGetThreadStackFreeSize there, or its error */
    uint32_t stop_sp;         /* the same in module_stop */
    int32_t stop_stack_free;
} RubiProbeOut;

typedef struct {
    uint32_t magic; /* RUBI_PROBE_MOD_MAGIC */
    RubiProbeOut *out;
} RubiProbeReq;
#endif
