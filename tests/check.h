// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdio>

inline int failures = 0;

#define CHECK(x)                                                        \
    do {                                                                \
        if (!(x)) {                                                     \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x); \
            ++failures;                                                 \
        }                                                               \
    } while (false)
