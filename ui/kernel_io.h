/* The kernel's file and clock calls ui/dict_io.c makes: pspsdk's on the PSP (IoFileMgrForKernel, ThreadManForKernel,
 * through libpspkernel's stubs); on the host the same declarations, which host/tests/fake_sceio.c implements over
 * POSIX files with fault injection, so the host tests run ui/dict_io.c itself. */
#ifndef RUBI_UI_KERNEL_IO_H
#define RUBI_UI_KERNEL_IO_H
#ifdef __psp__
#include <pspiofilemgr.h>
#include <pspthreadman.h>
#else
#include <stdint.h>
typedef int SceUID;
typedef unsigned int SceSize;
typedef int SceMode;
typedef int64_t SceOff;
typedef int64_t SceInt64;
#define PSP_O_RDONLY 0x0001
#define PSP_SEEK_SET 0
#define PSP_SEEK_CUR 1
#define PSP_SEEK_END 2
SceUID sceIoOpen(const char *file, int flags, SceMode mode);
int sceIoClose(SceUID fd);
int sceIoRead(SceUID fd, void *data, SceSize size);
SceOff sceIoLseek(SceUID fd, SceOff offset, int whence);
SceInt64 sceKernelGetSystemTimeWide(void);
#endif
#endif
