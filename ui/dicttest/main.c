/* rubi_dicttest.prx: the dictionary's self-test module (built only with RUBI_SELFTEST=1, never released; design §14).
 *
 * The dictionary code belongs to the UI module (rubi_ui.prx, AGENTS.md memory rule 2: none of it in the resident
 * module), and the UI module, its loader and its self-test input are the display part's. Until they land, this module
 * runs the dictionary's self-test (ui/dict_selftest.c) on the PSP side: PPSSPP loads it as a second plugin beside
 * rubi.prx, and at its start it reads dictcases.txt from Rubi's data directory, runs every case through ui/dict.c and
 * ui/readings.c on the data directory's dict/ files, appends the result lines to log.txt and unloads itself. The
 * same routine then runs from the UI module's self-test path (docs/dictionary.md).
 *
 * Its buffers are static stand-ins for the UI module's ledger items of the same sizes (RUBI_BUDGET_XB_DICT_ARENA,
 * RUBI_BUDGET_XR_READINGS, RUBI_BUDGET_XB_TEXT): this module takes nothing from a pool, and runs in its start thread,
 * whose stack is RubiUi's (RUBI_STACK_UI), so the stack check covers the dictionary's chains at that size. */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <string.h>
#include "dict_selftest.h"
#include "../../include/rubi_fmt.h"
#include "../../include/rubi_ledger_budget.h"
#include "../../include/rubi_paths.h"

PSP_MODULE_INFO("rubi_dicttest", PSP_MODULE_KERNEL, 0, 1);

/* module_start's thread: RubiUi's priority and stack (design §4) [cited: uOFW modulemgr.c:1470-1474, :1716-1725] */
const unsigned int module_start_thread_parameter[4] __attribute__((used)) = {3, 0x30, RUBI_STACK_UI, 0};

#define CASES_MAX (48u * RUBI_KIB) /* the bench's cases too (tools/dict_bench_cases.py) */
#define LOG_MAX (48u * RUBI_KIB)

static uint64_t block[RUBI_BUDGET_XB_DICT_ARENA / 8];
static uint64_t scratch[RUBI_BUDGET_XR_READINGS / 8];
static uint64_t text_mem[RUBI_BUDGET_XB_TEXT / 8];
static char cases[CASES_MAX];
static char logbuf[LOG_MAX];
static int logged;
static VjoConfig cfg;
static char dir[RUBI_PATH_MAX];

static int append(const char *path, const void *buf, int len)
{
    int n;
    SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    if (fd < 0)
        return fd;
    n = sceIoWrite(fd, buf, (SceSize)len);
    sceIoClose(fd);
    return n == len ? 0 : -1;
}

static void flush(void)
{
    char path[RUBI_PATH_MAX + 16];
    if (!logged)
        return;
    rubi_fmt(path, sizeof(path), "%slog.txt", dir);
    append(path, logbuf, logged);
    logged = 0;
}

/* One line of log.txt, as rubi.prx writes its own: "[s.mmm] " and the line. Buffered; written when full and at the
 * end (the game has not started yet: a write before the game runs, design §11). */
static void log_line(void *ud, const char *line)
{
    uint32_t t = (uint32_t)sceKernelGetSystemTimeLow() / 1000u;
    int n = (int)strlen(line);
    (void)ud;
    if (n > 1000)
        n = 1000;
    if (logged + n + 32 > (int)LOG_MAX)
        flush();
    logged += rubi_fmt(logbuf + logged, (int)LOG_MAX - logged, "[%u.%03u] ", (unsigned)(t / 1000u),
                       (unsigned)(t % 1000u));
    memcpy(logbuf + logged, line, (size_t)n);
    logged += n;
    logbuf[logged++] = '\n';
}

static int read_file(const char *path, char *buf, int cap)
{
    int n;
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0)
        return fd;
    n = sceIoRead(fd, buf, (SceSize)cap - 1);
    sceIoClose(fd);
    if (n >= 0)
        buf[n] = 0;
    return n;
}

/* Rubi's data directory: the first candidate with a config.ini (design §15; PPSSPP passes a plugin no path, and this
 * module is not rubi.prx, whose path names the directory on a CFW). */
static void find_dir(void)
{
    for (int i = 0; i < RUBI_DIR_CANDIDATES; i++) {
        char probe[RUBI_PATH_MAX + 16];
        SceIoStat st;
        rubi_fmt(probe, sizeof(probe), "%sconfig.ini", rubi_dir_candidates[i]);
        memset(&st, 0, sizeof(st));
        if (sceIoGetstat(probe, &st) >= 0) {
            rubi_fmt(dir, sizeof(dir), "%s", rubi_dir_candidates[i]);
            return;
        }
    }
    rubi_fmt(dir, sizeof(dir), "%s", rubi_dir_candidates[0]);
}

int module_start(SceSize args, void *argp)
{
    char path[RUBI_PATH_MAX + 32], line[160];
    RubiDictSelftest t;
    uint32_t t0;
    int n, ran;
    (void)args;
    (void)argp;
    find_dir();
    rubi_fmt(path, sizeof(path), "%sdictcases.txt", dir);
    n = read_file(path, cases, (int)CASES_MAX);
    if (n < 0) {
        rubi_fmt(line, sizeof(line), "dict: self-test: no %s (0x%08x)", path, (unsigned)n);
        log_line(NULL, line);
        flush();
        return 1;
    }
    memset(&t, 0, sizeof(t));
    t.cases = cases;
    t.data_dir = dir;
    t.block = block;
    t.block_size = sizeof(block);
    t.scratch = scratch;
    t.scratch_size = sizeof(scratch);
    t.text_mem = text_mem;
    t.text_size = sizeof(text_mem);
    t.cfg = &cfg;
    t.log = log_line;
    rubi_fmt(line, sizeof(line), "dict: self-test of %s (%d B), block %u B, scratch %u B, stack %u B", path, n,
             (unsigned)sizeof(block), (unsigned)sizeof(scratch), (unsigned)RUBI_STACK_UI);
    log_line(NULL, line);
    t0 = (uint32_t)sceKernelGetSystemTimeLow();
    ran = rubi_dict_selftest(&t);
    rubi_fmt(line, sizeof(line), "dict: self-test done: %d cases in %u ms (PPSSPP: emulator time)", ran,
             (unsigned)(((uint32_t)sceKernelGetSystemTimeLow() - t0) / 1000u));
    log_line(NULL, line);
    {
        int free_stack = sceKernelGetThreadStackFreeSize(0); /* an error code under PPSSPP, which lacks the call */
        rubi_fmt(line, sizeof(line), "dict: start thread stack free: %d of %u B%s", free_stack,
                 (unsigned)RUBI_STACK_UI, free_stack < 0 ? " (not available here)" : "");
        log_line(NULL, line);
    }
    flush();
    return 1; /* SCE_KERNEL_NO_RESIDENT: unloaded at once [cited: uOFW include/common/module.h:130] */
}

int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    return 0;
}
