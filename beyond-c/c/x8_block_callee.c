// SPDX-License-Identifier: Apache-2.0 OR MIT
// Separate-TU callee for 8x8 block average/filter (compiled with -fno-lto).
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef KERNEL_SYM_PREFIX
#define KERNEL_SYM_PREFIX c_clang_
#endif
#define KCAT2(a, b) a##b
#define KCAT(a, b) KCAT2(a, b)
#define KFN(name) KCAT(KERNEL_SYM_PREFIX, name)

// Defensive C library boundary: validates pointers, strides, and capacities on every call.
bool KFN(x8_block_avg_checked)(
    uint8_t *restrict dst,
    size_t dst_cap,
    size_t dst_stride,
    const uint8_t *restrict a,
    size_t a_cap,
    size_t a_stride,
    const uint8_t *restrict b,
    size_t b_cap,
    size_t b_stride
) {
    if (!dst || !a || !b) {
        return false;
    }
    if (dst_stride < 8u || a_stride < 8u || b_stride < 8u) {
        return false;
    }
    if (dst_stride > (SIZE_MAX - 8u) / 7u || a_stride > (SIZE_MAX - 8u) / 7u ||
        b_stride > (SIZE_MAX - 8u) / 7u) {
        return false;
    }
    if (dst_cap < 7u * dst_stride + 8u || a_cap < 7u * a_stride + 8u ||
        b_cap < 7u * b_stride + 8u) {
        return false;
    }
    for (size_t y = 0; y < 8u; ++y) {
        uint8_t *restrict dr = dst + y * dst_stride;
        const uint8_t *restrict ar = a + y * a_stride;
        const uint8_t *restrict br = b + y * b_stride;
        for (size_t x = 0; x < 8u; ++x) {
            dr[x] = (uint8_t)(((unsigned)ar[x] + (unsigned)br[x] + 1u) >> 1);
        }
    }
    return true;
}

// Defensive C library boundary with explicit 8-row unroll (matches Rhenium's 8-row structure).
bool KFN(x8_block_avg_checked_unrolled)(
    uint8_t *restrict dst,
    size_t dst_cap,
    size_t dst_stride,
    const uint8_t *restrict a,
    size_t a_cap,
    size_t a_stride,
    const uint8_t *restrict b,
    size_t b_cap,
    size_t b_stride
) {
    if (!dst || !a || !b) {
        return false;
    }
    if (dst_stride < 8u || a_stride < 8u || b_stride < 8u) {
        return false;
    }
    if (dst_stride > (SIZE_MAX - 8u) / 7u || a_stride > (SIZE_MAX - 8u) / 7u ||
        b_stride > (SIZE_MAX - 8u) / 7u) {
        return false;
    }
    if (dst_cap < 7u * dst_stride + 8u || a_cap < 7u * a_stride + 8u ||
        b_cap < 7u * b_stride + 8u) {
        return false;
    }
#define ROW8(Y) \
    do { \
        for (size_t x = 0; x < 8u; ++x) { \
            dst[(Y) * dst_stride + x] = \
                (uint8_t)(((unsigned)a[(Y) * a_stride + x] + (unsigned)b[(Y) * b_stride + x] + 1u) >> 1); \
        } \
    } while (0)
    ROW8(0u); ROW8(1u); ROW8(2u); ROW8(3u);
    ROW8(4u); ROW8(5u); ROW8(6u); ROW8(7u);
#undef ROW8
    return true;
}

// Unchecked C internal entry point: trusts caller blindly across TU boundary (zero enforcement).
void KFN(x8_block_avg_unchecked)(
    uint8_t *restrict dst,
    size_t dst_stride,
    const uint8_t *restrict a,
    size_t a_stride,
    const uint8_t *restrict b,
    size_t b_stride
) {
    for (size_t y = 0; y < 8u; ++y) {
        uint8_t *restrict dr = dst + y * dst_stride;
        const uint8_t *restrict ar = a + y * a_stride;
        const uint8_t *restrict br = b + y * b_stride;
        for (size_t x = 0; x < 8u; ++x) {
            dr[x] = (uint8_t)(((unsigned)ar[x] + (unsigned)br[x] + 1u) >> 1);
        }
    }
}
