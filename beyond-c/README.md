# `beyond-c` — Proof-Driven Codegen Benchmarks (Rhenium vs. Clang `-O2`)

A paired benchmark suite measuring where Rhenium's compile-time proofs give LLVM optimization facts (`!range` on loads, `udiv exact`, `nuw` on proved non-wrapping `u32` arithmetic, and zero-check cross-module `.rhi` contracts) that straightforward `restrict`-annotated C11 cannot legally emit without unchecked UB, explicit masking, or API rewrites—and where tuned C/C++, different target ISAs, or raw-input validation scans narrow or eliminate those gains.

## Methodology & Fairness Controls

- **Identical LLVM Backend:** `Makefile` pins `RHENIUM_LLVM_LIBRARY` to the exact `libLLVM` shared library linked by `$(CLANG)`, and `audit_experiments.py` enforces identical SHA-256 hashes before timing. Reference numbers below were measured on `clang 21.1.3` and `rheniumc` sharing `/usr/lib64/libLLVM.so.21.1`.
- **Host & Target Levels:** One Intel Xeon Silver 4110 @ 2.10 GHz (Skylake-SP, Linux 6.18.1, `performance` governor), each run pinned to a single logical CPU across three x86 target levels: `-march=x86-64 -mtune=generic`, `-march=x86-64-v3 -mtune=generic`, and `-march=skylake-avx512 -mtune=skylake-avx512` (matched YMM vector width). AArch64 (`--target aarch64-linux-gnu`) is audited via cross-compiled disassembly (`make aarch64-audit`), not timed.
- **Alignment, Traps, and A/A Noise Floor:**
  - All 49 linked benchmark symbols are 64-byte aligned (`-falign-functions=64` for C/C++, `objcopy --set-section-alignment .text=64` for Rhenium, `-align-all-functions=6` for LTO `llc`).
  - `audit_experiments.py` fails on any trap instruction (`ud2`, `llvm.trap`, `@abort`, `rhenium_panic`), any ZMM vector-width mismatch against Clang, or any `.text` difference in the Clang A/A duplicate control objects.
  - Across all 27 suite × target pairs in the reference run, identical-code Clang A/A controls ranged from `0.998×` to `1.029×` (median `1.001×`, 26/27 within `0.998–1.018×`). Treat differences of ~3% or less as noise.
- **Trials & Verification:**
  - 24 balanced randomized blocks per suite (`>= 12 ms/block`, 80 ms warmup per variant), reporting median runtime ratio (`ns_variant / ns_baseline`; **`< 1.000×` is faster**) and paired block-bootstrap 95% confidence intervals (2,000 resamples).
  - Pre-timing differential checks verify bit-exact output across 17 edge sizes (`0..1025`) and block grids; `make check-san` runs ASan+UBSan on the C kernels and harness (C sources only).
  - All 10 Rhenium modules emit `.rhcert` v5 certificates verified offline by `rhenium-verify-cert`: 9/10 pass `--minimal-tcb` (`rgb24_gray.rhn` verifies under the default verifier due to its stride-3 loop invariant). All 10 pointer/loop modules pass `--verify-translation` via the structural-safety layer (`AuditFunctionStructure`), not formal SMT memory refinement.

---

## Ranked Results (Rhenium vs. Idiomatic Clang 21.1.3 `-O2`)

Ratio convention: **`ns_variant / ns_baseline` (`< 1.000×` means faster)**.

