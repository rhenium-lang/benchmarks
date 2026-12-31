// SPDX-License-Identifier: Apache-2.0 OR MIT
// Separate-TU frame driver calling 8x8 block filter across TU boundary (-fno-lto).
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef KERNEL_SYM_PREFIX
#define KERNEL_SYM_PREFIX c_clang_
#endif
#define KCAT2(a, b) a##b
#define KCAT(a, b) KCAT2(a, b)
#define KFN(name) KCAT(KERNEL_SYM_PREFIX, name)

extern bool KFN(x8_block_avg_checked)(
    uint8_t *restrict dst,
    size_t dst_cap,
    size_t dst_stride,
    const uint8_t *restrict a,
    size_t a_cap,
    size_t a_stride,
    const uint8_t *restrict b,
    size_t b_cap,
    size_t b_stride
);

extern bool KFN(x8_block_avg_checked_unrolled)(
    uint8_t *restrict dst,
    size_t dst_cap,
    size_t dst_stride,
    const uint8_t *restrict a,
    size_t a_cap,
    size_t a_stride,
    const uint8_t *restrict b,
    size_t b_cap,
    size_t b_stride
);

extern void KFN(x8_block_avg_unchecked)(
    uint8_t *restrict dst,
    size_t dst_stride,
    const uint8_t *restrict a,
    size_t a_stride,
    const uint8_t *restrict b,
    size_t b_stride
);

static inline bool x8_block_avg_inline_checked(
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

bool KFN(x8_frame_checked_unrolled)(
    uint8_t *restrict dst,
    size_t dst_len,
    const uint8_t *restrict a,
    size_t a_len,
    const uint8_t *restrict b,
    size_t b_len,
    size_t bx_count,
    size_t by_count,
    size_t stride
) {
    if (!dst || !a || !b || bx_count == 0 || by_count == 0) {
        return false;
    }
    if (bx_count > 4096u || by_count > 4096u || stride > 65536u || stride < bx_count * 8u) {
        return false;
    }
    const size_t needed = by_count * 8u * stride;
    if (dst_len < needed || a_len < needed || b_len < needed) {
        return false;
    }
    for (size_t by = 0; by < by_count; ++by) {
        const size_t row_off = by * 8u * stride;
        for (size_t bx = 0; bx < bx_count; ++bx) {
            const size_t off = row_off + bx * 8u;
            if (!KFN(x8_block_avg_checked_unrolled)(
                    dst + off, dst_len - off, stride,
                    a + off, a_len - off, stride,
                    b + off, b_len - off, stride)) {
                return false;
            }
        }
    }
    return true;
}

bool KFN(x8_frame_inline_checked)(
    uint8_t *restrict dst,
    size_t dst_len,
    const uint8_t *restrict a,
    size_t a_len,
    const uint8_t *restrict b,
    size_t b_len,
    size_t bx_count,
    size_t by_count,
    size_t stride
) {
    if (!dst || !a || !b || bx_count == 0 || by_count == 0) {
        return false;
    }
    if (bx_count > 4096u || by_count > 4096u || stride > 65536u || stride < bx_count * 8u) {
        return false;
    }
    const size_t needed = by_count * 8u * stride;
    if (dst_len < needed || a_len < needed || b_len < needed) {
        return false;
    }
    for (size_t by = 0; by < by_count; ++by) {
        const size_t row_off = by * 8u * stride;
        for (size_t bx = 0; bx < bx_count; ++bx) {
            const size_t off = row_off + bx * 8u;
            if (!x8_block_avg_inline_checked(
                    dst + off, dst_len - off, stride,
                    a + off, a_len - off, stride,
                    b + off, b_len - off, stride)) {
                return false;
            }
        }
    }
    return true;
}

bool KFN(x8_frame_checked)(
    uint8_t *restrict dst,
    size_t dst_len,
    const uint8_t *restrict a,
    size_t a_len,
    const uint8_t *restrict b,
    size_t b_len,
    size_t bx_count,
    size_t by_count,
    size_t stride
) {
    if (!dst || !a || !b || bx_count == 0 || by_count == 0) {
        return false;
    }
    if (bx_count > 4096u || by_count > 4096u || stride > 65536u || stride < bx_count * 8u) {
        return false;
    }
    const size_t needed = by_count * 8u * stride;
    if (dst_len < needed || a_len < needed || b_len < needed) {
        return false;
    }
    for (size_t by = 0; by < by_count; ++by) {
        const size_t row_off = by * 8u * stride;
        for (size_t bx = 0; bx < bx_count; ++bx) {
            const size_t off = row_off + bx * 8u;
            if (!KFN(x8_block_avg_checked)(
                    dst + off, dst_len - off, stride,
                    a + off, a_len - off, stride,
                    b + off, b_len - off, stride)) {
                return false;
            }
        }
    }
    return true;
}

bool KFN(x8_frame_unchecked)(
    uint8_t *restrict dst,
    size_t dst_len,
    const uint8_t *restrict a,
    size_t a_len,
    const uint8_t *restrict b,
    size_t b_len,
    size_t bx_count,
    size_t by_count,
    size_t stride
) {
    if (!dst || !a || !b || bx_count == 0 || by_count == 0) {
        return false;
    }
    if (bx_count > 4096u || by_count > 4096u || stride > 65536u || stride < bx_count * 8u) {
        return false;
    }
    const size_t needed = by_count * 8u * stride;
    if (dst_len < needed || a_len < needed || b_len < needed) {
        return false;
    }
    for (size_t by = 0; by < by_count; ++by) {
        const size_t row_off = by * 8u * stride;
        for (size_t bx = 0; bx < bx_count; ++bx) {
            const size_t off = row_off + bx * 8u;
            KFN(x8_block_avg_unchecked)(dst + off, stride, a + off, stride, b + off, stride);
        }
    }
    return true;
}
