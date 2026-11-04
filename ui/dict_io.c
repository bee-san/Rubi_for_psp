/* VjoPlatform's files on the PSP's kernel file API: see dict_io.h. */
#include "dict_io.h"

#include <string.h>
#include "kernel_io.h"

static uint32_t now_us32(void)
{
    return (uint32_t)sceKernelGetSystemTimeWide();
}

static uint64_t io_now_us(void *ud)
{
    (void)ud;
    return (uint64_t)sceKernelGetSystemTimeWide();
}

/* Exactly n bytes at off: 0, or -1 on a short file, a seek or a read that failed. */
static int io_read(void *ctx, uint64_t off, void *dst, size_t n)
{
    RubiDictIoFile *f = (RubiDictIoFile *)ctx;
    RubiDictIo *io = f->io;
    uint8_t *out = (uint8_t *)dst;
    uint32_t t0 = now_us32();
    int rc = 0;
    io->counts.reads++;
    io->counts.bytes += (uint32_t)n;
    if (f->fd < 0 || off > f->size || n > f->size - off) {
        rc = -1;
        goto done;
    }
    if (f->pos != off) {
        SceOff at = sceIoLseek(f->fd, (SceOff)off, PSP_SEEK_SET);
        io->counts.seeks++;
        if (at != (SceOff)off) {
            io->last_error = (int)at;
            f->pos = UINT64_MAX;
            rc = -1;
            goto done;
        }
        f->pos = off;
    }
    while (n) {
        /* one sceIoRead for the whole request; a short read goes on from where it stopped */
        SceSize want = n > 0x7FFFFFFFu ? 0x7FFFFFFFu : (SceSize)n;
        int got = sceIoRead(f->fd, out, want);
        if (got <= 0 || (SceSize)got > want) {
            io->last_error = got;
            f->pos = UINT64_MAX;
            rc = -1;
            goto done;
        }
        out += got;
        n -= (size_t)got;
        f->pos += (uint64_t)got;
    }
done:
    if (rc)
        io->counts.errors++;
    io->counts.read_us += now_us32() - t0;
    return rc;
}

static void io_close(void *ctx)
{
    RubiDictIoFile *f = (RubiDictIoFile *)ctx;
    if (f->fd >= 0) {
        sceIoClose(f->fd);
        f->io->counts.closes++;
    }
    f->fd = -1;
}

static int io_open(void *ud, const char *path, VjoFile *out)
{
    RubiDictIo *io = (RubiDictIo *)ud;
    RubiDictIoFile *f = NULL;
    SceUID fd;
    SceOff size;
    for (int i = 0; i < RUBI_DICT_IO_FILES && !f; i++)
        if (io->files[i].fd < 0)
            f = &io->files[i];
    if (!f) {
        io->counts.errors++;
        return -1;
    }
    fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) {
        io->last_error = fd;
        io->counts.errors++;
        return -1;
    }
    size = sceIoLseek(fd, 0, PSP_SEEK_END);
    if (size < 0) {
        io->last_error = (int)size;
        io->counts.errors++;
        sceIoClose(fd);
        return -1;
    }
    f->fd = fd;
    f->size = (uint64_t)size;
    f->pos = (uint64_t)size;
    f->io = io;
    io->counts.opens++;
    memset(out, 0, sizeof(*out));
    out->ctx = f;
    out->size = (uint64_t)size;
    out->read = io_read;
    out->close = io_close;
    out->stamp = 0; /* unknown: only the OCR models' cache reads it (core/file.h) */
    return 0;
}

void rubi_dict_io_init(RubiDictIo *io, VjoPlatform *p)
{
    memset(io, 0, sizeof(*io));
    for (int i = 0; i < RUBI_DICT_IO_FILES; i++) {
        io->files[i].fd = -1;
        io->files[i].io = io;
    }
    p->ud = io;
    p->file_open = io_open;
    p->now_us = io_now_us;
}

void rubi_dict_io_reset(RubiDictIo *io)
{
    memset(&io->counts, 0, sizeof(io->counts));
}

int rubi_dict_io_open_files(const RubiDictIo *io)
{
    int n = 0;
    for (int i = 0; i < RUBI_DICT_IO_FILES; i++)
        n += io->files[i].fd >= 0;
    return n;
}

int rubi_dict_io_exists(const char *path)
{
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0)
        return 0;
    sceIoClose(fd);
    return 1;
}
