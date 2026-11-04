/* rubi_ui.prx, the overlay module (design §3.1, §6, ADR-0001, ADR-0002). RubiMain loads it into the extra partition the
 * preflight chose before the game is frozen, and unloads it after the game resumes. Its start checks the host's API
 * version and starts RubiUi (0x30, a 32 KiB stack in the same partition), which takes its base buffers, waits for the
 * freeze, waits one vblank (a buffer the game set with NEXTFRAME is then the shown one), polls the GE for up to 100 ms,
 * checks the shown buffer, writes its cached range back once, backs it up through the uncached mirror and draws.
 *
 * Until the overlay part lands, what it draws is a test pattern: the frame dimmed, a box, the disc ID and a few lines
 * in this module's 8 x 8 font (ui/font8.c). L + R pressed from released within 300 ms closes, and so does HOME; a
 * suspend closes without writing. Every framebuffer write is checked against the abort flag: after a watchdog release
 * the running game owns its buffer again, and nothing here touches it. */
#include <pspkernel.h>
#include <stdarg.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <psppower.h>
#include <psputilsforkernel.h>
#include <string.h>
#include "../include/rubi_api.h"
#include "../include/rubi_fmt.h"
#include "../include/rubi_frame.h"
#include "../include/rubi_freeze.h"
#include "../include/rubi_ledger_budget.h"
#include "../include/rubi_preflight.h"
#include "../include/rubi_selftest.h"
#include "../include/rubi_session.h"
#include "../include/rubi_input.h"
#include "chord.h"
#include "clock.h"
#include "font8.h"
#include "mem.h"

PSP_MODULE_INFO("rubi_ui", PSP_MODULE_KERNEL, 0, 1);

/* module_start's thread: priority 0x77, so the load before the freeze does not run above the game (design §4,
 * review N10) [cited: uOFW modulemgr.c:1470-1474]. */
const unsigned int module_start_thread_parameter[4] __attribute__((used)) = {3, 0x77, RUBI_BUDGET_XB_UI_START_STACK, 0};

#define E_NOT_LINKED 0x8002013Au
#define GE_POLL_MS 100
#define BAND_Y 128
#define BAND_ROWS 16
#define MESSAGE_MS 2000

static RubiHost *H;
static RubiUi table;
static RubiFb shown, backup;
static void *backup_mem;
static int backup_uid = -1;
static uint32_t backup_bytes;
static int band_tier;

static void ui_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void ui_log(const char *fmt, ...)
{
    char line[176];
    va_list ap;
    va_start(ap, fmt);
    rubi_vfmt(line, sizeof(line), fmt, ap);
    va_end(ap);
    H->log(line);
}

static uint32_t now_ms(void) { return (uint32_t)sceKernelGetSystemTimeLow() / 1000u; } /* wraps after 71 min */

/* ---- buffers */

static int take_buffers(void)
{
    band_tier = H->tier == RUBI_OPEN_MESSAGE;
    if (!band_tier) {
        backup_bytes = RUBI_SCREEN_W * RUBI_SCREEN_H * 4u; /* any format fits */
        backup_mem = rubi_ui_mem_alloc(UI_ITEM_BACKUP, backup_bytes, &backup_uid);
        if (backup_mem)
            return 1;
        ui_log("ui: the frame backup (%u B) was refused: the message tier instead", (unsigned)backup_bytes);
        band_tier = 1; /* a failed allocation after a passed check degrades (design §3.4) */
    }
    backup_bytes = RUBI_MESSAGE_BAND; /* 16 rows at 8888 are 30,720 B, inside the frame backup's row */
    backup_mem = rubi_ui_mem_alloc(UI_ITEM_BACKUP, backup_bytes, &backup_uid);
    return backup_mem != NULL;
}

static void free_buffers(void)
{
    rubi_ui_mem_free(UI_ITEM_BACKUP, backup_uid, backup_bytes);
    backup_uid = -1;
    backup_mem = NULL;
}

