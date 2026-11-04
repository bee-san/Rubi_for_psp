/* The debug build's memory probe (design §17 items 1-3, 9 and 10; docs/test-requests/release-probe.md). Debug builds
 * only (RUBI_DEBUG=1, the -debug zip; RUBI_BUILD "debug"). Unlike the release build it writes to the Memory Stick
 * during play: probe.txt around each of its steps, and log.txt after each step and every 30 s (AGENTS.md rule 6's one
 * documented exception). Every block, thread and module load goes through plugin/mem.c's wrappers and the ledger.
 *
 * At game start (module_start, normal starts only): its record (probe.txt), the frame test and the dictionary read
 * test. In RubiMain: the nub's resting values for 3 s, then every 10 s a line with each partition's free and largest
 * block, and at 10 s the load tests (the test module and a thread in each extra partition) with P1's free size around
 * each, the stacks left, and the extra pool's total. A step that did not finish in an earlier run is skipped. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspmodulemgr.h>
#include <pspsysmem.h>
#include <pspsysmem_kernel.h>
#include <pspthreadman_kernel.h>
#include <psputils.h>
#include <string.h>
#include "../rubi.h"
#include "../../include/rubi_dprobe.h"
#include "../../include/rubi_fmt.h"
#include "../../include/rubi_ledger_budget.h"
#include "../../include/rubi_partition.h"
#include "../../include/rubi_probe_mod.h"

#define SEC 1000000u
#define PERIOD (10u * SEC)         /* a partition line every 10 s (design §17 item 1) */
#define FLUSH_EVERY 3              /* lines between log writes: 30 s (design §11) */
#define NUB_US (3u * SEC)          /* the nub's samples (item 10) */
#define FRAME_VBLANKS 90           /* each pattern for 1.5 s at 60 Hz */
#define VRAM 0x04000000u           /* VRAM's physical address, as games pass it to the display [cited: design §2] */
#define VRAM_UNCACHED 0x44000000u  /* the same through the uncached mirror */
#define SCREEN_W 480
#define READ_CHUNK (64u * 1024u)   /* the sequential reads (RUBI_BUDGET_XP_READ_BUF) */
#define READ_SEQ (1024u * 1024u)
#define READ_PAGE 4096u            /* a dictionary page or index bucket [cited: design §8] */
#define READ_RANDOM 64
#define PROBE_PRIO 0x77
#define STACK_FREE_NA(rc) ((rc) < 0)

static RubiProbeRecord rec;
static RubiPartInfo parts[RUBI_PART_IDS];
static uint32_t samples[READ_RANDOM];
static RubiProbeOut mod_out;
static volatile struct {
    uint32_t sp;
    int32_t free;
    int ran;
} thread_out;

static uint32_t now_us(void) { return (uint32_t)sceKernelGetSystemTimeLow(); }

/* " in p9", " in no partition the query shows", or "" under PPSSPP (no query there) */
static const char *in_part(uint32_t addr, char *buf, int cap)
{
    int p;
    if (g_rubi.ppsspp) {
        buf[0] = 0;
        return buf;
    }
    p = rubi_partition_of(parts, addr);
    if (p)
        rubi_fmt(buf, cap, " in p%d", p);
    else
        rubi_fmt(buf, cap, " in no partition the query shows");
    return buf;
}

static void write_record(void)
{
    char path[RUBI_PATH_MAX + 16], buf[RUBI_PROBE_RECORD_BYTES];
    rubi_probe_record_format(&rec, buf);
    rubi_path(path, sizeof(path), "probe.txt");
    rubi_io_write_in_place(path, buf, RUBI_PROBE_RECORD_BYTES);
}

/* Records the step in probe.txt and writes the log, so a crash inside the step leaves both; 0 when it is skipped. */
static int step_begin(int step)
{
    if (rubi_probe_step_skipped(&rec, step)) {
        rubi_log("probe %s: skipped: it did not finish in an earlier run (delete probe.txt to run it again)",
                 rubi_probe_step_name(step));
        return 0;
    }
    rec.step = step;
    write_record();
    rubi_log("probe %s: starting", rubi_probe_step_name(step));
    rubi_log_flush();
    return 1;
}

static void step_end(void)
{
    rec.step = RUBI_STEP_NONE;
    write_record();
    rubi_log_flush();
}

