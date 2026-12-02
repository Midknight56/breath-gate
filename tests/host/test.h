#ifndef BG_TEST_H
#define BG_TEST_H

#include <stdio.h>

static unsigned bg_checks;
static unsigned bg_failures;

#define BG_CHECK(expr) do { \
    ++bg_checks; \
    if (!(expr)) { \
        ++bg_failures; \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
    } \
} while (0)

static int bg_test_result(void)
{
    printf("%u checks, %u failures\n", bg_checks, bg_failures);
    return bg_failures != 0;
}
#endif