| Rank | Benchmark | Proof / IR Mechanism | Baseline C11 (`clang -O2`) | Rhenium `x86-64` | Rhenium `x86-64-v3` | Rhenium `skylake-avx512` | Closest C/C++ Counterbars (`x64 / v3 / skx`) | AArch64 Disasm (Rhn vs. Clg) | Takeaway |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| **1** | `weekly_hist` (uniform 256K) | `!range` (`u16 where 0..=4095`) narrows `/7` from 8→2 insns | `size_t` + `restrict`, `uint16_t` | **`0.536×`** `[0.522,0.542]` | **`0.519×`** `[0.514,0.525]` | **`0.554×`** `[0.521,0.556]` | `__builtin_assume`: `0.988 / 0.999 / 1.004×`; masked `&4095`: `0.712 / 0.709 / 0.637×`; full-range UB-free `((u64)a*74899)>>19`: **`0.535 / 0.518 / 0.553×`**; C++20 unfixed enum: **`0.513 / 0.514 / 0.551×`**; C++20 fixed enum: `0.984 / 1.004 / 1.002×` | `11` vs. `15` insns | Strong 45–48% win across all 3 targets; ~1.0–1.3 passes to repay validation scan |
| **1b** | `weekly_hist` (hot-4 skew 256K) | Same `!range`, L1 store-forwarding stress | `size_t` + `restrict`, `uint16_t` | **`0.592×`** `[0.574,0.600]` | **`0.592×`** `[0.591,0.594]` | **`0.581×`** `[0.580,0.582]` | `__builtin_assume`: `1.006 / 0.998 / 1.012×`; masked: `0.685 / 0.683 / 0.661×`; `magic_full`: **`0.595 / 0.591 / 0.578×`**; C++20 unfixed enum: **`0.597 / 0.592 / 0.578×`** | Same kernel | 41–42% win holds under heavy L1 store-forwarding skew |
| **2** | `x8_block_tu` (4096 8×8 blk, `-fno-lto`) | Cross-TU `.rhi` contract omits callee ptr/bounds/stride checks | Defensive sep-TU C (`restrict`, checks at callee entry) | **`0.753×`** `[0.750,0.754]` | **`0.762×`** `[0.703,0.814]` | **`0.711×`** `[0.710,0.711]` | Unrolled defensive sep-TU C: `0.960 / 0.951 / 0.964×` (Rhn is `0.737–0.802×` of it); unchecked sep-TU C: **`0.606 / 0.617 / 0.641×`** (Rhn 11–24% slower); `static inline` header C: `0.526 / 0.504 / 0.632×`; LTO checked C: `0.523 / 0.479 / 0.631×` | Callee `53` vs. `96` insns (`0` vs. `6` jcc on x86) | 24–29% modular-safety win vs. defensive separate-TU C; slower than unchecked, inlined, or LTO C |
| **3** | `hdr10_gain` (256K px) | `!range` (`0..=1023`, `0..=31`) narrows SIMD `i32`→`i16` (`vpmullw`) | `size_t` + `restrict`, `uint16_t` | **`0.737×`** `[0.734,0.738]` | **`0.775×`** `[0.764,0.782]` | **`0.759×`** `[0.756,0.764]` | UB-free masked `(a&1023)*(g&31)`: `0.788×` (`x64`), **`0.774 / 0.761×`** (`v3`/`skx`); UB-free 16-bit truncating: **`0.735 / 0.769 / 0.758×`**; `__builtin_assume`: `0.736 / 0.775 / 0.759×` | `63` vs. `64` insns (`mul.8h+ushr` vs. `umull/umull2+rshrn`) | Consistent 23–26% win at matched YMM width; UB-free masks/truncation match on AVX2/SKX |
| **4** | `vertex_div12` (128K verts) | `udiv exact` (`u32 where self % 12 == 0`) → `(x>>2)*0xAAAAAAAB` | `size_t` + `restrict`, `uint32_t` | `0.998×` `[0.994,0.999]` (parity) | **`0.880×`** `[0.873,0.899]` | **`0.903×`** `[0.901,0.908]` | `__builtin_assume(x%12==0)`: `1.002 / 0.995 / 0.999×` (fails); unchecked hand inverse `(x>>2)*0xAAAAAAABu`: **`0.999 / 0.881 / 0.901×`** | `37` (`mul,ushr`) vs. `41` (`umull,umull2,ushr`) | 10–12% win on AVX2/SKX, parity on SSE2 (no `pmulld`); high validation payback (~39–54 passes) |
| **5** | `rgb24_gray` (128K px) | `add nuw` on `j += 3` coprime to $2^{32}$ | Natural `uint32_t` byte-offset loop + `restrict` | **`0.509×`** `[0.508,0.510]` | **`0.135×`** `[0.130,0.138]` | **`0.135×`** `[0.135,0.135]` | Tuned pixel-count `size_t` C: `0.635×` (`x64`), **`0.138 / 0.135×`** (`v3`/`skx`) | `96` NEON (`ld3/umlal/umull`) vs. `25` scalar Clang | 2.0–7.4× win vs. natural `uint32_t` C; pixel-count `size_t` C matches on AVX2/SKX |
| **6** | `down4_u32` (1024×256) | `add/mul nuw` on natural `u32` 2D index API | Natural `uint32_t` API + `restrict` | **`0.436×`** `[0.418,0.455]` | `0.964×` `[0.963,0.965]` | **`0.920×`** `[0.915,0.926]` | Tuned `size_t` + row-ptr C: `0.462 / 0.964 / 0.920×` | `71` vs. `311` insns (drops `scevcheck` + extra loop) | 2.29× on SSE2, 8% on SKX, 3.6% on AVX2; `size_t` C matches or comes within ~6% |
| **7** | `norm24_f32` (128K elems) | `!range` (`0..=16777215`) → signed `cvtdq2ps` | `size_t` + `restrict`, `uint32_t` | **`0.615×`** `[0.589,0.618]` | **`0.844×`** `[0.816,0.870]` | `0.998×` `[0.997,1.001]` (parity) | Unchecked `(float)(int32_t)x`: `0.615 / 0.839 / 0.999×`; C++20 unfixed enum: `0.631 / 0.841 / 0.934×`† | `32` vs. `32` insns (`ucvtf`, parity) | Architecture-dependent: 16–39% win on SSE2/AVX2, parity on AVX-512F & AArch64 |
| **8** | `avg12_regression_check` (256K px) | Honest `!range` edge-case check (`pavgw` pattern) | `size_t` + `restrict`, `uint16_t` | `1.056×` `[0.991,1.155]` (`1.016–1.056×` across runs) | `0.996×` `[0.990,0.999]` | `0.990×` `[0.964,1.023]` | — | `57` vs. `57` insns (`urhadd`, parity) | Minor SSE2 slowdown (`!range` narrows add to `i16`, missing `pavgw` pattern); parity on AVX2/SKX/AArch64 |