/* On a PSP the query's figures for the distinct partitions; nothing under PPSSPP, which has no query. */
static void query_parts(void)
{
    const RubiProbeOps *o = rubi_probe_ops();
    int i;
    memset(parts, 0, sizeof(parts));
    for (i = 0; i < RUBI_PART_IDS; i++)
        parts[i].rc = -1;
    if (g_rubi.ppsspp)
        return;
    for (i = 0; i < RUBI_PROBE_PARTITIONS; i++) {
        int p = rubi_probe_partitions[i];
        parts[p].rc = o->query(o->ctx, p, &parts[p].start, &parts[p].size, &parts[p].attr);
    }
}

/* Whether pid can hold the extra pool here (core/partition.c's rule); says why not, once a partition. */
static int candidate_ok(int pid)
{
    static uint32_t said;
    RubiPartInfo info;
    int code;
    if (g_rubi.ppsspp)
        return pid == 1; /* PPSSPP's bench: P1, its only kernel memory */
    code = rubi_partition_check(rubi_probe_ops(), pid, &parts[2], &info);
    if (code != RUBI_PART_OK && !((said >> pid) & 1u)) {
        said |= 1u << pid;
        rubi_log("probe p%d: not used: %s (query 0x%08x, start 0x%08x, size %u, attr %u)", pid,
                 rubi_partition_reason(code), (unsigned)info.rc, (unsigned)info.start, (unsigned)info.size,
                 (unsigned)info.attr);
    }
    return code == RUBI_PART_OK;
}

static int first_candidate(void)
{
    int c[3], n = rubi_extra_candidates(g_rubi.ppsspp, c), i;
    for (i = 0; i < n; i++)
        if (candidate_ok(c[i]))
            return c[i];
    return 0;
}

/* P1's free and largest block, and pid's when it is another partition (it passed candidate_ok: it exists). */
static void free_line(const char *step, const char *when, int pid)
{
    const RubiProbeOps *o = rubi_probe_ops();
    int32_t f1 = o->total_free(o->ctx, 1), l1 = o->max_free(o->ctx, 1);
    if (pid == 1)
        rubi_log("probe %s, %s: p1 free %d largest %d", step, when, (int)f1, (int)l1);
    else
        rubi_log("probe %s, %s: p1 free %d largest %d, p%d free %d largest %d", step, when, (int)f1, (int)l1, pid,
                 (int)o->total_free(o->ctx, pid), (int)o->max_free(o->ctx, pid));
}

/* "N of S B free", or the error a platform without the call gives (PPSSPP 1.20.4 lacks it: 0x8002013A) */
static const char *free_text(int rc, unsigned stack, char *buf, int cap)
{
    if (STACK_FREE_NA(rc))
        rubi_fmt(buf, cap, "free size not available here (0x%08x)", (unsigned)rc);
    else
        rubi_fmt(buf, cap, "%d of %u B free", rc, stack);
    return buf;
}

static void stack_line(const char *who, int rc, unsigned stack)
{
    char f[48];
    rubi_log("probe stack: %s: %s", who, free_text(rc, stack, f, sizeof(f)));
}

static void wait_vblanks(int n)
{
    while (n-- > 0)
        sceDisplayWaitVblankStart();
}

static void shown_line(const char *what, int rc)
{
    void *top = NULL;
    int bw = 0, fmt = 0, rc2 = sceDisplayGetFrameBuf(&top, &bw, &fmt, PSP_DISPLAY_SETBUF_NEXTFRAME);
    rubi_log("probe frame %s: set 0x%08x; the display has 0x%08x stride %d format %d (0x%08x)", what, (unsigned)rc,
             (unsigned)top, bw, fmt, (unsigned)rc2);
}

/* Design §17 item 9: can the display show a framebuffer in an extra partition (ADR-0002's alternative)? First a
 * control in VRAM (eight bars side by side), then the same buffer in the first extra partition (the bars stacked), 1.5 s
 * each, before the game draws; then the game's framebuffer is put back and VRAM cleared. Only the owner's eyes can say
 * whether the second pattern showed: the log has the calls' results. */
