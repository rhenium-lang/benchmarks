// SPDX-License-Identifier: Apache-2.0 OR MIT
// Vertex byte-offset -> index normalization (12-byte packed float32[3] vertices).
#include <stddef.h>
#include <stdint.h>

#ifndef KERNEL_SYM_PREFIX
#define KERNEL_SYM_PREFIX c_clang_
#endif
#define KCAT2(a, b) a##b
#define KCAT(a, b) KCAT2(a, b)
#define KFN(name) KCAT(KERNEL_SYM_PREFIX, name)

// 1. Idiomatic C11 (size_t + restrict).
void KFN(vertex_div12_idiom)(
    const uint32_t *restrict offsets,
    uint32_t *restrict indices,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        indices[i] = offsets[i] / 12u;
    }
}

// 2. C11 with explicit unchecked __builtin_assume (Clang 21 still fails to emit udiv exact).
void KFN(vertex_div12_assume)(
    const uint32_t *restrict offsets,
    uint32_t *restrict indices,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        uint32_t x = offsets[i];
#if defined(__clang__)
        __builtin_assume(x % 12u == 0u);
#elif defined(__GNUC__)
        if (x % 12u != 0u) __builtin_unreachable();
#endif
        indices[i] = x / 12u;
    }
}

// 3. Hand-derived modular multiplicative inverse (unchecked; wrong if x % 12 != 0).
void KFN(vertex_div12_magic)(
    const uint32_t *restrict offsets,
    uint32_t *restrict indices,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        indices[i] = (offsets[i] >> 2) * 0xAAAAAAABu;
    }
}
