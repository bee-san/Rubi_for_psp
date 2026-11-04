/* fakevn: a stand-in PSP visual novel for the PPSSPP tests (docs/design.md §14). It shows its pages one after
 * another, keeping the shown page as one CP932 string in a static buffer (the static-buffer hook path) and passing
 * each page to show_page() in a0 (the code-hook path), then exits. FAKEVN_FRAMES_PER_PAGE frames a page.
 *
 * Each frame its main thread flips its two framebuffers as many games do: sceDisplaySetFrameBuf(back, NEXTFRAME), then
 * sceDisplayWaitVblankStart (design §14: the freeze's vblank wait is tested against the latched buffer). Both buffers
 * show the page's colour; the last pixel tells them apart (red in A, green in B). Each frame it also reads the pad
 * (sceCtrlPeekBufferPositive and sceCtrlReadLatch). A second thread, the ticker, at a lower priority, waits for vblank
 * in a loop and counts, as a game's other display thread would (the freeze must hold it too).
 *
 * At its end it writes ms0:/fakevn.txt for the tests: the two threads' UIDs; per page its frames, the vblank counts at
 * its start and end and the ticker's counts then; every change of the buttons it read and every latch make, with the
 * vblank count; and every display call of the main thread that took more than 30 vblanks ("long setfb" or "long
 * wait"): only a frozen game's calls take that long.
 *
 * ms0:/fakevn.ini's "seconds = N" (a test that needs a longer game, such as the debug build's probe lines every 10 s):
 * the pages are shown again and again for N seconds. Without the file: each page once. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <string.h>
#include "pages.h"

PSP_MODULE_INFO("fakevn", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_MAIN_THREAD_PRIORITY(0x20);

#ifndef FAKEVN_FRAMES_PER_PAGE
#define FAKEVN_FRAMES_PER_PAGE 240
#endif
#define STRIDE 512
#define BUF_A ((uint32_t *)0x04000000)
#define BUF_B ((uint32_t *)0x04088000) /* 512 x 272 x 4 B after A */
#define LONG_CALL 30                   /* vblanks: a display call that takes longer was held by a freeze */
#define TICKER_PRIO 0x30               /* below the main thread's 0x20 */

/* The shown page, as the static-buffer profile reads it: a magic, then the NUL-terminated text. */
struct fakevn_page {
    char magic[8];
    char text[248];
};
volatile struct fakevn_page fakevn_shown = {{'F', 'A', 'K', 'E', 'V', 'N', '0', '1'}, {0}};

/* the page colours (ABGR 8888), known to the tests */
static const uint32_t colours[4] = {0xFF603020u, 0xFF206040u, 0xFF402060u, 0xFF605020u};

static char out[8192];
static int out_len;
static volatile unsigned ticks;
static volatile int running = 1;

static void put(const char *s)
{
    while (*s && out_len < (int)sizeof(out) - 1)
        out[out_len++] = *s++;
}

static void put_u(unsigned v)
{
    char t[12];
    int n = 0;
    do
        t[n++] = (char)('0' + v % 10);
    while ((v /= 10) && n < 11);
    while (n)
        out[out_len < (int)sizeof(out) - 1 ? out_len++ : out_len] = t[--n];
}

static void put_x(unsigned v)
{
    int i;
    put("0x");
    for (i = 28; i >= 0; i -= 4) {
        char c[2] = {"0123456789abcdef"[(v >> i) & 15], 0};
        put(c);
    }
}

static void paint(uint32_t *buf, int page, uint32_t mark, int len)
{
    int i;
    for (i = 0; i < STRIDE * 272; i++)
        buf[i] = colours[page % 4];
    buf[271 * STRIDE + 479] = mark;
    pspDebugScreenSetBase(buf);
    pspDebugScreenSetXY(0, 2);
    pspDebugScreenPrintf("fakevn page %d (%d bytes)", page, len);
}

__attribute__((noinline)) void show_page(const char *text)
{
    int i = 0;
    for (; text[i] && i < (int)sizeof(fakevn_shown.text) - 1; i++)
        fakevn_shown.text[i] = text[i];
    fakevn_shown.text[i] = 0;
}

