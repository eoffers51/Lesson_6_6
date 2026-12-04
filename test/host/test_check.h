/*
 * A tiny test helper for the host tests: no framework, just a failure counter.
 * CHECK keeps going after a failure, so one run shows every broken case.
 */
#pragma once

#include <stdio.h>

static int g_failures = 0;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                     \
            g_failures++;                                                                                              \
        }                                                                                                              \
    } while (0)

// Prints the summary and gives the process exit code (0 = all passed).
static int test_summary(const char *suite)
{
    printf("%s: %s\n", suite, g_failures == 0 ? "all tests passed" : "FAILED");
    return g_failures == 0 ? 0 : 1;
}
