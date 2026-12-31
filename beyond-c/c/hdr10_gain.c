// SPDX-License-Identifier: Apache-2.0 OR MIT
// 10-bit HDR sensor gain scaling: (a[i] * g[i] + 16) >> 5, a in 0..1023, g in 0..31.
#include <stddef.h>
#include <stdint.h>

#ifndef KERNEL_SYM_PREFIX
#define KERNEL_SYM_PREFIX c_clang_
#endif
#define KCAT2(a, b) a##b
#define KCAT(a, b) KCAT2(a, b)
#define KFN(name) KCAT(KERNEL_SYM_PREFIX, name)

// 1. Idiomatic C11 (size_t + restrict; widens to u32/i32).
void KFN(hdr10_gain_idiom)(
    const uint16_t *restrict a,
    const uint16_t *restrict g,
    uint16_t *restrict dst,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        dst[i] = (uint16_t)(((uint32_t)a[i] * (uint32_t)g[i] + 16u) >> 5);
    }
}

// 2. UB-free masked C11 (silently truncates out-of-range inputs; adds bitmasks).
void KFN(hdr10_gain_masked)(
    const uint16_t *restrict a,
    const uint16_t *restrict g,
    uint16_t *restrict dst,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        uint32_t av = a[i] & 1023u;
        uint32_t gv = g[i] & 31u;
        dst[i] = (uint16_t)((av * gv + 16u) >> 5);
    }
}

// 3. C11 with unchecked __builtin_assume (UB if violated).
void KFN(hdr10_gain_assume)(
    const uint16_t *restrict a,
    const uint16_t *restrict g,
    uint16_t *restrict dst,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        uint16_t av = a[i];
        uint16_t gv = g[i];
#if defined(__clang__)
        __builtin_assume(av <= 1023u);
        __builtin_assume(gv <= 31u);
#elif defined(__GNUC__)
        if (av > 1023u || gv > 31u) __builtin_unreachable();
#endif
        dst[i] = (uint16_t)(((uint32_t)av * (uint32_t)gv + 16u) >> 5);
    }
}

// 4. Truncating 16-bit C11 (UB-free unsigned 32-bit multiply+add truncated to uint16_t before >> 5;
// exact on valid inputs, wraps mod 65536 if unchecked input > domain).
void KFN(hdr10_gain_trunc16)(
    const uint16_t *restrict a,
    const uint16_t *restrict g,
    uint16_t *restrict dst,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        dst[i] = (uint16_t)((uint16_t)((uint32_t)a[i] * (uint32_t)g[i] + 16u) >> 5);
    }
}
