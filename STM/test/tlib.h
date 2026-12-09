/* tlib.h - minimal unit test helpers (no dependencies). */
#ifndef TLIB_H
#define TLIB_H
#include <stdio.h>
#include <string.h>

extern int tlib_fail, tlib_checks;

#define CHECK(cond) do { tlib_checks++; if (!(cond)) { tlib_fail++; \
    printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); tlib_checks++; \
    if (_a != _b) { tlib_fail++; printf("  FAIL %s:%d: %s == %s (%lld != %lld)\n", \
    __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)
#define CHECK_STR(a, b) do { tlib_checks++; if (strcmp((a), (b)) != 0) { tlib_fail++; \
    printf("  FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)
#define CHECK_CONTAINS(hay, needle) do { tlib_checks++; if (!strstr((hay), (needle))) { \
    tlib_fail++; printf("  FAIL %s:%d: output lacks \"%s\"\n----\n%s\n----\n", \
    __FILE__, __LINE__, (needle), (hay)); } } while (0)
#define RUN(fn) do { printf("%s\n", #fn); fn(); } while (0)
#endif
