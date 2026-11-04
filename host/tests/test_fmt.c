#include <string.h>
#include "check.h"
#include <stdarg.h>
#include "rubi_fmt.h"

/* Through rubi_vfmt, so the compiler's format checks do not reject the deliberately odd formats below. */
static int f(char *out, int cap, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = rubi_vfmt(out, cap, fmt, ap);
    va_end(ap);
    return n;
}

int main(void)
{
    char b[64];
    CHECK(rubi_fmt(b, sizeof(b), "a%sb", "xyz") == 5 && !strcmp(b, "axyzb"));
    CHECK(f(b, sizeof(b), "%d %d %u", -42, 0, 4294967295u) > 0 && !strcmp(b, "-42 0 4294967295"));
    CHECK(f(b, sizeof(b), "%d", (int)0x80000000) > 0 && !strcmp(b, "-2147483648"));
    CHECK(f(b, sizeof(b), "%08x %X %x", 0x800200d2u, 0xABCu, 0u) > 0 && !strcmp(b, "800200d2 ABC 0"));
    CHECK(f(b, sizeof(b), "[%5u|%03u|%-]", 42u, 7u) > 0 && !strcmp(b, "[   42|007|%-]"));
    CHECK(f(b, sizeof(b), "%.3s|%s|%c|%%", "abcdef", (const char *)0, 'Z') > 0 && !strcmp(b, "abc|(null)|Z|%"));
    CHECK(f(b, sizeof(b), "%-05d", 3) >= 0);
    /* truncation always leaves a NUL */
    CHECK(f(b, 4, "%s", "abcdef") == 3 && !strcmp(b, "abc"));
    CHECK(f(b, 1, "%s", "abcdef") == 0 && b[0] == 0);
    CHECK(f(b, 0, "x") == 0);
    CHECK(f(b, sizeof(b), "end%") == 3 && !strcmp(b, "end"));
    DONE();
}