*†On `skylake-avx512`, `cxx_norm24_f32_unfixed_enum` measured `0.934×` against `c_clang_idiom` despite identical `vcvtudq2ps` instructions because the C++ enum helper allocated a separate input buffer with different cache-set alignment.*

### Raw-Input Boundary Validation Costs (`rhenium/validate_raw.rhn`)

Validation is **not** included inside the timed refinement kernels: Rhenium callers verify invariants statically, while foreign callers across `export c` must satisfy the refinement predicates documented in the generated C headers. The table below measures a scalar early-exit scan over valid raw inputs (excluding copying or converting into refined storage):

| Kernel | Raw Validation Scan (`ns/unit`, `x64 / v3 / skx`) | Per-Pass Savings (`ns/unit`, `x64 / v3 / skx`) | Break-Even Passes (`x64 / v3 / skx`) |
| --- | --- | --- | --- |
| `weekly_hist` (uniform) | `0.728 / 0.736 / 1.349` | `0.698 / 0.724 / 1.050` | **`1.04 / 1.02 / 1.28`** |
| `weekly_hist` (hot-4) | `0.699 / 0.735 / 1.351` | `0.620 / 0.649 / 1.010` | **`1.13 / 1.13 / 1.34`** |
| `hdr10_gain` | `0.865 / 0.837 / 0.869` | `0.098 / 0.077 / 0.081` | **`8.82 / 10.90 / 10.73`** |
| `norm24_f32` | `0.848 / 0.832 / 0.842` | `0.156 / 0.041 / 0.0003` | **`5.46 / 20.52 / Never`** |
| `vertex_div12` | `1.322 / 1.249 / 1.262` | `0.001 / 0.032 / 0.023` | **`Never (~1194) / 38.59 / 53.98`** |

### Caveats

1. **C/C++ can usually match these kernels.** Explicit `&` masks, exact reciprocal constants, `size_t` loops, header inlining, whole-program LTO, or C++20 unfixed enums under `-fstrict-enums -fshort-enums` (for $2^n - 1$ bounds) recover most of the runtime gains—some safely, others via unchecked UB assumptions. Rhenium's difference is deriving the optimization fact automatically from a checked type.
2. **Validation isn't free.** Boundary scans pay back in ~1 pass for `weekly_hist`, ~9–11 passes for `hdr10_gain`, ~5.5–21 passes for `norm24_f32` (SSE2/AVX2), ~39–54 passes for `vertex_div12` (AVX2/SKX), and never where there is no speedup (`norm24_f32` on AVX-512F, `vertex_div12` on SSE2).
3. **Target variance & honest regressions.** `norm24_f32` gains disappear on AVX-512F and AArch64 (`vcvtudq2ps`/`ucvtf`); `avg12_u16` exhibits a small SSE2 slowdown (`1.016–1.056×`).
4. **Larger scalar workloads are mixed.** See [`../zlib-scalar/README.md`](../zlib-scalar/README.md) for the same-Clang-21 scalar `zlib` comparison (Adler-32 parity `0.99×` runtime, Deflate L6/L9 `1.03–1.15×` runtime, Inflate `0.74–0.96×` runtime due to 11-bit vs. 9-bit LUT, CRC-32 `2.14×` runtime due to 5-way braided vs. slice-by-8).

---

## Reproducing

Prerequisites: `rheniumc`, `rhenium-verify-cert`, `clang`, `clang++`, `gcc`, `llvm-link`, `opt`, `llc`, `llvm-objdump`, `objcopy`, `nm`, GNU Make, and Python 3.

```bash
# Build, verify all 10 .rhcert v5 certificates (9/10 --minimal-tcb), run backend/ASM/alignment/A-A audit,
# and verify bit-exact parity across 17 edge sizes & block grids:
make CPU=x86-64 check
make CPU=x86-64 check-san

# Run across all three x86 target levels (pin to a single core with taskset):
for cpu in x86-64 x86-64-v3 skylake-avx512; do
  make CPU=$cpu check
  make CPU=$cpu check-san
  taskset -c 0 ./build/$cpu/bench_beyond_c --csv=build/$cpu/samples.csv
done

# Cross-compile to aarch64-linux-gnu and inspect NEON/scalar disassembly:
make aarch64-audit
```

Override toolchain paths inline if `rheniumc` is not on `PATH`:

```bash
make check RHENIUM_ROOT=/path/to/rhenium
# or explicitly:
make check RHENIUMC=/path/to/rheniumc RHENIUM_VERIFY_CERT=/path/to/rhenium-verify-cert CLANG=clang-20
```
