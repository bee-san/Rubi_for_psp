/* The PSP kernel's file and clock calls ui/dict_io.c makes (ui/kernel_io.h), over POSIX files, for the host tests:
 * every call is recorded, and a test can make the n-th read or seek fail, cut every read short, refuse an open, or
 * cap the descriptors, as a removed or failing Memory Stick would. */
#ifndef RUBI_FAKE_SCEIO_H
#define RUBI_FAKE_SCEIO_H
#include <stddef.h>
#include <stdint.h>

#define FAKE_SCEIO_LOG 4096

typedef struct {
    int fd;          /* the fake's descriptor */
    uint64_t size;   /* its file's size: which file it is */
    uint64_t off;    /* where the read started */
    uint32_t n;      /* what it asked for */
} FakeRead;

typedef struct {
    /* faults (0: none): the n-th call from now fails */
    int fail_read_at, fail_seek_at, fail_open_at;
    int short_reads;          /* each read returns at most half of what was asked (at least 1 byte) */
    int max_open;             /* refuse an open beyond this many open descriptors (0: no cap) */
    /* counts */
    int reads, seeks, opens, closes, open_now;
    FakeRead log[FAKE_SCEIO_LOG];
    int n_log;
} FakeSceIo;

extern FakeSceIo fake_sceio;
void fake_sceio_reset(void);
#endif
