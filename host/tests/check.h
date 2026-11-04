/* A tiny test harness: CHECK(cond) counts and reports failures; DONE() exits non-zero if any. */
#ifndef RUBI_CHECK_H
#define RUBI_CHECK_H
#include <stdio.h>
static int check_failures, check_count;
#define CHECK(c) do { check_count++; if (!(c)) { check_failures++; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); } } while (0)
#define DONE() do { printf("%d checks, %d failed\n", check_count, check_failures); return check_failures ? 1 : 0; } while (0)
#endif
