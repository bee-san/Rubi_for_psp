#include <pspkernel.h>
#include <string.h>
#include "rubi.h"

int rubi_io_read(const char *path, void *buf, int cap)
{
    int n;
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0)
        return fd;
    n = sceIoRead(fd, buf, (SceSize)cap);
    sceIoClose(fd);
    return n;
}

static int write_mode(const char *path, const void *buf, int len, int flags)
{
    int n;
    SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | flags, 0777);
    if (fd < 0)
        return fd;
    n = sceIoWrite(fd, buf, (SceSize)len);
    sceIoClose(fd);
    return n == len ? 0 : (n < 0 ? n : -1);
}

int rubi_io_write(const char *path, const void *buf, int len) { return write_mode(path, buf, len, PSP_O_TRUNC); }
int rubi_io_write_in_place(const char *path, const void *buf, int len) { return write_mode(path, buf, len, 0); }

int rubi_io_size(const char *path)
{
    SceIoStat st;
    memset(&st, 0, sizeof(st));
    if (sceIoGetstat(path, &st) < 0)
        return -1;
    return st.st_size > 0x7FFFFFFF ? 0x7FFFFFFF : (int)st.st_size;
}
int rubi_io_append(const char *path, const void *buf, int len) { return write_mode(path, buf, len, PSP_O_APPEND); }

int rubi_io_exists(const char *path)
{
    SceIoStat st;
    memset(&st, 0, sizeof(st));
    return sceIoGetstat(path, &st) >= 0;
}

void rubi_path(char *out, int cap, const char *name)
{
    int a = (int)strlen(g_rubi.dir), b = (int)strlen(name);
    if (a + b + 1 > cap) {
        out[0] = 0;
        return;
    }
    memcpy(out, g_rubi.dir, (size_t)a);
    memcpy(out + a, name, (size_t)b + 1);
}