static void frame_test(void)
{
    void *top = NULL, *addr = NULL;
    int bw = 0, fmt = 0, rc, pid;
    SceUID uid = -1;
    char what[24];
    if (!step_begin(RUBI_STEP_FRAME))
        return;
    rc = sceDisplayGetFrameBuf(&top, &bw, &fmt, PSP_DISPLAY_SETBUF_NEXTFRAME);
    rubi_log("probe frame: the display had 0x%08x stride %d format %d (0x%08x)", (unsigned)top, bw, fmt, (unsigned)rc);
    rubi_bars565((uint16_t *)VRAM_UNCACHED, RUBI_PROBE_FB_STRIDE, SCREEN_W, RUBI_SCREEN_H, 1);
    rc = sceDisplaySetFrameBuf((void *)VRAM, RUBI_PROBE_FB_STRIDE, PSP_DISPLAY_PIXEL_FORMAT_565,
                               PSP_DISPLAY_SETBUF_NEXTFRAME);
    wait_vblanks(FRAME_VBLANKS);
    shown_line("vram (bars side by side)", rc);
    pid = first_candidate();
    if (pid)
        uid = rubi_block_alloc(RUBI_ITEM_PROBE_FRAME, pid, "RubiProbeFrame", RUBI_BUDGET_XP_FRAME, &addr);
    if (uid >= 0) {
        uint32_t phys = (uint32_t)addr & 0x1FFFFFFFu;
        rubi_bars565((uint16_t *)addr, RUBI_PROBE_FB_STRIDE, SCREEN_W, RUBI_SCREEN_H, 0);
        sceKernelDcacheWritebackRange(addr, RUBI_BUDGET_XP_FRAME); /* the display does not see the data cache */
        rc = sceDisplaySetFrameBuf((void *)phys, RUBI_PROBE_FB_STRIDE, PSP_DISPLAY_PIXEL_FORMAT_565,
                                   PSP_DISPLAY_SETBUF_NEXTFRAME);
        if (rc < 0) { /* the physical address refused: the block's own address */
            rubi_log("probe frame p%d: 0x%08x refused (0x%08x); trying 0x%08x", pid, (unsigned)phys, (unsigned)rc,
                     (unsigned)addr);
            rc = sceDisplaySetFrameBuf(addr, RUBI_PROBE_FB_STRIDE, PSP_DISPLAY_PIXEL_FORMAT_565,
                                       PSP_DISPLAY_SETBUF_NEXTFRAME);
        }
        wait_vblanks(FRAME_VBLANKS);
        rubi_fmt(what, sizeof(what), "p%d (bars stacked)", pid);
        shown_line(what, rc);
    } else {
        rubi_log("probe frame: no buffer in an extra partition (p%d, 0x%08x): the second pattern is not shown", pid,
                 (unsigned)uid);
    }
    rc = sceDisplaySetFrameBuf(top, bw, fmt, PSP_DISPLAY_SETBUF_NEXTFRAME);
    wait_vblanks(2); /* the display has left our buffer before it is freed */
    memset((void *)VRAM_UNCACHED, 0, RUBI_BUDGET_XP_FRAME);
    if (uid >= 0)
        rubi_block_free(RUBI_ITEM_PROBE_FRAME, uid, RUBI_BUDGET_XP_FRAME);
    rubi_log("probe frame: the game's framebuffer put back (0x%08x)", (unsigned)rc);
    step_end();
}

/* The dictionary's read times at game start: 1 MiB in 64 KiB reads (the speed a model or font load sees) and 64 random
 * 4 KiB reads (a lookup's pages), into a 64 KiB buffer in the first extra partition. */
