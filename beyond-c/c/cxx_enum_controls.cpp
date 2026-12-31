// SPDX-License-Identifier: Apache-2.0 OR MIT
// C++20 -fstrict-enums -fshort-enums controls on LLVM 21.1.3.
// Unfixed enums (`enum E { MIN = 0, MAX = 2^n - 1 }`) legally carry !range under [dcl.enum]/8
// (unchecked UB on out-of-range values, power-of-two upper bounds only; fixed underlying type
// `enum E : uint16_t` does NOT carry !range).
// Enum arrays are allocated and populated as genuine C++ enum objects (conforming to [basic.lval],
// with zero pointer-type punning across C/C++ boundaries).
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

enum AgeUnfixed { AGE_U_MIN = 0, AGE_U_MAX = 4095 };
static_assert(sizeof(AgeUnfixed) == 2, "AgeUnfixed must match uint16_t layout under -fshort-enums");

enum AgeFixed : uint16_t { AGE_F_MIN = 0, AGE_F_MAX = 4095 };
static_assert(sizeof(AgeFixed) == 2);

enum Sample24Unfixed { S24_MIN = 0, S24_MAX = 16777215 };
static_assert(sizeof(Sample24Unfixed) == 4);

extern "C" {

void *cxx_age_unfixed_create(const uint16_t *src, size_t n) {
    void *mem = nullptr;
    if (posix_memalign(&mem, 64, (n ? n : 1) * sizeof(AgeUnfixed)) != 0 || !mem) return nullptr;
    AgeUnfixed *arr = new (mem) AgeUnfixed[n ? n : 1];
    for (size_t i = 0; i < n; ++i) arr[i] = static_cast<AgeUnfixed>(src[i]);
    return arr;
}

void cxx_age_unfixed_destroy(void *p) { free(p); }

void *cxx_age_fixed_create(const uint16_t *src, size_t n) {
    void *mem = nullptr;
    if (posix_memalign(&mem, 64, (n ? n : 1) * sizeof(AgeFixed)) != 0 || !mem) return nullptr;
    AgeFixed *arr = new (mem) AgeFixed[n ? n : 1];
    for (size_t i = 0; i < n; ++i) arr[i] = static_cast<AgeFixed>(src[i]);
    return arr;
}

void cxx_age_fixed_destroy(void *p) { free(p); }

void *cxx_s24_unfixed_create(const uint32_t *src, size_t n) {
    void *mem = nullptr;
    if (posix_memalign(&mem, 64, (n ? n : 1) * sizeof(Sample24Unfixed)) != 0 || !mem) return nullptr;
    Sample24Unfixed *arr = new (mem) Sample24Unfixed[n ? n : 1];
    for (size_t i = 0; i < n; ++i) arr[i] = static_cast<Sample24Unfixed>(src[i]);
    return arr;
}

void cxx_s24_unfixed_destroy(void *p) { free(p); }

void cxx_weekly_hist_unfixed_enum(
    const void *age_obj,
    uint32_t *__restrict hist,
    size_t n
) {
    const AgeUnfixed *__restrict age = static_cast<const AgeUnfixed *>(age_obj);
    for (size_t i = 0; i < n; ++i) {
        ++hist[static_cast<uint16_t>(age[i]) / 7u];
    }
}

void cxx_weekly_hist_fixed_enum(
    const void *age_obj,
    uint32_t *__restrict hist,
    size_t n
) {
    const AgeFixed *__restrict age = static_cast<const AgeFixed *>(age_obj);
    for (size_t i = 0; i < n; ++i) {
        ++hist[static_cast<uint16_t>(age[i]) / 7u];
    }
}

void cxx_norm24_f32_unfixed_enum(
    const void *a_obj,
    float *__restrict dst,
    size_t n,
    float scale
) {
    const Sample24Unfixed *__restrict a = static_cast<const Sample24Unfixed *>(a_obj);
    for (size_t i = 0; i < n; ++i) {
        dst[i] = static_cast<float>(static_cast<uint32_t>(a[i])) * scale;
    }
}

}  // extern "C"
