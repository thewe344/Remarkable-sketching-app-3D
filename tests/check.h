#pragma once
#include <cstdio>

inline int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

inline int testResult() {
    if (failures)
        std::printf("%d check(s) failed\n", failures);
    else
        std::puts("all tests passed");
    return failures ? 1 : 0;
}