static void read_test(void)
{
    char path[RUBI_PATH_MAX + 32];
    SceUID fd, uid = -1;
    void *buf = NULL;
    int size, off, len, got = 0, reads = 0, pid, i, n, shorts = 0;
    uint32_t t0, dt, seed = 0x52554249u, pages;
    RubiStats st;
    if (!step_begin(RUBI_STEP_READ))
        return;
    rubi_path(path, sizeof(path), "dict/plaintext.vjdict");
    fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) {
        rubi_log("probe read: %s: cannot open it (0x%08x): nothing to time", path, (unsigned)fd);
        step_end();
        return;
    }
    size = sceIoLseek32(fd, 0, PSP_SEEK_END);
    pid = first_candidate();
    if (pid)
        uid = rubi_block_alloc(RUBI_ITEM_PROBE_READ_BUF, pid, "RubiProbeRead", READ_CHUNK, &buf);
    if (uid < 0 || size < (int)READ_PAGE) {
        rubi_log("probe read: %s, %d B: no read (buffer p%d 0x%08x)", path, size, pid, (unsigned)uid);
        goto out;
    }
    off = size >= (int)(2u * READ_SEQ) ? (int)READ_SEQ : 0; /* past the header page when the file allows */
    len = size - off < (int)READ_SEQ ? size - off : (int)READ_SEQ;
    sceIoLseek32(fd, off, PSP_SEEK_SET);
    t0 = now_us();
    while (got < len) {
        int want = len - got < (int)READ_CHUNK ? len - got : (int)READ_CHUNK;
        n = sceIoRead(fd, buf, (SceSize)want);
        reads++;
        if (n <= 0)
            break;
        got += n;
    }
    dt = now_us() - t0;
    rubi_log("probe read: %s, %d B, buffer in p%d: %d B from %d in %d reads of %u B: %u us, %u KiB/s", path, size, pid,
             got, off, reads, (unsigned)READ_CHUNK, (unsigned)dt, (unsigned)rubi_rate_kibps((uint32_t)got, dt));
    pages = (uint32_t)size / READ_PAGE;
    for (i = 0; i < READ_RANDOM; i++) {
        uint32_t page = (rubi_lcg_next(&seed) >> 8) % pages;
        t0 = now_us();
        sceIoLseek32(fd, (int)(page * READ_PAGE), PSP_SEEK_SET);
        n = sceIoRead(fd, buf, READ_PAGE);
        samples[i] = now_us() - t0;
        if (n != (int)READ_PAGE)
            shorts++;
    }
    rubi_stats(samples, READ_RANDOM, &st);
    rubi_log("probe read: %d random reads of %u B: min %u, mean %u, p50 %u, p90 %u, max %u us (%d short)", READ_RANDOM,
             (unsigned)READ_PAGE, (unsigned)st.min, (unsigned)st.mean, (unsigned)st.p50, (unsigned)st.p90,
             (unsigned)st.max, shorts);
out:
    sceIoClose(fd);
    if (uid >= 0)
        rubi_block_free(RUBI_ITEM_PROBE_READ_BUF, uid, READ_CHUNK);
    step_end();
}

void rubi_debug_start(void)
{
    char path[RUBI_PATH_MAX + 16], text[RUBI_PROBE_RECORD_BYTES + 1];
    RubiProbeRecord prev;
    int n, unfinished;
    rubi_log("debug build: memory probe at start and every 10 s; during play it writes probe.txt around each step and "
             "log.txt every 30 s (this build only)");
    rubi_log("probe: model 0x%08x, firmware 0x%08x", (unsigned)sceKernelGetModel(), (unsigned)sceKernelDevkitVersion());
    query_parts();
    rubi_path(path, sizeof(path), "probe.txt");
    n = rubi_io_read(path, text, RUBI_PROBE_RECORD_BYTES);
    unfinished = rubi_probe_record_next(n > 0 && rubi_probe_record_parse(text, n, &prev) == 0 ? &prev : NULL, &rec);
    if (unfinished != RUBI_STEP_NONE)
        rubi_log("probe: the last run did not finish step %s: it is skipped from now on (delete probe.txt to run it "
                 "again)", rubi_probe_step_name(unfinished));
    rubi_log("probe: run %u, steps skipped 0x%03x", (unsigned)rec.run, (unsigned)rec.skip);
    write_record();
    frame_test();
    read_test();
    stack_line("module_start", sceKernelGetThreadStackFreeSize(0), RUBI_STACK_MODULE_START);
}

/* The nub's resting values (design §17 item 10): the kernel's sampling slot in analog mode for 3 s (the game's user slot
 * is its own [cited: uOFW ctrl.c:740-750, :1672-1679]), every new sample of the kernel buffer, then the mode put back. */
