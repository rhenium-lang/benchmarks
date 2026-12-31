// SPDX-License-Identifier: Apache-2.0 OR MIT
// 4x4 pitched grayscale area downsampler (natural u32 API vs tuned size_t/row-ptr C).
#include <stddef.h>
#include <stdint.h>

#ifndef KERNEL_SYM_PREFIX
#define KERNEL_SYM_PREFIX c_clang_
#endif
#define KCAT2(a, b) a##b
#define KCAT(a, b) KCAT2(a, b)
#define KFN(name) KCAT(KERNEL_SYM_PREFIX, name)

// 1. Natural uint32_t pitched ROI API (WITH restrict).
void KFN(down4_u32_natural)(
    const uint8_t *restrict s,
    uint8_t *restrict d,
    uint32_t base,
    uint32_t pitch,
    uint32_t width
) {
    for (uint32_t x = 0; x < width; ++x) {
        uint32_t sum =
            (uint32_t)s[base + 4u * x] + (uint32_t)s[base + 4u * x + 1u] +
            (uint32_t)s[base + 4u * x + 2u] + (uint32_t)s[base + 4u * x + 3u] +
            (uint32_t)s[base + pitch + 4u * x] + (uint32_t)s[base + pitch + 4u * x + 1u] +
            (uint32_t)s[base + pitch + 4u * x + 2u] + (uint32_t)s[base + pitch + 4u * x + 3u] +
            (uint32_t)s[base + 2u * pitch + 4u * x] + (uint32_t)s[base + 2u * pitch + 4u * x + 1u] +
            (uint32_t)s[base + 2u * pitch + 4u * x + 2u] + (uint32_t)s[base + 2u * pitch + 4u * x + 3u] +
            (uint32_t)s[base + 3u * pitch + 4u * x] + (uint32_t)s[base + 3u * pitch + 4u * x + 1u] +
            (uint32_t)s[base + 3u * pitch + 4u * x + 2u] + (uint32_t)s[base + 3u * pitch + 4u * x + 3u];
        d[x] = (uint8_t)((sum + 8u) >> 4);
    }
}

// 2. Tuned C11: row pointers + size_t induction variable (recovers SSE2 SLP + drops scevcheck).
void KFN(down4_u32_tuned)(
    const uint8_t *restrict s,
    uint8_t *restrict d,
    uint32_t base,
    uint32_t pitch,
    uint32_t width
) {
    const uint8_t *restrict r0 = s + (size_t)base;
    const uint8_t *restrict r1 = r0 + (size_t)pitch;
    const uint8_t *restrict r2 = r1 + (size_t)pitch;
    const uint8_t *restrict r3 = r2 + (size_t)pitch;
    const size_t n = (size_t)width;
    for (size_t x = 0; x < n; ++x) {
        size_t j = 4u * x;
        uint32_t sum =
            (uint32_t)r0[j] + (uint32_t)r0[j + 1u] + (uint32_t)r0[j + 2u] + (uint32_t)r0[j + 3u] +
            (uint32_t)r1[j] + (uint32_t)r1[j + 1u] + (uint32_t)r1[j + 2u] + (uint32_t)r1[j + 3u] +
            (uint32_t)r2[j] + (uint32_t)r2[j + 1u] + (uint32_t)r2[j + 2u] + (uint32_t)r2[j + 3u] +
            (uint32_t)r3[j] + (uint32_t)r3[j + 1u] + (uint32_t)r3[j + 2u] + (uint32_t)r3[j + 3u];
        d[x] = (uint8_t)((sum + 8u) >> 4);
    }
}
