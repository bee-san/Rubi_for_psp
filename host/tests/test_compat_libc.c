/* compat/libc_psp.c against the host's C library: every conversion and flag the PSP build may meet, at every buffer
 * size from 0 to past the output (the return value, the bytes written and the NUL); memchr, memset, memmove, strchr
 * and strrchr at every alignment, length and overlap, their return values included (PPSSPP's memset returns 0). */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "rubi_libc.h"

static int same(size_t size, const char *f, ...)
{
    char a[128], b[128];
    va_list ap, aq;
    int ra, rb;
    memset(a, 'x', sizeof(a));
    memset(b, 'x', sizeof(b));
    va_start(ap, f);
    va_copy(aq, ap);
    ra = vsnprintf(size ? a : NULL, size, f, ap);
    rb = rubi_vsnprintf(size ? b : NULL, size, f, aq);
    va_end(aq);
    va_end(ap);
    if (ra != rb || memcmp(a, b, sizeof(a))) {
        fprintf(stderr, "format \"%s\" size %zu: libc %d \"%.*s\", ours %d \"%.*s\"\n", f, size, ra,
                (int)(size ? size : 1), size ? a : "", rb, (int)(size ? size : 1), size ? b : "");
        return 0;
    }
    return 1;
}

int main(void)
{
    static const size_t sizes[] = {0, 1, 2, 3, 5, 8, 13, 21, 40, 127};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        size_t n = sizes[i];
        /* the formats Rubi's dictionary code uses (core/local_dict.c, client.c, entries.c, styled.c,
         * sentence_reading.c) */
        CHECK(same(n, "%s/%s", "ms0:/PSP/PLUGINS/rubi/dict", "plaintext.vjdict"));
        CHECK(same(n, " #%d", 1536));
        CHECK(same(n, "%s", " unranked"));
        CHECK(same(n, "L/R Dictionary %d of %d", 2, 8));
        CHECK(same(n, ". Game RAM unavailable (0x%08X)", 0x80020001u));
        CHECK(same(n, "%s failed: unexpected response (%d)", "Local dictionaries lookup", -113));
        CHECK(same(n, "%u B, %u ms", 4294967295u, 0u));
        /* and the rest of what it supports */
        CHECK(same(n, "[%5d|%-5d|%05d|%+d|% d|%.3d|%5.3d]", 42, 42, 42, 42, 42, 7, -7));
        CHECK(same(n, "[%x|%X|%#x|%#X|%08x|%o|%#o|%#o]", 0xbeefu, 0xbeefu, 0xbeefu, 0xbeefu, 0x1fu, 8u, 8u, 0u));
        CHECK(same(n, "[%lld|%llu|%llx]", -9223372036854775807LL - 1, 18446744073709551615ULL, 0x123456789abcdefULL));
        CHECK(same(n, "[%ld|%lu|%zu|%zd|%hd|%hhu|%jd]", -5L, 5UL, (size_t)77, (ssize_t)-77, (short)-3,
                   (unsigned char)255, (intmax_t)-12345678901LL));
        CHECK(same(n, "[%c|%5c|%-3c|%%|%.2s|%-6s|%6s|%*d|%-*d|%.*s]", 'A', 'B', 'C', "abc", "ab", "ab", 4, 9, 4, 9, 2,
                   "xyz"));
        CHECK(same(n, "[%d|%u|%x]", 0, 0u, 0u));
        CHECK(same(n, "[%.0d|%.0x|%#.0o]", 0, 0u, 0u));
        CHECK(same(n, "[%d|%d]", -2147483647 - 1, 2147483647));
        CHECK(same(n, "%s", "日本語のテキスト、そして「括弧」"));
    }
    {
        /* %.Ns of an array of exactly N bytes and no NUL (C99 allows it): no byte past it is read (ASan would see it:
         * the array is a heap block of exactly that size) */
        char *two = malloc(2), out[8];
        CHECK(two != NULL);
        if (two) {
            memcpy(two, "ab", 2);
            CHECK(rubi_snprintf(out, sizeof(out), "[%.2s]", two) == 4 && !strcmp(out, "[ab]"));
            CHECK(rubi_snprintf(out, sizeof(out), "[%.*s]", 1, two) == 3 && !strcmp(out, "[a]"));
            free(two);
        }
    }
    {
        char out[8];
        CHECK(rubi_snprintf(out, sizeof(out), "%s", "0123456789") == 10 && !strcmp(out, "0123456"));
        CHECK(rubi_snprintf(out, 0, "%d", 12345) == 5);
        const char *none = getenv("RUBI_TEST_UNSET_VARIABLE"); /* NULL at run time, unknown to the compiler */
        CHECK(!none && rubi_snprintf(out, sizeof(out), "%s", none) == 6 && !strcmp(out, "(null)"));
    }
    {
        static unsigned char a[96], b[96];
        int bad = 0;
        for (size_t off = 0; off < 8; off++)
            for (size_t n = 0; n < 40; n++) {
                for (size_t i = 0; i < sizeof(a); i++)
                    a[i] = b[i] = (unsigned char)(i * 7 + 1);
                if (rubi_memset(a + off, 0x5A + (int)n, n) != a + off) /* the first argument back */
                    bad++;
                memset(b + off, 0x5A + (int)n, n);
                bad += memcmp(a, b, sizeof(a)) != 0;
                /* every overlap, both ways */
                for (size_t to = 0; to < 16; to++) {
                    for (size_t i = 0; i < sizeof(a); i++)
                        a[i] = b[i] = (unsigned char)(i * 13 + 5);
                    if (rubi_memmove(a + to, a + off, n) != a + to)
                        bad++;
                    memmove(b + to, b + off, n);
                    bad += memcmp(a, b, sizeof(a)) != 0;
                }
            }
        CHECK(bad == 0);
    }
    {
        static const char *const texts[] = {"", "a", "abcabc", "日本語の日本", "x/y/z"};
        static const int chars[] = {0, 'a', 'c', 'z', '/', 0xE6, (int)(char)0x97};
        int bad = 0;
        for (unsigned t = 0; t < sizeof(texts) / sizeof(texts[0]); t++)
            for (unsigned k = 0; k < sizeof(chars) / sizeof(chars[0]); k++) {
                bad += rubi_strchr(texts[t], chars[k]) != strchr(texts[t], chars[k]);
                bad += rubi_strrchr(texts[t], chars[k]) != strrchr(texts[t], chars[k]);
            }
        CHECK(bad == 0);
    }
    {
        static const char s[] = "abc\0def";
        CHECK(rubi_memchr(s, 'c', 3) == s + 2);
        CHECK(rubi_memchr(s, 'c', 2) == NULL);
        CHECK(rubi_memchr(s, 0, sizeof(s)) == s + 3);
        CHECK(rubi_memchr(s, 'f', sizeof(s)) == s + 6);
        CHECK(rubi_memchr(s, 'a' + 256, 3) == s); /* compared as an unsigned char */
        CHECK(rubi_memchr(s, 'z', 0) == NULL);
    }
    DONE();
}
