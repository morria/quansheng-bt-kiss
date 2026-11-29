/* SPDX-License-Identifier: GPL-3.0-or-later
 * Minimal test macros: no dependency, one binary per suite. */
#ifndef T_H
#define T_H
#include <stdio.h>
#include <string.h>

static int t_checks, t_fails;
static const char *t_name = "";

#define CHECK(cond)                                                         \
    do {                                                                    \
        t_checks++;                                                         \
        if (!(cond)) {                                                      \
            t_fails++;                                                      \
            printf("  FAIL %s:%d [%s] %s\n", __FILE__, __LINE__, t_name,    \
                   #cond);                                                  \
        }                                                                   \
    } while (0)
#define CHECK_EQ(a, b)                                                      \
    do {                                                                    \
        long long _a = (long long)(a), _b = (long long)(b);                 \
        t_checks++;                                                         \
        if (_a != _b) {                                                     \
            t_fails++;                                                      \
            printf("  FAIL %s:%d [%s] %s == %s (%lld vs %lld)\n", __FILE__, \
                   __LINE__, t_name, #a, #b, _a, _b);                       \
        }                                                                   \
    } while (0)
#define CHECK_MEM(a, b, n) CHECK(memcmp((a), (b), (n)) == 0)
#define RUN(fn)                                                             \
    do {                                                                    \
        t_name = #fn;                                                       \
        fn();                                                               \
    } while (0)
#define T_DONE(suite)                                                       \
    do {                                                                    \
        printf("%s: %d checks, %d failed\n", suite, t_checks, t_fails);     \
        return t_fails ? 1 : 0;                                             \
    } while (0)
#endif