/* ---- the freeze (design §6.1 step 4) */

/* 1 once the game is frozen and one more vblank has passed; 0 when the open ended first. */
static int ui_wait_freeze(void)
{
    int seen = 0;
    for (;;) {
        int st = H->state();
        H->heartbeat();
        if (st == RUBI_FZ_RELEASED || st == RUBI_FZ_IDLE)
            return 0; /* cancelled: busy game, the exit chord, the watchdog */
        if (H->close_request()) {
            H->end(RUBI_END_CLOSE, 0);
            return 0;
        }
        if (st == RUBI_FZ_FROZEN && seen)
            return 1;
        seen = st == RUBI_FZ_FROZEN; /* a refused wait undoes the freeze: it must still hold a vblank later */
        sceDisplayWaitVblankStart(); /* our kernel call is not hooked; a NEXTFRAME buffer is now the shown one */
    }
}

static int ge_idle(void)
{
    int i, rc = 0;
    for (i = 0; i <= GE_POLL_MS; i++) {
        rc = sceGeDrawSync(1); /* DrawSync(0) can wait for ever on a stalled list [cited: uOFW ge.c:2415-2463] */
        if (rc == 0)
            return 1;
        if ((uint32_t)rc == E_NOT_LINKED && H->ppsspp)
            return 1; /* PPSSPP has no sceGe_driver library */
        if (rc < 0)
            break;
        sceKernelDelayThread(1000);
        H->heartbeat();
    }
    ui_log("ui: the GE is still busy (%d) after %d ms: the open is aborted", rc, GE_POLL_MS);
    return 0;
}

static int get_frame(void)
{
    void *top = NULL;
    int stride = 0, fmt = 0;
    const char *why;
    sceDisplayGetFrameBuf(&top, &stride, &fmt, PSP_DISPLAY_SETBUF_IMMEDIATE); /* the buffer shown now */
    if (!rubi_frame_check((uint32_t)top, stride, fmt, H->p2_start, H->p2_size, &shown, &why)) {
        ui_log("ui: framebuffer 0x%08x stride %d format %d refused: %s", (unsigned)(uint32_t)top, stride, fmt, why);
        return 0;
    }
    H->frame = shown;
    /* a frame the game drew with the CPU can hold dirty lines: write its cached range back once (review N8) */
    sceKernelDcacheWritebackInvalidateRange((void *)((uint32_t)top & 0x1FFFFFFFu), rubi_frame_extent(stride, fmt));
    backup.pixels = backup_mem;
    backup.width = RUBI_FRAME_W;
    backup.height = band_tier ? BAND_ROWS : RUBI_FRAME_H;
    backup.stride = RUBI_FRAME_W;
    backup.format = fmt;
    ui_log("ui: frame 0x%08x stride %d format %d, drawn through 0x%08x", (unsigned)(uint32_t)top, stride, fmt,
           (unsigned)(uint32_t)shown.pixels);
    return 1;
}

/* ---- the CPU clock (design §4): what OCR will run at, checked once per open */

