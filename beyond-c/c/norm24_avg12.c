// SPDX-License-Identifier: Apache-2.0 OR MIT
// Architecture-dependent norm24 (u32->f32) and honest avg12 pavgw regression control.
#include <stddef.h>
#include <stdint.h>

#ifndef KERNEL_SYM_PREFIX
#define KERNEL_SYM_PREFIX c_clang_
#endif
#define KCAT2(a, b) a##b
#define KCAT(a, b) KCAT2(a, b)
#define KFN(name) KCAT(KERNEL_SYM_PREFIX, name)

// 1. Idiomatic C11 u32 -> f32 normalize.
void KFN(norm24_f32_idiom)(
    const uint32_t *restrict a,
    float *restrict dst,
    size_t n,
    float scale
) {
    for (size_t i = 0; i < n; ++i) {
        dst[i] = (float)a[i] * scale;
    }
}

// 2. Unchecked signed cast in C11 (exact only for a[i] < 2^31).
void KFN(norm24_f32_cast)(
    const uint32_t *restrict a,
    float *restrict dst,
    size_t n,
    float scale
) {
    for (size_t i = 0; i < n; ++i) {
        dst[i] = (float)(int32_t)a[i] * scale;
    }
}

// 3. Honest regression control: 12-bit average (a[i] + b[i] + 1) >> 1 (Clang emits pavgw/vpavgw).
void KFN(avg12_u16_idiom)(
    const uint16_t *restrict a,
    const uint16_t *restrict b,
    uint16_t *restrict dst,
    size_t n
) {
    for (size_t i = 0; i < n; ++i) {
        dst[i] = (uint16_t)(((uint32_t)a[i] + (uint32_t)b[i] + 1u) >> 1);
    }
}
