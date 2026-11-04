/* The debug build's memory probe (design §17 items 1-3, 9 and 10): its step record (probe.txt), its timing statistics,
 * the nub's resting values and the frame test's colour bars. Platform-neutral and host-tested; plugin/debug/dprobe.c
 * runs the steps on a PSP.
 *
 * probe.txt holds one fixed 64 B line, overwritten in place: "rubiprobe1 run=N step=S skip=0xM". A step is recorded
 * before it runs and cleared after it, so a run that crashes, hangs or is switched off inside a step leaves it there;
 * the next run adds it to the skip mask, and it is skipped from then on until probe.txt is deleted. */
#ifndef RUBI_DPROBE_H
#define RUBI_DPROBE_H
#include <stdint.h>

#define RUBI_PROBE_RECORD_BYTES 64

enum {
    RUBI_STEP_NONE = 0,
    RUBI_STEP_FRAME = 1,  /* at start: a framebuffer in VRAM, then one in the first extra partition (design §17 item 9) */
    RUBI_STEP_READ = 2,   /* at start: the dictionary's sequential and random read times */
    RUBI_STEP_NUB = 3,    /* RubiMain: the nub's resting values, the kernel's sampling slot in analog mode (item 10) */
    RUBI_STEP_LOAD = 4,   /* + slot: the test module loaded into a partition with mpidtext/mpiddata (item 2) */
    RUBI_STEP_THREAD = 8, /* + slot: a thread whose stack is in that partition (stackMpid, item 2) */
    RUBI_STEPS = 12
};

/* A partition's slot in the load and thread steps: P1 (PPSSPP's bench) 0, P8 1, P9 2, P11 3; -1 for any other. */
int rubi_probe_slot(int pid);
/* The step's name for the log: "frame", "read", "load p9", "thread p11"; "?" for an unknown step. */
const char *rubi_probe_step_name(int step);

typedef struct {
    uint32_t run;  /* runs of the probe so far, this one included */
    int step;      /* the step running now, RUBI_STEP_NONE between steps */
    uint32_t skip; /* bit s set: step s is skipped */
} RubiProbeRecord;

/* 0 and the record, or -1 when text (n bytes) is not a record. */
int rubi_probe_record_parse(const char *text, int n, RubiProbeRecord *r);
/* The record as RUBI_PROBE_RECORD_BYTES bytes: the line, spaces, '\n' (no NUL). Returns RUBI_PROBE_RECORD_BYTES. */
int rubi_probe_record_format(const RubiProbeRecord *r, char out[RUBI_PROBE_RECORD_BYTES]);
/* This run's record from the previous one (NULL: none): the next run number, no step running, and the previous
 * run's unfinished step added to the skip mask. Returns that step, or RUBI_STEP_NONE. */
int rubi_probe_record_next(const RubiProbeRecord *prev, RubiProbeRecord *next);
int rubi_probe_step_skipped(const RubiProbeRecord *r, int step);

/* n samples (sorted in place): min, mean, the 50th and 90th percentiles (nearest rank) and max. */
typedef struct {
    uint32_t n, min, mean, p50, p90, max;
} RubiStats;
void rubi_stats(uint32_t *v, int n, RubiStats *s);
/* bytes read in us microseconds as KiB/s, in 32-bit arithmetic (the resident module links no 64-bit division);
 * 0 when us is 0. */
uint32_t rubi_rate_kibps(uint32_t bytes, uint32_t us);
/* The read test's pseudo-random sequence (a 32-bit LCG): the same offsets in every run. */
uint32_t rubi_lcg_next(uint32_t *state);

/* The nub's samples: their count, ranges and sums, and every button seen pressed meanwhile. */
typedef struct {
    uint32_t n, sum_x, sum_y, buttons;
    uint8_t min_x, max_x, min_y, max_y;
} RubiNub;
void rubi_nub_init(RubiNub *nub);
void rubi_nub_add(RubiNub *nub, uint8_t x, uint8_t y, uint32_t buttons);
/* The farthest any sample was from the centre (128) on either axis: the dead zone these samples need. */
int rubi_nub_max_offset(const RubiNub *nub);
/* "nub at rest: N samples in T ms, x A-B mean C, y D-E mean F, at most G from the centre, buttons 0x..." */
int rubi_nub_line(const RubiNub *nub, uint32_t ms, char *out, int cap);

/* The frame test's pattern: eight colour bars in RGB565 (white, yellow, cyan, green, magenta, red, blue, black), side
 * by side (vertical) or stacked (horizontal), over w x h pixels of a buffer of stride pixels a row. */
#define RUBI_BARS 8
extern const uint16_t rubi_bar_colours[RUBI_BARS];
void rubi_bars565(uint16_t *px, int stride, int w, int h, int vertical);
#endif