static int run_seconds(void)
{
    char buf[64];
    int n, i, v = 0;
    SceUID fd = sceIoOpen("ms0:/fakevn.ini", PSP_O_RDONLY, 0);
    if (fd < 0)
        return 0;
    n = sceIoRead(fd, buf, sizeof(buf) - 1);
    sceIoClose(fd);
    for (i = 0; i < n && (buf[i] < '0' || buf[i] > '9'); i++)
        ;
    for (; i < n && buf[i] >= '0' && buf[i] <= '9' && v < 3600; i++)
        v = v * 10 + (buf[i] - '0');
    return v;
}

static int ticker(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    while (running) {
        sceDisplayWaitVblankStart();
        ticks++;
    }
    return 0;
}

/* A display call, and a line when it took more than LONG_CALL vblanks. */
static void timed(const char *name, unsigned v0)
{
    unsigned v1 = (unsigned)sceDisplayGetVcount();
    if (v1 - v0 > LONG_CALL) {
        put("long ");
        put(name);
        put(" ");
        put_u(v1 - v0);
        put(" vcount ");
        put_u(v1);
        put("\n");
    }
}

int main(void)
{
    int p = 0, f, frames, shown = 0, back = 1;
    unsigned seen = 0;
    SceCtrlData pad;
    SceCtrlLatch latch;
    SceUID tk;
    pspDebugScreenInitEx(BUF_A, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
    pspDebugScreenEnableBackColor(0);
    frames = run_seconds() * 60;
    tk = sceKernelCreateThread("fakevn_ticker", ticker, TICKER_PRIO, 4096, THREAD_ATTR_USER, NULL);
    if (tk >= 0)
        sceKernelStartThread(tk, 0, NULL);
    put("thread main ");
    put_x((unsigned)sceKernelGetThreadId());
    put(" ticker ");
    put_x((unsigned)tk);
    put("\n");
    do {
        unsigned v0 = (unsigned)sceDisplayGetVcount(), t0 = ticks;
        show_page(fakevn_pages[p]);
        paint(BUF_A, p, 0xFF0000FFu, (int)strlen(fakevn_pages[p]));
        paint(BUF_B, p, 0xFF00FF00u, (int)strlen(fakevn_pages[p]));
        for (f = 0; f < FAKEVN_FRAMES_PER_PAGE; f++) {
            unsigned v = (unsigned)sceDisplayGetVcount();
            sceDisplaySetFrameBuf(back ? BUF_B : BUF_A, STRIDE, PSP_DISPLAY_PIXEL_FORMAT_8888,
                                  PSP_DISPLAY_SETBUF_NEXTFRAME);
            timed("setfb", v);
            back ^= 1;
            v = (unsigned)sceDisplayGetVcount();
            sceDisplayWaitVblankStart();
            timed("wait", v);
            memset(&pad, 0, sizeof(pad));
            if (sceCtrlPeekBufferPositive(&pad, 1) > 0 && (pad.Buttons & 0xFFFF) != seen) {
                seen = pad.Buttons & 0xFFFF;
                put("buttons ");
                put_x(seen);
                put(" vcount ");
                put_u((unsigned)sceDisplayGetVcount());
                put("\n");
            }
            if (sceCtrlReadLatch(&latch) >= 0 && (latch.uiMake & 0xFFFF)) {
                put("latch make ");
                put_x(latch.uiMake & 0xFFFF);
                put(" vcount ");
                put_u((unsigned)sceDisplayGetVcount());
                put("\n");
            }
        }
        put("page ");
        put_u((unsigned)p);
        put(" frames ");
        put_u((unsigned)f);
        put(" vcount ");
        put_u(v0);
        put(" ");
        put_u((unsigned)sceDisplayGetVcount());
        put(" ticks ");
        put_u(t0);
        put(" ");
        put_u(ticks);
        put("\n");
        shown += FAKEVN_FRAMES_PER_PAGE;
        p = (p + 1) % FAKEVN_PAGES;
    } while (p != 0 || shown < frames);
    running = 0;
    {
        int fd = sceIoOpen("ms0:/fakevn.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
        if (fd >= 0) {
            sceIoWrite(fd, out, (SceSize)out_len);
            sceIoClose(fd);
        }
    }
    sceKernelExitGame();
    return 0;
}
