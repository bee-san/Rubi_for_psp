/* A small printf for the logs, with no libc: %s %c %d %u %x %X and %%, with an optional 0 flag and width
 * (%08x, %5u) and %.Ns for at most N bytes of a string. Always NUL-terminates when cap > 0; returns the length
 * written (without the NUL), truncated to cap - 1. */
#ifndef RUBI_FMT_H
#define RUBI_FMT_H
#include <stdarg.h>
int rubi_vfmt(char *out, int cap, const char *f, va_list ap);
int rubi_fmt(char *out, int cap, const char *f, ...) __attribute__((format(printf, 3, 4)));
#endif
