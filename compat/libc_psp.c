/* C library functions for Rubi for Vita's core in the PSP's kernel modules (compat/, ADR-0006), where the kernel's
 * SysclibForKernel lacks them or PPSSPP 1.20.4 emulates them wrongly, so that the emulator runs what the PSP runs:
 *   - snprintf and vsnprintf (below);
 *   - memchr: PPSSPP's SysclibForKernel has none [cited: PPSSPP Core/HLE/sceKernelInterrupt.cpp:999-1018];
 *   - memset and memmove: PPSSPP's return 0, not their first argument [cited: same, :893-899, :924-932], and GCC
 *     uses the return value (core/arena.c vjo_arena_zalloc returns memset's: NULL under PPSSPP);
 *   - strchr and strrchr: PPSSPP's search for the string itself from the character's value as an offset
 *     (str.find(str, c)) [cited: same, :971-993].
 * The other ones the dictionary module imports (memcpy, memcmp, strlen, strcmp, strstr, strcpy) are the kernel's, which
 * PPSSPP emulates as the C library does [cited: same, :669-722, :901-922].
 *
 * These are written so that GCC does not turn their loops into calls of themselves (NO_LOOP_TO_CALL).
 *
 * snprintf and vsnprintf: Rubi's core/port.h
 * maps vjo_snprintf and vjo_vsnprintf to the C library's on every platform but the Vita, and the PSP's kernel modules
 * link no C library (USE_KERNEL_LIBS): the kernel's SysclibForKernel exports an snprintf but no vsnprintf, and the
 * firmware's snprintf is not documented. PPSSPP 1.20.4's truncates at the size and returns the whole length
 * [cited: same, :864-869], but writes the whole result when the size is 0 (its check is `limit != 0 && ...`, :867),
 * ignores %s's width and precision (it appends the whole string, :769-794), has no `*` (its switch has no case for it,
 * :762-860), and returns 0 when the destination cannot hold the result (:875-878) or a string is not valid
 * (:726-729, :790-793). This one has
 * C99's semantics (the return value is the length the whole output needs; at most size - 1 bytes and a NUL are
 * written), so the core's truncation checks (local_dict.c open_file: n >= sizeof(path)) mean the same as on the host,
 * where the C library's are used and host/tests/test_compat_libc.c compares this one with them.
 *
 * Conversions: d i u o x X c s p %; flags - + space # 0; width and precision (also *); lengths hh h l ll z t j.
 * No floating point (the kernel modules have none to print). No allocation, no static state. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include "rubi_libc.h"

typedef struct {
    char *out;
    size_t cap; /* bytes that may hold text: size - 1 */
    size_t n;   /* the length so far, also past cap */
} Out;

static void put(Out *o, char c)
{
    if (o->n < o->cap)
        o->out[o->n] = c;
    o->n++;
}

static void pad(Out *o, char c, int count)
{
    for (; count > 0; count--)
        put(o, c);
}

/* v in base 8, 10 or 16 into buf (backwards from its end) with 32-bit arithmetic only: the PSP's kernel modules link
 * no libgcc for 64-bit division. Returns the digits' start. */
static char *digits(uint64_t v, unsigned base, int upper, char *end)
{
    const char *set = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char *p = end;
    /* (constant shifts only: a 64-bit shift by a variable is a libgcc call, __lshrdi3) */
    if (base == 16) {
        do {
            *--p = set[v & 15u];
            v >>= 4;
        } while (v);
        return p;
    }
    if (base == 8) {
        do {
            *--p = set[v & 7u];
            v >>= 3;
        } while (v);
        return p;
    }
    do { /* divide by 10 sixteen bits at a time: each step's dividend is below 10 << 16 */
        uint32_t chunk[4] = {(uint32_t)(v >> 48) & 0xFFFFu, (uint32_t)(v >> 32) & 0xFFFFu,
                             (uint32_t)(v >> 16) & 0xFFFFu, (uint32_t)v & 0xFFFFu};
        uint32_t r = 0;
        uint64_t q = 0;
        for (int i = 0; i < 4; i++) {
            uint32_t cur = r << 16 | chunk[i];
            q = q << 16 | cur / 10u;
            r = cur % 10u;
        }
        *--p = set[r];
        v = q;
    } while (v);
    return p;
}