static void nub_test(void)
{
    SceCtrlData pad;
    RubiNub nub;
    int prev = -1, old;
    uint32_t t0, last = 0xFFFFFFFFu;
    char line[176];
    if (!step_begin(RUBI_STEP_NUB))
        return;
    sceCtrlGetSamplingMode(&prev);
    old = sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    rubi_nub_init(&nub);
    t0 = now_us();
    while (now_us() - t0 < NUB_US) {
        memset(&pad, 0, sizeof(pad));
        if (sceCtrlPeekBufferPositive(&pad, 1) > 0 && pad.TimeStamp != last) {
            rubi_nub_add(&nub, pad.Lx, pad.Ly, pad.Buttons);
            last = pad.TimeStamp;
        }
        sceKernelDelayThread(10u * 1000u);
    }
    sceCtrlSetSamplingMode(old >= 0 ? old : (prev >= 0 ? prev : 0));
    rubi_nub_line(&nub, (now_us() - t0) / 1000u, line, sizeof(line));
    rubi_log("probe %s (kernel sampling mode was %d)", line, prev);
    step_end();
}

/* Design §17 item 2: the test module loaded into pid with mpidtext = mpiddata = pid, started, stopped and unloaded,
 * with where its text, bss and threads' stacks landed, and P1's and pid's free sizes around each call (item 3). */
static void load_test(int pid)
{
    char path[RUBI_PATH_MAX + 32], a[40], b[40], c[40], f[48];
    const char *step = rubi_probe_step_name(RUBI_STEP_LOAD + rubi_probe_slot(pid));
    SceKernelModuleInfo mi;
    RubiProbeReq req;
    SceUID uid;
    int rc, status;
    if (!step_begin(RUBI_STEP_LOAD + rubi_probe_slot(pid)))
        return;
    rubi_path(path, sizeof(path), "rubi_probe.prx");
    if (!rubi_io_exists(path)) {
        rubi_log("probe %s: %s is missing (the -debug zip has it)", step, path);
        step_end();
        return;
    }
    free_line(step, "before", pid);
    uid = rubi_module_load(RUBI_ITEM_PROBE_MODULE, path, pid);
    if (uid < 0) {
        rubi_log("probe %s: sceKernelLoadModule 0x%08x", step, (unsigned)uid);
        free_line(step, "after", pid);
        step_end();
        return;
    }
    memset(&mi, 0, sizeof(mi));
    mi.size = sizeof(mi);
    rc = sceKernelQueryModuleInfo(uid, &mi);
    rubi_log("probe %s: loaded 0x%08x: text 0x%08x%s, %u B text, %u B data, %u B bss (query 0x%08x)", step,
             (unsigned)uid, mi.text_addr, in_part(mi.text_addr, a, sizeof(a)), mi.text_size, mi.data_size, mi.bss_size,
             (unsigned)rc);
    free_line(step, "loaded", pid);
    memset(&mod_out, 0, sizeof(mod_out));
    req.magic = RUBI_PROBE_MOD_MAGIC;
    req.out = &mod_out;
    status = 0;
    rc = rubi_module_start(RUBI_ITEM_PROBE_ENTRY_STACK, uid, sizeof(req), &req, &status);
    rubi_log("probe %s: started 0x%08x (module_start %d)", step, (unsigned)rc, status);
    if (mod_out.magic == RUBI_PROBE_MOD_MAGIC)
        rubi_log("probe %s: bss 0x%08x-0x%08x%s; start thread's stack 0x%08x%s, %s", step, (unsigned)mod_out.bss,
                 (unsigned)mod_out.bss_end, in_part(mod_out.bss, b, sizeof(b)), (unsigned)mod_out.start_sp,
                 in_part(mod_out.start_sp, c, sizeof(c)),
                 free_text(mod_out.start_stack_free, RUBI_BUDGET_XP_START_STACK, f, sizeof(f)));
    free_line(step, "started", pid);
    if (rc >= 0) {
        status = 0;
        rc = rubi_module_stop(RUBI_ITEM_PROBE_ENTRY_STACK, uid, &status);
        rubi_log("probe %s: stopped 0x%08x (module_stop %d); stop thread's stack 0x%08x%s, %s", step, (unsigned)rc,
                 status, (unsigned)mod_out.stop_sp, in_part(mod_out.stop_sp, a, sizeof(a)),
                 free_text(mod_out.stop_stack_free, RUBI_BUDGET_XP_START_STACK, f, sizeof(f)));
    }
    rc = rubi_module_unload(RUBI_ITEM_PROBE_MODULE, uid);
    rubi_log("probe %s: unloaded 0x%08x", step, (unsigned)rc);
    free_line(step, "unloaded", pid);
    step_end();
}

