# Rhenium Benchmarks (`rhenium-lang/benchmarks`)

Reproducible paired benchmarks comparing statically verified, zero-`unsafe` Rhenium implementations against C and C++ baselines on the same LLVM backend—with bit-exact output parity, certificate verification (`.rhcert` v5), and disassembly audits enforced before any timing starts.

Looking for production SIMD-accelerated libraries (`zlib` + `png` with runtime AVX2/CLMUL/PMULL dispatch)? See [`rhenium-lang/libs`](https://github.com/rhenium-lang/libs).

---

## Benchmark Suites

| Suite | Focus | Verification (`.rhcert` v5) | Output Parity |
| --- | --- | --- | --- |
| [`beyond-c/`](beyond-c/README.md) | Paired proof-driven codegen kernels (`!range`, `udiv exact`, proved non-wrapping `u32` `nuw`, cross-module `.rhi` contracts) vs. idiomatic Clang `-O2`, tuned C/C++20 enums, GCC, LTO, and A/A controls across `x86-64`, `x86-64-v3`, and `skylake-avx512` | 10 modules verified (9/10 `--minimal-tcb`, `rgb24_gray` default verifier) | **Bit-exact** across 17 edge sizes (`0..1025`) & block grids |
| [`zlib-scalar/`](zlib-scalar/README.md) | Pure-scalar bitstream-compatible port of `zlib 1.2.11` (`deflate.c`, `trees.c`, `adler32.c`), scalar slice-by-8 CRC-32, and pure-scalar RFC 1950/1951 inflate vs. C `zlib` (zero explicit SIMD or CPU dispatch) | 3 modules verified (2,900 obligations) | **L0..9 + 12/12 SHA-256 byte-exact** (4 synthetic corpora × L1/L6/L9) |
| [`codecs/`](codecs/README.md) | Macro codec benchmarks (`decimal.f64`, `lz4`, `zlib` v2, `json.pull`) vs. same-LLVM `-O3` C/C++ rivals (`fast_float`, `liblz4`, `libdeflate`, `simdjson`, reusable `zlib`) across `x86-64-v3` and `x86-64` | 7 modules verified `--minimal-tcb` (6,302 obligations, `domain_step=0`) | **Mandatory FIPS 180-4 SHA-256** (IEEE-754 bits, Silesia-12 round-trips, ordered JSON events, 7-field GeoJSON bbox) |

---

## Methodology & Fairness Rules

Every suite in this repository follows five rules:

1. **Validation before timing:** Differential bit-exact checks (checksums, L0..9 + 12/12 SHA-256 digests in `zlib-scalar`; 17 edge sizes + block grids in `beyond-c`) run before any timed iteration begins.
2. **Same-backend & disassembly audits:** `beyond-c/audit_experiments.py` enforces identical `libLLVM` SHA-256 hashes between `rheniumc` and `clang`, 64-byte alignment across all 49 linked symbols, zero trap instructions, matched vector widths (no accidental ZMM advantage), and byte-exact Clang A/A controls. `zlib-scalar` enforces fail-closed `objdump -d` verification that zero AVX/AVX2/CLMUL/YMM/ZMM or packed SIMD arithmetic instructions appear in Rhenium scalar objects.
3. **Randomized / alternating execution:** `beyond-c` uses 24 balanced randomized blocks (`>= 12 ms/block`, 80 ms warmup) with paired block-bootstrap 95% CIs and Clang A/A noise controls (~3% noise floor). `zlib-scalar` uses 3 warmup + 15 alternating iterations reporting median and lower order-statistic p95 (`sorted[floor((n - 1) * 0.95)]`).
4. **Honest counterbars & caveats:** Tuned C/C++ alternatives (bitmasks, exact reciprocal constants, `size_t` loops, C++20 unfixed enums, LTO), raw-input validation break-even costs, architectural differences, regressions (`avg12_u16` on SSE2), and algorithmic differences (`zlib-scalar` CRC-32 and inflate LUT sizes) are reported transparently alongside every win.
5. **Offline-verifiable proofs:** All modules compile with `--no-abort-alloc --verify-translation` and emit `.rhcert` v5 certificates verified by `rhenium-verify-cert` (using `--minimal-tcb` for 9/10 `beyond-c` modules).

---

## Summary Results: `beyond-c` (Proof-Driven Codegen)

Compile-time proofs can give LLVM facts (`!range`, `udiv exact`, `nuw`, and omitted cross-module checks) that ordinary `restrict`-annotated C11 cannot emit without unchecked UB, bitmasking, or API rewrites. Measured on one Intel Xeon Silver 4110 @ 2.10 GHz (single pinned logical CPU per run) with `rheniumc` and `clang 21.1.3` sharing `/usr/lib64/libLLVM.so.21.1` at matched YMM vector width. Ratio = **`ns_variant / ns_baseline` (`< 1.000×` is faster)**:

| Kernel | Proof / IR Mechanism | `x86-64` | `x86-64-v3` | `skylake-avx512` | Closest C/C++ Counterbar & Caveat |
| --- | --- | :---: | :---: | :---: | --- |
| `weekly_hist` (uniform / hot-4) | `!range` (`0..=4095`) narrows `/7` (8→2 insns) | `0.536×` / `0.592×` | `0.519×` / `0.592×` | `0.554×` / `0.581×` | `__builtin_assume` fails (`0.988–1.012×`); UB-free `((u64)a*74899)>>19` and C++20 unfixed enum match (`0.513–0.597×`) |
| `x8_block_tu` (`-fno-lto`) | Cross-TU `.rhi` omits callee checks | `0.753×` | `0.762×` | `0.711×` | Beats defensive sep-TU C (even unrolled: `0.737–0.802×`); unchecked sep-TU C (`0.606–0.641×`), `static inline`, and LTO are faster |
| `hdr10_gain` | `!range` (`0..=1023`, `0..=31`) narrows SIMD `i32`→`i16` | `0.737×` | `0.775×` | `0.759×` | UB-free `&` masks match on `v3`/`skx`; UB-free 16-bit truncating C matches on all 3 targets (`0.735–0.769×`) |
| `vertex_div12` | `udiv exact` (`self % 12 == 0`) | `0.998×` | `0.880×` | `0.903×` | Parity on SSE2 (no `pmulld`); `__builtin_assume` fails (`0.995–1.002×`); unchecked hand inverse matches (`0.881–0.901×`) |
| `rgb24_gray` | `add nuw` on `u32` step-3 loop | `0.509×` | `0.135×` | `0.135×` | Pixel-count `size_t` C matches on `v3`/`skx` (`0.138×` / `0.135×`) |
| `down4_u32` | `add/mul nuw` on natural `u32` API | `0.436×` | `0.964×` | `0.920×` | `size_t` + row-ptr C matches on `v3`/`skx` and is within ~6% on `x86-64` (`0.462×`) |
| `norm24_f32` | `!range` (`0..=16777215`) → signed `cvtdq2ps` | `0.615×` | `0.844×` | `0.998×` | Architecture-dependent: parity on AVX-512F and AArch64 |
| `avg12_regression_check` | Honest `!range` `pavgw` edge case | `1.056×` | `0.996×` | `0.990×` | Minor SSE2 slowdown (`1.016–1.056×` across runs); parity on `v3`/`skx`/AArch64 |

See [`beyond-c/README.md`](beyond-c/README.md) for full 95% CIs, AArch64 disassembly counts, raw-input validation break-even tables (~1 pass for `weekly_hist`, ~9–11 for `hdr10_gain`, ~39–54 for `vertex_div12`), and complete caveats.

---

## Summary Results: `zlib-scalar` (Same-Compiler Clang 21 Isolation & System `zlib`)

### Same-Compiler Static Baseline: Clang 21.1.3 `-O2 -march=x86-64` (`zlib 1.3.1.2-audit`)

Compiled with identical LLVM 21.1 backend flags (`-O2 -march=x86-64 -mtune=generic` on C `zlib 1.3.1.2-audit` static archive, `--mcpu=x86-64 -O2` on Rhenium, pinned to logical CPU 11, 3 warmup + 15 alternating iterations, 12/12 + L0..9 SHA-256 byte-exact):

| Workload | Runtime Ratio (`< 1.00×` faster) | Throughput Ratio (`> 1.00×` faster) | Notes |
| --- | :---: | :---: | --- |
| Adler-32 (1:1 `DO16`, 4.00 MiB) | **`0.99×`** (2.23 vs. 2.26 ms) | **`1.01×`** (1,790.7 vs. 1,770.7 MiB/s) | Full parity on identical Clang 21 `-O2 -march=x86-64` (eliminates compiler/version skew seen against system `libz.so.1.2.11`) |
| CRC-32 (4.00 MiB) | **`2.14×`** (2.91 vs. 1.36 ms) | **`0.47×`** (1,374.4 vs. 2,936.9 MiB/s) | Algorithmic: `zlib 1.3.1.2-audit` uses 5-way braided CRC-32 vs. Rhenium's scalar slice-by-8 |
| Deflate L1 (4 corpora) | **`0.93× – 1.02×`** | **`0.98× – 1.08×`** | Parity to slight edge on fast match-finding (SHA-256 byte-exact) |
| Deflate L6 (4 corpora) | **`1.03× – 1.11×`** | **`0.90× – 0.97×`** | 3–11% trailing on deeper hash-chain search (SHA-256 byte-exact) |
| Deflate L9 (4 corpora) | **`1.03× – 1.15×`** | **`0.87× – 0.97×`** | 3–15% trailing on longest-match loops (SHA-256 byte-exact) |
| Inflate L1/L6/L9 (12 streams) | **`0.74× – 0.96×`** | **`1.04× – 1.35×`** | Algorithmic: Rhenium uses an 11-bit primary Huffman LUT vs. `zlib`'s 9-bit table (not a compiler-proof win) |

Against installed system `libz.so.1.2.11` (`zlib-1.2.11-41.el9.x86_64`, Build ID `bbfe130d...`, default `-lz`), Rhenium measured `0.78×` throughput on Adler-32 (reflecting different compilers/linkage), `1.39×` on CRC-32 (slice-by-8 vs. slice-by-4), `1.10×–1.75×` / `1.01×–1.14×` / `0.98×–1.09×` on Deflate L1/L6/L9, and `1.08×–1.27×` on Inflate. See [`zlib-scalar/README.md`](zlib-scalar/README.md) for the complete per-corpus tables for both baselines and all structural caveats.

---

## Reproducing

```bash
# Verify suites: compile, verify .rhcert v5 certificates (incl. --minimal-tcb on beyond-c),
# run fail-closed disasm-check + backend/ASM/alignment audits + bit-exact parity + ASan/UBSan:
make check

# Run full benchmarks (see codecs/README.md for the external-rivals codecs suite):
make bench

# Run beyond-c across all three x86 target levels + AArch64 disassembly audit:
make -C beyond-c CPU=x86-64 bench
make -C beyond-c CPU=x86-64-v3 bench
make -C beyond-c CPU=skylake-avx512 bench
make -C beyond-c aarch64-audit

# Run zlib-scalar against upstream C zlib source compiled statically with identical Clang -O2 flags:
make -C zlib-scalar bench CC=clang ZLIB_SRC=/path/to/zlib

# Optional: disable Clang's SSE2 auto-vectorization of C zlib's slide_hash loop:
make -C zlib-scalar bench CC=clang ZLIB_SRC=/path/to/zlib NO_VECTORIZE=1
```

Override toolchain paths inline if `rheniumc` is not on `PATH`:

```bash
make check RHENIUM_ROOT=/path/to/rhenium
# or explicitly:
make check RHENIUMC=/path/to/rheniumc RHENIUM_VERIFY_CERT=/path/to/rhenium-verify-cert CC=clang CLANG=clang
```

Pin benchmark runs to a single logical core with `taskset -c 0 ...` to minimize OS scheduling jitter.

---

## License & Attribution

Original code and benchmark harnesses are dual-licensed under Apache-2.0 OR MIT ([LICENSE-APACHE](LICENSE-APACHE), [LICENSE-MIT](LICENSE-MIT)). The scalar modules in `zlib-scalar/` retain the upstream `zlib` and `libdeflate` copyright and license notices; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
