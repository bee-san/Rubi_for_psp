/* See fake_sceio.h. */
#define _POSIX_C_SOURCE 200809L
#include "fake_sceio.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../../ui/kernel_io.h"

FakeSceIo fake_sceio;

#define ERR_NOENT ((int)0x80010002) /* SCE_ERROR_ERRNO_ENOENT */
#define ERR_IO ((int)0x80010005)    /* SCE_ERROR_ERRNO_EIO */
#define ERR_MFILE ((int)0x80010018) /* SCE_ERROR_ERRNO_EMFILE */
#define ERR_BADF ((int)0x80010009)  /* SCE_ERROR_ERRNO_EBADF */
#define MAX_FDS 64

static int fds[MAX_FDS]; /* the fake's descriptor i is POSIX's fds[i] + 1 (0: free) */

void fake_sceio_reset(void)
{
    for (int i = 0; i < MAX_FDS; i++)
        if (fds[i]) {
            close(fds[i] - 1);
            fds[i] = 0;
        }
    memset(&fake_sceio, 0, sizeof(fake_sceio));
}

static int real(SceUID fd)
{
    return fd >= 0 && fd < MAX_FDS && fds[fd] ? fds[fd] - 1 : -1;
}

static int due(int *at)
{
    if (*at > 0 && --*at == 0)
        return 1;
    return 0;
}

SceUID sceIoOpen(const char *file, int flags, SceMode mode)
{
    int fd, slot = -1;
    (void)mode;
    if (flags != PSP_O_RDONLY)
        return ERR_IO; /* the dictionary only reads */
    if (due(&fake_sceio.fail_open_at) || (fake_sceio.max_open && fake_sceio.open_now >= fake_sceio.max_open))
        return ERR_MFILE;
    for (int i = 0; i < MAX_FDS && slot < 0; i++)
        if (!fds[i])
            slot = i;
    if (slot < 0)
        return ERR_MFILE;
    fd = open(file, O_RDONLY);
    if (fd < 0)
        return ERR_NOENT;
    fds[slot] = fd + 1;
    fake_sceio.opens++;
    fake_sceio.open_now++;
    return slot;
}

int sceIoClose(SceUID fd)
{
    int r = real(fd);
    if (r < 0)
        return ERR_BADF;
    close(r);
    fds[fd] = 0;
    fake_sceio.closes++;
    fake_sceio.open_now--;
    return 0;
}

int sceIoRead(SceUID fd, void *data, SceSize size)
{
    int r = real(fd);
    ssize_t got;
    off_t at;
    if (r < 0)
        return ERR_BADF;
    fake_sceio.reads++;
    at = lseek(r, 0, SEEK_CUR);
    if (fake_sceio.n_log < FAKE_SCEIO_LOG) {
        struct stat st;
        fake_sceio.log[fake_sceio.n_log++] =
            (FakeRead){fd, fstat(r, &st) ? 0 : (uint64_t)st.st_size, (uint64_t)at, size};
    }
    if (due(&fake_sceio.fail_read_at))
        return ERR_IO;
    if (fake_sceio.short_reads && size > 1)
        size /= 2;
    do
        got = read(r, data, size);
    while (got < 0 && errno == EINTR);
    return got < 0 ? ERR_IO : (int)got;
}

SceOff sceIoLseek(SceUID fd, SceOff offset, int whence)
{
    int r = real(fd);
    off_t at;
    if (r < 0)
        return ERR_BADF;
    if (whence != PSP_SEEK_END) /* ui/dict_io.c's size query is no seek of a read */
        fake_sceio.seeks++;
    if (whence != PSP_SEEK_END && due(&fake_sceio.fail_seek_at))
        return ERR_IO;
    at = lseek(r, (off_t)offset, whence == PSP_SEEK_SET ? SEEK_SET : whence == PSP_SEEK_CUR ? SEEK_CUR : SEEK_END);
    return at < 0 ? ERR_IO : (SceOff)at;
}

SceInt64 sceKernelGetSystemTimeWide(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (SceInt64)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