static void clock_check(char *out, int cap)
{
    RubiClock game = {scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt()}, target, got;
    if (game.cpu < 0 || (uint32_t)game.cpu == E_NOT_LINKED) {
        rubi_fmt(out, cap, "clock: not available here (0x%08x)", (unsigned)game.cpu);
        return;
    }
    if (!rubi_clock_plan(RUBI_CLOCK_OCR_CPU, &game, &target)) {
        rubi_fmt(out, cap, "clock: %d/%d MHz, OCR runs at it", game.cpu, game.bus);
        return;
    }
    scePowerSetClockFrequency(target.cpu, target.cpu, target.bus);
    got.cpu = scePowerGetCpuClockFrequencyInt();
    got.bus = scePowerGetBusClockFrequencyInt();
    scePowerSetClockFrequency(game.cpu, game.cpu, game.bus); /* the game's clock back before it resumes */
    rubi_fmt(out, cap, "clock: game %d/%d MHz; for OCR asked %d/%d, got %d/%d%s; restored %d/%d", game.cpu, game.bus,
             target.cpu, target.bus, got.cpu, got.bus, rubi_clock_took(&target, &got) ? "" : " (the CFW keeps it)",
             scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
}

/* ---- the self-test build's frame dumps (tests/ppsspp/run.py reads them; never committed) */

#ifdef RUBI_SELFTEST
static void dump(const char *name, const RubiFb *fb)
{
    char path[128], head[16] = "RUBIRAW1";
    int fd, y, bpp = rubi_fb_bytes_per_pixel(fb->format);
    if (!H->selftest)
        return;
    rubi_fmt(path, sizeof(path), "%s%s", H->data_dir, name);
    head[8] = (char)(fb->width & 0xFF), head[9] = (char)(fb->width >> 8);
    head[10] = (char)(fb->height & 0xFF), head[11] = (char)(fb->height >> 8);
    head[12] = (char)fb->format, head[13] = (char)bpp, head[14] = head[15] = 0;
    if (!H->io_begin())
        return; /* the game is ending */
    fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd >= 0) {
        sceIoWrite(fd, head, sizeof(head));
        for (y = 0; y < fb->height; y++)
            sceIoWrite(fd, (uint8_t *)fb->pixels + (uint32_t)y * (uint32_t)fb->stride * (uint32_t)bpp,
                       (SceSize)(fb->width * bpp));
        sceIoClose(fd);
    }
    H->io_end();
    H->heartbeat();
}
#else
#define dump(name, fb) ((void)0)
#endif

#ifdef RUBI_SELFTEST
/* Self-test only (hang_ui, the watchdog tests): RubiUi stops here, with no heartbeat, until the watchdog releases the
 * game (block: it waits; loop: it spins), then goes on as a late UI would. */
static void hang_until_abort(const char *where)
{
    ui_log("ui: self-test hang_ui at the %s: no heartbeat until the watchdog releases the game", where);
    if (H->hang_ui == RUBI_HANG_LOOP)
        while (H->may_draw())
            ;
    else
        while (H->may_draw())
            sceKernelDelayThread(100000);
    ui_log("ui: released by the watchdog: the frame is left to the game");
}
#endif

/* ---- drawing */

/* The frame dimmed from the backup, in bands, stopping at an abort. */
static int draw_pattern(const char *const *lines, int n)
{
    int y;
    for (y = 0; y < RUBI_FRAME_H; y += 34) {
        if (!H->may_draw())
            return 0;
        rubi_tp_dim_rows(&shown, &backup, y, y + 34);
#ifdef RUBI_SELFTEST
        if (y == 0 && H->selftest && H->hang_ui == RUBI_HANG_DRAW)
            hang_until_abort("draw"); /* the next band must not be drawn */
#endif
    }
    if (!H->may_draw())
        return 0;
    rubi_tp_box_text(&shown, lines, n);
    return 1;
}

static void restore(void)
{
    RubiFb band_dst = shown;
    int y;
    if (band_tier) {
        band_dst.pixels = (uint8_t *)shown.pixels + (uint32_t)BAND_Y * (uint32_t)shown.stride *
                                                         (uint32_t)rubi_fb_bytes_per_pixel(shown.format);
        band_dst.height = BAND_ROWS;
        if (H->may_draw())
            rubi_tp_copy_rows(&band_dst, &backup, 0, BAND_ROWS);
        return;
    }
    for (y = 0; y < RUBI_FRAME_H; y += 34) {
        if (!H->may_draw())
            return; /* the running game owns its buffer again */
        rubi_tp_copy_rows(&shown, &backup, y, y + 34);
    }
}

