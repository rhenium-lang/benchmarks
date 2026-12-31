// SPDX-License-Identifier: Apache-2.0 OR MIT
// Weekly cohort histogram over bounded age data (0..4095 days -> 0..585 weeks).
#include <stddef.h>
#include <stdint.h>

#ifndef KERNEL_SYM_PREFIX
#define KERNEL_SYM_PREFIX c_clang_
#endif
#define KCAT2(a, b) a##b
#define KCAT(a, b) KCAT2(a, b)
#define KFN(name) KCAT(KERNEL_SYM_PREFIX, name)

// 1. Idiomatic C11 (size_t + restrict).
void KFN(weekly_hist_idiom)(
    const uint16_t *restrict age,
    uint32_t *restrict hist,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        ++hist[age[i] / 7u];
    }
}

// 2. C11 with unchecked __builtin_assume (Clang 21 still fails to narrow /7).
void KFN(weekly_hist_assume)(
    const uint16_t *restrict age,
    uint32_t *restrict hist,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        uint16_t a = age[i];
#if defined(__clang__)
        __builtin_assume(a <= 4095u);
#elif defined(__GNUC__)
        if (a > 4095u) __builtin_unreachable();
#endif
        ++hist[a / 7u];
    }
}

// 3. UB-free masked C11 (extra & 4095 mask).
void KFN(weekly_hist_masked)(
    const uint16_t *restrict age,
    uint32_t *restrict hist,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        ++hist[(age[i] & 4095u) / 7u];
    }
}

// 4. Hand-derived magic reciprocal for [0, 4095] (fails at 13110 without domain bound).
void KFN(weekly_hist_magic)(
    const uint16_t *restrict age,
    uint32_t *restrict hist,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        ++hist[((uint32_t)age[i] * 9363u) >> 16];
    }
}

// 5. Full-range exact UB-free magic reciprocal for ALL 65,536 uint16_t values (zero assumptions).
void KFN(weekly_hist_magic_full)(
    const uint16_t *restrict age,
    uint32_t *restrict hist,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        ++hist[((uint64_t)age[i] * 74899u) >> 19];
    }
}
