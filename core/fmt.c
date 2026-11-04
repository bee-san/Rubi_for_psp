#include "../include/rubi_fmt.h"
#include <stdint.h>

typedef struct {
    char *out;
    int cap;
    int n;
} Sink;

static void put(Sink *s, char c)
{
    if (s->n < s->cap - 1)
        s->out[s->n++] = c;
}

static void put_num(Sink *s, uint32_t v, int base, int upper, int width, int zero, int neg)
{
    char t[12];
    int k = 0, len;
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do {
        t[k++] = digits[v % (uint32_t)base];
        v /= (uint32_t)base;
    } while (v && k < (int)sizeof(t));
    len = k + (neg ? 1 : 0);
    if (neg && zero)
        put(s, '-');
    for (; width > len; width--)
        put(s, zero ? '0' : ' ');
    if (neg && !zero)
        put(s, '-');
    while (k)
        put(s, t[--k]);
}

int rubi_vfmt(char *out, int cap, const char *f, va_list ap)
{
    Sink s;
    s.out = out;
    s.cap = cap;
    s.n = 0;
    if (!out || cap <= 0)
        return 0;
    while (f && *f) {
        int width = 0, zero = 0, prec = -1;
        if (*f != '%') {
            put(&s, *f++);
            continue;
        }
        f++;
        if (*f == '0') {
            zero = 1;
            f++;
        }
        while (*f >= '0' && *f <= '9')
            width = width * 10 + (*f++ - '0');
        if (*f == '.') {
            prec = 0;
            f++;
            while (*f >= '0' && *f <= '9')
                prec = prec * 10 + (*f++ - '0');
        }
        switch (*f) {
        case 's': {
            const char *a = va_arg(ap, const char *);
            int i;
            if (!a)
                a = "(null)";
            for (i = 0; a[i] && (prec < 0 || i < prec); i++)
                put(&s, a[i]);
            break;
        }
        case 'c': put(&s, (char)va_arg(ap, int)); break;
        case 'd': {
            int v = va_arg(ap, int);
            uint32_t m = v < 0 ? (uint32_t)0 - (uint32_t)v : (uint32_t)v;
            put_num(&s, m, 10, 0, width, zero, v < 0);
            break;
        }
        case 'u': put_num(&s, va_arg(ap, unsigned), 10, 0, width, zero, 0); break;
        case 'x': put_num(&s, va_arg(ap, unsigned), 16, 0, width, zero, 0); break;
        case 'X': put_num(&s, va_arg(ap, unsigned), 16, 1, width, zero, 0); break;
        case '%': put(&s, '%'); break;
        case 0: f--; break;
        default: put(&s, '%'); put(&s, *f); break;
        }
        f++;
    }
    s.out[s.n] = 0;
    return s.n;
}

int rubi_fmt(char *out, int cap, const char *f, ...)
{
    va_list ap;
    int n;
    va_start(ap, f);
    n = rubi_vfmt(out, cap, f, ap);
    va_end(ap);
    return n;
}