/* The message-only tier (design §12): an opaque band over the frozen frame for 2 s, its rows saved and restored. */
static void ui_message(void)
{
    RubiFb band = shown, src;
    char text[96];
    uint32_t t0;
    int x, y;
    band.pixels = (uint8_t *)shown.pixels + (uint32_t)BAND_Y * (uint32_t)shown.stride *
                                                (uint32_t)rubi_fb_bytes_per_pixel(shown.format);
    band.height = BAND_ROWS;
    src = band;
    rubi_tp_copy_rows(&backup, &src, 0, BAND_ROWS);
    /* needed: the no-OCR tier, the one that would have opened, and the reserve (design §12) */
    rubi_fmt(text, sizeof(text), "Rubi: not enough memory to open (P%d: %d KiB free, %u KiB needed)", H->partition,
             (int)(H->largest / 1024), (unsigned)((RUBI_TIER_NO_OCR + H->reserve) / 1024u));
    H->busy(MESSAGE_MS + 500); /* a fixed wait announces itself (design §6.6) */
    for (y = 0; y < BAND_ROWS && H->may_draw(); y++)
        for (x = 0; x < band.width; x++)
            rubi_px_set(&band, x, y, 0);
    for (x = 0; text[x] && 8 + x * 8 + 8 <= band.width && H->may_draw(); x++)
        rubi_tp_char(&band, 8 + x * 8, 4, 1, (unsigned char)text[x]);
    t0 = now_ms();
    while (now_ms() - t0 < MESSAGE_MS && H->may_draw())
        sceKernelDelayThread(50000);
}

/* ---- the open */

static void ui_close(int write_marks, int reason)
{
#ifdef RUBI_SELFTEST
    if (H->selftest && H->hang_ui == RUBI_HANG_CLOSE)
        hang_until_abort("close"); /* the restore below must then write nothing */
#endif
    restore();
    dump(H->may_draw() ? "selftest_closed.raw" : "selftest_after.raw", &shown);
    H->end(reason, write_marks); /* open=0 and ok while frozen, then the release */
}

static int ui_loop(void)
{
    RubiCloseRule rule;
    RubiInput in;
    H->input(&in);
    rubi_close_init(&rule, RUBI_BTN_L | RUBI_BTN_R, in.buttons);
    for (;;) {
        sceKernelDelayThread(16000); /* about a frame: the game's other threads keep running */
        if (!H->may_draw())
            return -1; /* aborted: no restore */
        H->heartbeat();
        if (H->close_request() == RUBI_CLOSE_SUSPEND) {
            ui_log("ui: closing for a suspend (nothing written)");
            ui_close(0, RUBI_END_CLOSE);
            return 0;
        }
        H->input(&in);
        if (in.buttons & RUBI_BTN_HOME) {
            ui_log("ui: HOME: closing first, then the system's menu");
            ui_close(1, RUBI_END_CLOSE);
            return 0;
        }
        if (rubi_close_step(&rule, in.buttons, in.time_us)) {
            ui_log("ui: L + R: closing");
            ui_close(1, RUBI_END_CLOSE);
            return 0;
        }
    }
}

