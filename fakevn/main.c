/* fakevn: a stand-in PSP visual novel for the PPSSPP tests (docs/design.md §14). It shows its pages one after
 * another, keeping the shown page as one CP932 string in a static buffer (the static-buffer hook path) and passing
 * each page to show_page() in a0 (the code-hook path), then exits. FAKEVN_FRAMES_PER_PAGE frames a page. */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <string.h>
#include "pages.h"

PSP_MODULE_INFO("fakevn", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

#ifndef FAKEVN_FRAMES_PER_PAGE
#define FAKEVN_FRAMES_PER_PAGE 240
#endif

/* The shown page, as the static-buffer profile reads it: a magic, then the NUL-terminated text. */
struct fakevn_page {
    char magic[8];
    char text[248];
};
volatile struct fakevn_page fakevn_shown = {{'F', 'A', 'K', 'E', 'V', 'N', '0', '1'}, {0}};

__attribute__((noinline)) void show_page(const char *text)
{
    int i = 0;
    for (; text[i] && i < (int)sizeof(fakevn_shown.text) - 1; i++)
        fakevn_shown.text[i] = text[i];
    fakevn_shown.text[i] = 0;
    pspDebugScreenSetXY(0, 4);
    pspDebugScreenPrintf("page of %d bytes        ", i);
}

/* ms0:/fakevn.ini's "seconds = N" (a test that needs a longer game, such as the debug build's probe lines every 10 s):
 * the pages are shown again and again for N seconds. 0 without the file: each page once. */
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

int main(void)
{
    int p = 0, f, frames, shown = 0;
    pspDebugScreenInit();
    pspDebugScreenPrintf("fakevn: Rubi for PSP test VN\n");
    frames = run_seconds() * 60;
    do {
        show_page(fakevn_pages[p]);
        for (f = 0; f < FAKEVN_FRAMES_PER_PAGE; f++)
            sceDisplayWaitVblankStart();
        shown += FAKEVN_FRAMES_PER_PAGE;
        p = (p + 1) % FAKEVN_PAGES;
    } while (p != 0 || shown < frames);
    sceKernelExitGame();
    return 0;
}