int rubi_vsnprintf(char *out, size_t size, const char *f, va_list ap)
{
    Out o;
    o.out = out;
    o.cap = size ? size - 1 : 0;
    o.n = 0;
    while (*f) {
        int left = 0, plus = 0, space = 0, alt = 0, zero = 0, width = 0, prec = -1, len = 0;
        char buf[24], *p, *end = buf + sizeof(buf), sign = 0;
        const char *s;
        size_t sl;
        if (*f != '%') {
            put(&o, *f++);
            continue;
        }
        f++;
        for (;; f++) {
            if (*f == '-') left = 1;
            else if (*f == '+') plus = 1;
            else if (*f == ' ') space = 1;
            else if (*f == '#') alt = 1;
            else if (*f == '0') zero = 1;
            else break;
        }
        if (*f == '*') {
            width = va_arg(ap, int);
            if (width < 0) {
                left = 1;
                width = width == INT32_MIN ? 0 : -width;
            }
            f++;
        } else {
            while (*f >= '0' && *f <= '9')
                width = width * 10 + (*f++ - '0');
        }
        if (*f == '.') {
            f++;
            prec = 0;
            if (*f == '*') {
                prec = va_arg(ap, int);
                if (prec < 0)
                    prec = -1;
                f++;
            } else {
                while (*f >= '0' && *f <= '9')
                    prec = prec * 10 + (*f++ - '0');
            }
        }
        /* length: 1 h, 2 hh, 3 l, 4 ll, 5 z/t, 6 j */
        if (*f == 'h') {
            len = 1;
            if (*++f == 'h') {
                len = 2;
                f++;
            }
        } else if (*f == 'l') {
            len = 3;
            if (*++f == 'l') {
                len = 4;
                f++;
            }
        } else if (*f == 'z' || *f == 't') {
            len = 5;
            f++;
        } else if (*f == 'j') {
            len = 6;
            f++;
        }
        switch (*f) {
        case 'd':
        case 'i': {
            int64_t v;
            uint64_t m;
            switch (len) {
            case 1: v = (short)va_arg(ap, int); break;
            case 2: v = (signed char)va_arg(ap, int); break;
            case 3: v = va_arg(ap, long); break;
            case 4: v = va_arg(ap, long long); break;
            case 5: v = (int64_t)va_arg(ap, ptrdiff_t); break;
            case 6: v = va_arg(ap, intmax_t); break;
            default: v = va_arg(ap, int); break;
            }
            m = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
            sign = v < 0 ? '-' : plus ? '+' : space ? ' ' : 0;
            p = prec == 0 && m == 0 ? end : digits(m, 10, 0, end);
            goto number;
        }
        case 'u':
        case 'o':
        case 'x':
        case 'X': {
            uint64_t v;
            unsigned base = *f == 'u' ? 10u : *f == 'o' ? 8u : 16u;
            switch (len) {
            case 1: v = (unsigned short)va_arg(ap, unsigned); break;
            case 2: v = (unsigned char)va_arg(ap, unsigned); break;
            case 3: v = va_arg(ap, unsigned long); break;
            case 4: v = va_arg(ap, unsigned long long); break;
            case 5: v = va_arg(ap, size_t); break;
            case 6: v = va_arg(ap, uintmax_t); break;
            default: v = va_arg(ap, unsigned); break;
            }
            p = prec == 0 && v == 0 ? end : digits(v, base, *f == 'X', end);
            if (alt && base == 8 && (p == end || *p != '0'))
                *--p = '0';
            if (alt && base == 16 && v) {
                /* "0x" goes before the zeros of the precision and the width: kept as a two-character sign */
                sign = 'x';
            }
            goto number;
        }
        case 'p': {
            uintptr_t v = (uintptr_t)va_arg(ap, void *);
            p = digits(v, 16, 0, end);
            sign = 'x';
            alt = 1;
            goto number;
        }
        number: {
            int nd = (int)(end - p), zeros = prec > nd ? prec - nd : 0;
            int signs = sign == 'x' ? 2 : sign ? 1 : 0, total = signs + zeros + nd;
            if (zero && !left && prec < 0 && width > total) {
                zeros += width - total;
                total = width;
            }
            if (!left)
                pad(&o, ' ', width - total);
            if (sign == 'x') {
                put(&o, '0');
                put(&o, *f == 'X' ? 'X' : 'x');
            } else if (sign) {
                put(&o, sign);
            }
            pad(&o, '0', zeros);
            for (; p < end; p++)
                put(&o, *p);
            if (left)
                pad(&o, ' ', width - total);
            break;
        }
        case 'c':
            buf[0] = (char)va_arg(ap, int);
            s = buf;
            sl = 1;
            goto text;
        case 's':
            s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            /* the precision first: a string of exactly that many bytes needs no NUL (C99 7.19.6.1) */
            for (sl = 0; (prec < 0 || sl < (size_t)prec) && s[sl]; sl++) {
            }
        text:
            if (!left)
                pad(&o, ' ', width - (int)sl);
            for (size_t i = 0; i < sl; i++)
                put(&o, s[i]);
            if (left)
                pad(&o, ' ', width - (int)sl);
            break;
        case '%':
            put(&o, '%');
            break;
        case 0: /* a format ending in '%': print it as it is */
            put(&o, '%');
            f--;
            break;
        default: /* an unknown conversion: as it is */
            put(&o, '%');
            put(&o, *f);
            break;
        }
        f++;
    }
    if (size)
        out[o.n < o.cap ? o.n : o.cap] = 0;
    return o.n > (size_t)INT32_MAX ? -1 : (int)o.n;
}

