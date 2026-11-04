/* compat/libc_psp.c: C99 snprintf and vsnprintf, memchr, memset, memmove, strchr and strrchr without a C library, for
 * Rubi for Vita's core in the PSP's kernel modules (on the PSP they are also defined under their C names; on the host
 * only these names exist, for host/tests/test_compat_libc.c). */
#ifndef RUBI_LIBC_H
#define RUBI_LIBC_H
#include <stdarg.h>
#include <stddef.h>
int rubi_vsnprintf(char *out, size_t size, const char *f, va_list ap);
void *rubi_memchr(const void *s, int c, size_t n);
void *rubi_memset(void *s, int c, size_t n);
void *rubi_memmove(void *dst, const void *src, size_t n);
char *rubi_strchr(const char *s, int c);
char *rubi_strrchr(const char *s, int c);
int rubi_snprintf(char *out, size_t size, const char *f, ...) __attribute__((format(printf, 3, 4)));
#endif
