// SPDX-License-Identifier: Apache-2.0 OR MIT
// Identical Clang A/A duplicate control kernels (compiled twice into separate TUs
// with identical flags to measure host noise floor and verify zero .text divergence).
#include <cstddef>
#include <cstdint>

extern "C" {

#define CAT2(a, b) a##b
#define CAT(a, b) CAT2(a, b)
#define SYM(name) CAT(AA_PREFIX, name)

uint64_t SYM(checksum_mix)(const uint8_t *data, size_t n) {
    uint64_t h0 = 0x9e3779b97f4a7c15ULL;
    uint64_t h1 = 0xbf58476d1ce4e5b9ULL;
    size_t i = 0;
    for (; i + 16 <= n; i += 16) {
        uint64_t w0 = 0, w1 = 0;
        __builtin_memcpy(&w0, data + i, 8);
        __builtin_memcpy(&w1, data + i + 8, 8);
        h0 = (h0 ^ w0) * 0x94d049bb133111ebULL;
        h1 = (h1 ^ w1) * 0xbf58476d1ce4e5b9ULL;
        h0 = (h0 << 27) | (h0 >> 37);
        h1 = (h1 << 31) | (h1 >> 33);
    }
    for (; i < n; i++) {
        h0 = (h0 ^ data[i]) * 0x100000001b3ULL;
    }
    return h0 ^ h1;
}

}  // extern "C"