#if defined(__GNUC__) && !defined(__clang__)
#define NO_LOOP_TO_CALL __attribute__((optimize("no-tree-loop-distribute-patterns")))
#else
#define NO_LOOP_TO_CALL
#endif

NO_LOOP_TO_CALL void *rubi_memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    for (; n; n--, p++)
        if (*p == (unsigned char)c)
            return (void *)p;
    return NULL;
}

/* 32-bit stores between the unaligned ends (the lookups clear their 21 KiB workspace each time: core/local_dict.c) */
NO_LOOP_TO_CALL void *rubi_memset(void *s, int c, size_t n)
{
    unsigned char *p = (unsigned char *)s, b = (unsigned char)c;
    uint32_t w = (uint32_t)b * 0x01010101u;
    while (n && ((uintptr_t)p & 3u)) {
        *p++ = b;
        n--;
    }
    for (; n >= 4; n -= 4, p += 4)
        *(uint32_t *)(void *)p = w;
    while (n--)
        *p++ = b;
    return s;
}

NO_LOOP_TO_CALL void *rubi_memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    if (d == s || !n)
        return dst;
    if (d < s || d >= s + n) {
        if (!(((uintptr_t)d | (uintptr_t)s) & 3u))
            for (; n >= 4; n -= 4, d += 4, s += 4)
                *(uint32_t *)(void *)d = *(const uint32_t *)(const void *)s;
        while (n--)
            *d++ = *s++;
    } else {
        d += n;
        s += n;
        while (n--)
            *--d = *--s;
    }
    return dst;
}

NO_LOOP_TO_CALL char *rubi_strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)s;
        if (!*s)
            return NULL;
    }
}

NO_LOOP_TO_CALL char *rubi_strrchr(const char *s, int c)
{
    const char *last = NULL;
    for (;; s++) {
        if (*s == (char)c)
            last = s;
        if (!*s)
            return (char *)last;
    }
}

int rubi_snprintf(char *out, size_t size, const char *f, ...)
{
    va_list ap;
    int n;
    va_start(ap, f);
    n = rubi_vsnprintf(out, size, f, ap);
    va_end(ap);
    return n;
}

#ifdef __psp__
/* The names Rubi's core calls (core/port.h, through <stdio.h>'s and <string.h>'s declarations). */
#include <stdio.h>
#include <string.h>
void *memchr(const void *s, int c, size_t n) { return rubi_memchr(s, c, n); }
void *memset(void *s, int c, size_t n) { return rubi_memset(s, c, n); }
void *memmove(void *dst, const void *src, size_t n) { return rubi_memmove(dst, src, n); }
char *strchr(const char *s, int c) { return rubi_strchr(s, c); }
char *strrchr(const char *s, int c) { return rubi_strrchr(s, c); }
int vsnprintf(char *out, size_t size, const char *f, va_list ap) { return rubi_vsnprintf(out, size, f, ap); }
int snprintf(char *out, size_t size, const char *f, ...)
{
    va_list ap;
    int n;
    va_start(ap, f);
    n = rubi_vsnprintf(out, size, f, ap);
    va_end(ap);
    return n;
}
#endif