static int probe_thread_main(SceSize args, void *argp)
{
    volatile uint32_t here = 0;
    (void)args;
    (void)argp;
    thread_out.sp = (uint32_t)&here;
    thread_out.free = sceKernelGetThreadStackFreeSize(0);
    thread_out.ran = 1;
    return 0;
}

/* Design §17 item 2: a thread with RubiUi's 32 KiB stack in pid (stackMpid), and where its stack landed. */
static void thread_test(int pid)
{
    const char *step = rubi_probe_step_name(RUBI_STEP_THREAD + rubi_probe_slot(pid));
    SceUInt timeout = SEC;
    SceUID th;
    int rc = 0, end = 0;
    char a[40], f[48];
    if (!step_begin(RUBI_STEP_THREAD + rubi_probe_slot(pid)))
        return;
    free_line(step, "before", pid);
    thread_out.sp = 0;
    thread_out.free = 0;
    thread_out.ran = 0;
    th = rubi_thread_create_in(RUBI_ITEM_PROBE_THREAD_STACK, "RubiProbeT", probe_thread_main, PROBE_PRIO,
                               RUBI_STACK_PROBE_THREAD, pid);
    if (th >= 0) {
        rc = sceKernelStartThread(th, 0, NULL);
        end = rc >= 0 ? sceKernelWaitThreadEnd(th, &timeout) : rc;
        rubi_log("probe %s: created 0x%08x, started 0x%08x, ended 0x%08x; its stack 0x%08x%s, %s", step,
                 (unsigned)th, (unsigned)rc, (unsigned)end, (unsigned)thread_out.sp,
                 in_part(thread_out.sp, a, sizeof(a)), free_text(thread_out.free, RUBI_STACK_PROBE_THREAD, f, sizeof(f)));
        free_line(step, "running done", pid);
        rubi_thread_delete(RUBI_ITEM_PROBE_THREAD_STACK, th, RUBI_STACK_PROBE_THREAD);
    } else {
        rubi_log("probe %s: sceKernelCreateThread 0x%08x", step, (unsigned)th);
    }
    free_line(step, "after", pid);
    step_end();
}

static void partitions_line(unsigned seconds)
{
    char when[16], line[176];
    rubi_fmt(when, sizeof(when), "%us", seconds);
    rubi_probe_compact(rubi_probe_ops(), g_rubi.ppsspp, when, line, sizeof(line));
    rubi_log("%s", line);
}

/* RubiMain calls this every period (about 100 ms) while no overlay is open (plugin/main.c), so the probe and an open
 * never run at once and never share the extra partition: the nub first, then every 10 s the partitions, at 10 s the
 * load tests. It returns at once when nothing is due. */
void rubi_debug_step(void)
{
    static int begun;
    static uint32_t last;
    static unsigned k;
    uint32_t el;
    int c[3], n, i;
    if (!g_rubi.started) /* module_start writes the log until then */
        return;
    if (!begun) {
        begun = 1;
        last = now_us();
        nub_test();
        return;
    }
    el = now_us() - last; /* 32-bit microseconds wrap after 71 minutes: only differences are used */
    if (el < PERIOD)
        return;
    last = el >= 2u * PERIOD ? now_us() : last + PERIOD; /* after a long wait (a busy game), no catching up */
    k++;
    partitions_line(k * 10u);
    if (k == 1) {
        query_parts();
        n = rubi_extra_candidates(g_rubi.ppsspp, c);
        for (i = 0; i < n; i++)
            if (candidate_ok(c[i])) {
                load_test(c[i]);
                thread_test(c[i]);
            }
        stack_line("RubiMain", sceKernelGetThreadStackFreeSize(0), RUBI_STACK_RESIDENT);
        rubi_log("probe ledger: extra pool %u B now (peak %u B), kernel pool %u B",
                 (unsigned)rubi_ledger_pool_current(&g_rubi.ledger, RUBI_POOL_EXTRA),
                 (unsigned)rubi_ledger_pool_peak(&g_rubi.ledger, RUBI_POOL_EXTRA),
                 (unsigned)rubi_ledger_pool_current(&g_rubi.ledger, RUBI_POOL_KERNEL));
        rubi_log_flush();
    } else if (k % FLUSH_EVERY == 0) {
        rubi_log_flush();
    }
}