static void ui_open(void)
{
    char l2[64], l3[64], l4[64], clk[120];
    const char *lines[RUBI_TP_LINES];
    uint32_t t_frozen;
    int n = 0;
    if (!ui_wait_freeze())
        return;
    t_frozen = now_ms();
    if (!ge_idle()) {
        H->end(RUBI_END_GE, 0);
        return;
    }
    if (!get_frame()) {
        H->end(RUBI_END_FRAME, 0);
        return;
    }
    if (band_tier) {
        if (!H->may_draw())
            return;
        H->opened();
        ui_message();
        if (H->may_draw())
            ui_close(1, RUBI_END_CLOSE);
        return;
    }
    rubi_tp_copy_rows(&backup, &shown, 0, RUBI_FRAME_H); /* the game's frame, exactly, for the close */
    dump("selftest_backup.raw", &backup);
    if (!H->may_draw())
        return;
    H->opened(); /* open=1, while frozen */
    clock_check(clk, sizeof(clk));
    rubi_fmt(l2, sizeof(l2), "P%d, %s tier", H->partition, rubi_tier_name(H->tier));
    rubi_fmt(l3, sizeof(l3), "largest free block %d KiB", (int)(H->largest / 1024));
    rubi_fmt(l4, sizeof(l4), "L + R or HOME closes");
    lines[n++] = H->disc_id;
    lines[n++] = "Rubi for PSP test pattern";
    lines[n++] = l2;
    lines[n++] = l3;
    lines[n++] = l4;
    lines[n++] = clk;
    if (H->note)
        lines[n++] = rubi_note_message(H->note);
    if (!draw_pattern(lines, n)) {
        dump("selftest_after.raw", &shown); /* released while drawing: what the game's buffer holds now */
        return;
    }
    ui_log("ui: drawn %u ms after the freeze; %s", (unsigned)(now_ms() - t_frozen), clk);
#ifdef RUBI_SELFTEST
    if (H->selftest) {
        /* the drawn buffer is the one the display shows (a NEXTFRAME buffer was latched before the draw) */
        void *top = NULL;
        int stride = 0, fmt = 0;
        sceDisplayWaitVblankStart();
        sceDisplayGetFrameBuf(&top, &stride, &fmt, PSP_DISPLAY_SETBUF_IMMEDIATE);
        ui_log("ui: shown after a vblank: 0x%08x", (unsigned)(uint32_t)top);
        dump("selftest_open.raw", &shown);
    }
#endif
    H->log_flush(); /* the game is frozen: the open's lines go to log.txt now */
#ifdef RUBI_SELFTEST
    if (H->selftest && (H->hang_ui == RUBI_HANG_BLOCK || H->hang_ui == RUBI_HANG_LOOP || H->hang_ui == RUBI_HANG_STUCK)) {
        hang_until_abort("open");
        while (H->hang_ui == RUBI_HANG_STUCK) /* never exits: the module must stay loaded */
            sceKernelDelayThread(1000000);
        return;
    }
#endif
    ui_loop();
}

static int rubi_ui_thread(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    if (!take_buffers()) {
        ui_log("ui: no room for the base buffers");
        H->ready(RUBI_READY_NO_MEMORY);
    } else {
        H->ready(RUBI_READY_OK);
        ui_open();
        free_buffers();
    }
    ui_log("ui: extra pool %u B in buffers after the close (%u B held: the image and stacks, freed by the unload); "
           "%u takes refused", (unsigned)rubi_ui_mem_buffers(), (unsigned)rubi_ui_mem_held(),
           (unsigned)rubi_ui_mem_refused());
    sceKernelExitDeleteThread(0);
    return 0;
}

int module_start(SceSize args, void *argp)
{
    RubiHost *h;
    SceUID th;
    if (args < sizeof(RubiHost *) || !argp)
        return 1;
    h = *(RubiHost **)argp;
    if (!h || h->size < 12)
        return 1;
    h->ui_api = RUBI_API_VERSION; /* first: the host learns which build this is, even when refused */
    if (h->api != RUBI_API_VERSION || h->size != sizeof(RubiHost))
        return 1; /* Reinstall Rubi: the two modules are from different builds (design §12) */
    H = h;
    rubi_ui_mem_init(h);
    table.size = sizeof(table);
    table.api = RUBI_API_VERSION;
    th = rubi_thread_create(UI_ITEM_STACK, "RubiUi", rubi_ui_thread, RUBI_PRIO_UI, RUBI_STACK_UI);
    if (th < 0) {
        h->ui_status = th; /* RubiMain logs it (host->ui stays NULL); this 4 KiB start stack makes no host call */
        return 1;
    }
    table.thread = th;
    h->ui = &table;
    sceKernelStartThread(th, 0, NULL);
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    return 0; /* RubiMain stops the module only after RubiUi has exited */
}
