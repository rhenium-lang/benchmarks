// SPDX-License-Identifier: Apache-2.0 OR MIT
// RGB24 -> grayscale ROI (natural u32 step-3 loop vs tuned pixel-count loop).
#include <stddef.h>
#include <stdint.h>

#ifndef KERNEL_SYM_PREFIX
#define KERNEL_SYM_PREFIX c_clang_
#endif
#define KCAT2(a, b) a##b
#define KCAT(a, b) KCAT2(a, b)
#define KFN(name) KCAT(KERNEL_SYM_PREFIX, name)

// 1. Natural uint32_t byte-offset loop with step 3 (coprime to 2^32 -> uncountable in C11).
void KFN(rgb24_gray_natural)(
    const uint8_t *restrict s,
    uint8_t *restrict d,
    uint32_t base,
    uint32_t pixels
) {
    uint32_t end = base + 3u * pixels;
    uint32_t y = 0;
    for (uint32_t j = base; j < end; j += 3u) {
        uint32_t t = 77u * (uint32_t)s[j] + 150u * (uint32_t)s[j + 1u] +
                     29u * (uint32_t)s[j + 2u] + 128u;
        d[y++] = (uint8_t)(t >> 8);
    }
}

// 2. Tuned C11: loop over pixel count with pointer advance (vectorizes cleanly).
void KFN(rgb24_gray_tuned)(
    const uint8_t *restrict s,
    uint8_t *restrict d,
    uint32_t base,
    uint32_t pixels
) {
    const uint8_t *restrict p = s + (size_t)base;
    const size_t n = (size_t)pixels;
    for (size_t y = 0; y < n; ++y) {
        uint32_t t = 77u * (uint32_t)p[0] + 150u * (uint32_t)p[1] +
                     29u * (uint32_t)p[2] + 128u;
        d[y] = (uint8_t)(t >> 8);
        p += 3;
    }
}
