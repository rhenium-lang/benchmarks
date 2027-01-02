# Rhenium Benchmarks (`rhenium-lang/benchmarks`)

Reproducible paired benchmarks comparing statically verified, zero-`unsafe` Rhenium implementations against same-LLVM C and C++ baselines (plus dynamically linked system `zlib` and `glibc` `strtod` reference points)—with bit-exact output parity, offline `.rhcert` proof-kernel verification (`domain_step=0`, zero prover-trusted steps), and disassembly audits enforced before any timing starts.

Looking for the full standalone library collection (`zlib`, `lz4`, `decimal`, `json_pull`, `png`, and 40 other libraries)? See [`rhenium-lang/libs`](https://github.com/rhenium-lang/libs).

---

## Benchmark Suites

Every module emits a binary `.rhcert` proof certificate re-checked offline by the standalone proof kernel (`rhenium-verify-cert`) using only elementary proof rules, with zero prover-trusted abstract-interpretation steps (`domain_step=0`).

| Suite | Focus | Proof-Kernel Verification (`.rhcert`) | Output Parity |
| --- | --- | --- | --- |
| [`beyond-c/`](beyond-c/README.md) | Paired proof-driven codegen kernels (`!range`, `udiv exact`, proved non-wrapping `u32` `nuw`, cross-module `.rhi` contracts) vs. idiomatic Clang `-O2`, tuned C/C++20 enums, GCC, LTO, and A/A controls across `x86-64`, `x86-64-v3`, and `skylake-avx512` | 10 modules verified (314 obligations, `domain_step=0`) | **Bit-exact** across 17 edge sizes (`0..1025`) & block grids |
| [`zlib-scalar/`](zlib-scalar/README.md) | Pure-scalar bitstream-compatible port of `zlib 1.2.11` (`deflate.c`, `trees.c`, `adler32.c`), scalar slice-by-8 CRC-32, and pure-scalar RFC 1950/1951 inflate vs. C `zlib` (zero explicit SIMD or CPU dispatch) | 3 modules verified (2,861 obligations, `domain_step=0`) | **L0..9 + 12/12 SHA-256 byte-exact** (4 synthetic corpora × L1/L6/L9) |
| [`codecs/`](codecs/README.md) | Macro codec benchmarks (`decimal.f64`, `lz4`, `zlib` v2, `json.pull`) vs. same-LLVM `-O3` static C/C++ rivals (`fast_float`, `liblz4`, `libdeflate`, `simdjson`) plus dynamically linked reusable `zlib` and `glibc` `strtod` across `x86-64-v3` and `x86-64` (`rhenium@5037ee9fd8`, `libs@da69621c0667`) | 7 modules verified (13,873 obligations, `domain_step=0`) | **Mandatory FIPS 180-4 SHA-256** (IEEE-754 bits, Silesia-12 round-trips, ordered JSON events, 7-field GeoJSON bbox) |

---

## Methodology & Fairness Rules

Every suite in this repository follows five rules:

1. **Validation before timing:** Differential bit-exact checks (FIPS 180-4 SHA-256 digests in `codecs`; checksums and L0..9 + 12/12 SHA-256 digests in `zlib-scalar`; 17 edge sizes + block grids in `beyond-c`) run before any timed iteration begins.
2. **Same-backend & disassembly audits:** `codecs/audit_codecs.py` and `beyond-c/audit_experiments.py` enforce identical `libLLVM` SHA-256 hashes between `rheniumc` and `clang`/`clang++`, zero trap instructions, and byte-exact Clang A/A controls (`beyond-c` also enforces 64-byte alignment across all 49 linked symbols and matched vector widths). `zlib-scalar` enforces fail-closed `objdump -d` verification that zero AVX/AVX2/CLMUL/YMM/ZMM or packed SIMD arithmetic instructions appear in Rhenium scalar objects.
3. **Counterbalanced / alternating execution:** `codecs` uses 8 counterbalanced ABBA blocks with 4 chronologically bracketed Clang A/A checkpoints (`±5%` point, `±10%` 95% CI) and a `<= 1.25×` whole-block spread gate. `beyond-c` uses 24 balanced randomized blocks (`>= 12 ms/block`, 80 ms warmup) with paired block-bootstrap 95% CIs and Clang A/A noise controls (~3% noise floor). `zlib-scalar` uses 3 warmup + 15 alternating iterations reporting median and lower order-statistic p95 (`sorted[floor((n - 1) * 0.95)]`).
4. **Counterbars & caveats:** Tuned C/C++ alternatives (bitmasks, exact reciprocal constants, `size_t` loops, C++20 unfixed enums, LTO), compressed-size deltas, runtime ISA dispatch disclosure, raw-input validation break-even costs, architectural differences, regressions (`avg12_u16` on SSE2), and algorithmic differences (`zlib-scalar` CRC-32 and inflate LUT sizes) are reported alongside each benchmark.
5. **Offline-verifiable proofs:** All 20 Rhenium modules across the three suites compile with `--no-abort-alloc --verify-translation` and emit `.rhcert` certificates verified offline by `rhenium-verify-cert`, with every suite's verification and benchmark targets enforcing `status: VERIFIED (kernel-only, 0 prover-trusted steps)` and `domain_step=0`.

---

## Summary Results: `codecs` (Macro Codecs vs. Same-LLVM `-O3` C/C++ Rivals)

Measured on one Intel Xeon Silver 4110 @ 2.10 GHz (Core 10, `performance` governor, 8 counterbalanced ABBA blocks, Clang/LLVM 21.1.3 sharing `/usr/lib64/libLLVM.so.21.1` across Rhenium and all four static C/C++ rivals; system `zlib` and `glibc` `strtod` are dynamically linked references) against **`rhenium-lang/rhenium@5037ee9fd8`** and **`rhenium-lang/libs@da69621c0667`**. All 7 codec modules verified with `domain_step=0` (**13,873/13,873** elementary obligations). Ratio = **`baseline_time / variant_time` (`> 1.00×` is faster; only primary results with 95% CIs clearing `1.00×` and exceeding the ~2–3% A/A noise floor are bolded)**:

| Suite / Workload | Baseline (`clang`/`clang++ -O3`) | `x86-64-v3` (`AVX2+BMI2`) | `x86-64` (Compile Baseline*) | Notes / Size Delta |
| --- | --- | :---: | :---: | --- |
| `decimal` / `canada_coords` (stream) | `fast_float_stream` | **`1.26×`** (`19.47` vs. `24.51 ns`) | **`1.17×`** (`20.94` vs. `24.54 ns`) | `1.20×` / `1.16×` vs. `fast_float_tight`; `9.72×` / `9.02×` vs. `glibc_strtod` |
| `decimal` / `mesh_6dec` (stream) | `fast_float_stream` | **`1.56×`** (`17.76` vs. `27.63 ns`) | **`1.48×`** (`19.42` vs. `28.65 ns`) | Tight: `1.57×` / `1.29×` vs. stream (`1.46×` / `1.22×` vs. `fast_float_tight`) |
| `decimal` / `sci_mixed` (stream) | `fast_float_stream` | **`1.61×`** (`34.79` vs. `55.85 ns`) | **`1.54×`** (`37.95` vs. `58.54 ns`) | Tight: `1.42×` / `1.36×` vs. stream (`1.33×` / `1.26×` vs. `fast_float_tight`) |
| `decimal` / `long_40_80d` (stream) | `fast_float_stream` | **`2.67×`** (`62.67` vs. `167.55 ns`) | **`2.53×`** (`64.34` vs. `162.53 ns`) | Tight: `2.26×` / `2.19×` vs. stream (`2.10×` / `2.00×` vs. `fast_float_tight`) |
| `lz4` / `block_compress` (4 MiB/file) | `liblz4_block` | **`1.11×`** (`487.2` vs. `437.1 MiB/s`) | `1.07×` (`483.1` vs. `452.1 MiB/s`)† | `+0.61%` compressed size |
| `lz4` / `block_decompress` | `liblz4_block` | `0.98×` (`2,833.8` vs. `2,888.8 MiB/s`) | `1.00×` (`2,978.7` vs. `2,967.3 MiB/s`) | Same `liblz4` input blocks |
| `lz4` / `frame_compress` (Silesia-12) | `liblz4_frame` | **`1.08×`** (`422.8` vs. `390.8 MiB/s`) | **`1.11×`** (`427.4` vs. `386.7 MiB/s`) | `+0.75%` compressed size |
| `lz4` / `frame_decompress` (Silesia-12) | `liblz4_frame` | `1.03×` (`1,843.9` vs. `1,784.1 MiB/s`) | **`1.06×`** (`1,904.9` vs. `1,803.4 MiB/s`) | Same `liblz4` input frames |
| `zlib` v2 / `silesia12_inflate` | `libdeflate_inflate` | `1.00×` (`681.6` vs. `683.1 MiB/s`) | `0.81×` (`559.0` vs. `694.3 MiB/s`) | `2.85×` / `2.31×` vs. reusable `sys_zlib` (`239.3` / `241.9 MiB/s`) |
| `zlib` v2 / `silesia12_deflate_L1` | `libdeflate_L1` | **`1.23×`** (`174.8` vs. `141.6 MiB/s`) | **`1.16×`** (`168.8` vs. `145.4 MiB/s`) | `+6.52%` compressed size |
| `zlib` v2 / `silesia12_deflate_L6` | `libdeflate_L6` | **`1.07×`** (`71.2` vs. `66.8 MiB/s`) | `0.97×` (`65.1` vs. `67.4 MiB/s`) | `+0.34%` size vs. `libdeflate`; `3.64×` / `3.31×` speed & `-0.70%` size vs. `sys_zlib` |
| `json_pull` / `canada_bbox` | `simdjson_ondemand_bbox` | **`1.88×`** (`1,164.3` vs. `618.0 MiB/s`) | **`1.98×`** (`1,099.3` vs. `555.8 MiB/s`) | 7-field bit-exact GeoJSON bbox |
| `json_pull` / `canada.json` | `simdjson_ondemand_raw` | **`2.34×`** (`1,188.6` vs. `508.0 MiB/s`) | **`2.40×`** (`1,133.4` vs. `472.5 MiB/s`) | `2.32×` / `2.35×` vs. `simdjson_ondemand_unescaped` |
| `json_pull` / `gsoc-2018.json` | `simdjson_ondemand_raw` | **`1.10×`** (`4,196.9` vs. `3,810.6 MiB/s`) | **`1.09×`** (`3,856.3` vs. `3,524.0 MiB/s`) | `1.78×` / `1.78×` vs. `simdjson_ondemand_unescaped` |
| `json_pull` / `citm_catalog.json` | `simdjson_ondemand_raw` | `1.04×` (`1,862.8` vs. `1,792.0 MiB/s`) | `0.86×` (`1,537.6` vs. `1,794.6 MiB/s`) | `1.15×` / `0.95×` vs. `simdjson_ondemand_unescaped` |
| `json_pull` / `twitter.json` | `simdjson_ondemand_raw` | `0.95×` (`1,654.7` vs. `1,735.6 MiB/s`) | `0.94×` (`1,626.1` vs. `1,738.1 MiB/s`) | `1.23×` / `1.19×` vs. `simdjson_ondemand_unescaped` |

*\*On `x86-64`, `simdjson` records runtime selection `haswell`, while `libdeflate` and Rhenium `zlib.checksum` have runtime CPU feature dispatch enabled (selected kernels unrecorded). †On `x86-64`, `lz4/block_compress` measured `1.07× [0.99–1.09]` (CI crosses `1.00×`, max-spread variant at `1.248×`), so it is not distinguishable from parity. See [`codecs/README.md`](codecs/README.md) for 95% whole-block bootstrap CIs, A/A checkpoints, caveats, and per-module proof counts.*

---

## Summary Results: `beyond-c` (Proof-Driven Codegen)

Compile-time proofs can give LLVM facts (`!range`, `udiv exact`, `nuw`, and omitted cross-module checks) that ordinary `restrict`-annotated C11 cannot emit without unchecked UB, bitmasking, or API rewrites. Measured on one Intel Xeon Silver 4110 @ 2.10 GHz (single pinned logical CPU per run) with `rheniumc` and `clang 21.1.3` sharing `/usr/lib64/libLLVM.so.21.1` (no accidental ZMM advantage on AVX-512; matched YMM width on `x86-64-v3` and `skylake-avx512`). Ratio = **`ns_variant / ns_baseline` (`< 1.000×` is faster)**:

| Kernel | Proof / IR Mechanism | `x86-64` | `x86-64-v3` | `skylake-avx512` | Closest C/C++ Counterbar & Caveat |
| --- | --- | :---: | :---: | :---: | --- |
| `weekly_hist` (uniform / hot-4) | `!range` (`0..=4095`) narrows `/7` (8→2 insns) | `0.536×` / `0.592×` | `0.519×` / `0.592×` | `0.554×` / `0.581×` | `__builtin_assume` fails (`0.988–1.012×`); UB-free `((u64)a*74899)>>19` and C++20 unfixed enum match (`0.513–0.597×`) |
| `x8_block_tu` (`-fno-lto`) | Cross-TU `.rhi` omits callee checks | `0.753×` | `0.762×` | `0.711×` | Beats checked sep-TU C (even unrolled: `0.737–0.802×`); unchecked sep-TU C (`0.606–0.641×`), `static inline`, and LTO are faster |
| `hdr10_gain` | `!range` (`0..=1023`, `0..=31`) narrows SIMD `i32`→`i16` | `0.737×` | `0.775×` | `0.759×` | UB-free `&` masks match on `v3`/`skx`; UB-free 16-bit truncating C matches on all 3 targets (`0.735–0.769×`) |
| `vertex_div12` | `udiv exact` (`self % 12 == 0`) | `0.998×` | `0.880×` | `0.903×` | Parity on SSE2 (no `pmulld`); `__builtin_assume` fails (`0.995–1.002×`); unchecked hand inverse matches (`0.881–0.901×`) |
| `rgb24_gray` | `add nuw` on `u32` step-3 loop | `0.509×` | `0.135×` | `0.135×` | Pixel-count `size_t` C matches on `v3`/`skx` (`0.138×` / `0.135×`) |
| `down4_u32` | `add/mul nuw` on natural `u32` API | `0.436×` | `0.964×` | `0.920×` | `size_t` + row-ptr C matches on `v3`/`skx` and is within ~6% on `x86-64` (`0.462×`) |
| `norm24_f32` | `!range` (`0..=16777215`) → signed `cvtdq2ps` | `0.615×` | `0.844×` | `0.998×` | Architecture-dependent: parity on AVX-512F and AArch64 |
| `avg12_regression_check` | `!range` `pavgw` regression check | `1.056×` | `0.996×` | `0.990×` | Point-estimate SSE2 slowdown (`1.016–1.056×` across runs; 95% CI `[0.991,1.155]` includes parity); parity on `v3`/`skx`/AArch64 disasm |

See [`beyond-c/README.md`](beyond-c/README.md) for full 95% CIs, AArch64 disassembly counts, raw-input validation break-even tables (~1 pass for `weekly_hist`, ~9–11 for `hdr10_gain`, ~39–54 for `vertex_div12`), and complete caveats.

---

## Summary Results: `zlib-scalar` (Same-Compiler Clang 21 Isolation & System `zlib`)

### Same-Compiler Static Baseline: Clang 21.1.3 `-O2 -march=x86-64` (`zlib 1.3.1.2-audit`)

Compiled with identical LLVM 21.1 backend flags (`-O2 -march=x86-64 -mtune=generic` on C `zlib 1.3.1.2-audit` static archive, `RHN_FLAGS="-O2 -g --mcpu=x86-64 --no-abort-alloc --verify-translation"` on Rhenium, pinned to logical CPU 11, 3 warmup + 15 alternating iterations, 12/12 + L0..9 SHA-256 byte-exact). These same-compiler timings were captured on commit `37be2cf` and were not re-measured after compiler codegen changes at `rhenium@5037ee9fd8` (see [`zlib-scalar/README.md`](zlib-scalar/README.md)):

| Workload | Runtime Ratio (`< 1.00×` faster) | Throughput Ratio (`> 1.00×` faster) | Notes |
| --- | :---: | :---: | --- |
| Adler-32 (scalar `DO16`, 4.00 MiB) | `0.99×` (2.23 vs. 2.26 ms) | `1.01×` (1,790.7 vs. 1,770.7 MiB/s) | Approximately equal throughput on identical Clang 21 `-O2 -march=x86-64` (eliminates compiler/version skew seen against system `libz.so.1.2.11`) |
| CRC-32 (4.00 MiB) | `2.14×` (2.91 vs. 1.36 ms) | `0.47×` (1,374.4 vs. 2,936.9 MiB/s) | Algorithmic: `zlib 1.3.1.2-audit` uses 5-way braided CRC-32 vs. Rhenium's scalar slice-by-8 |
| Deflate L1 (4 corpora) | `0.93× – 1.02×` | `0.98× – 1.08×` | Parity to slight edge on fast match-finding (SHA-256 byte-exact) |
| Deflate L6 (4 corpora) | `1.03× – 1.11×` | `0.90× – 0.97×` | 3–11% trailing on deeper hash-chain search (SHA-256 byte-exact) |
| Deflate L9 (4 corpora) | `1.03× – 1.15×` | `0.87× – 0.97×` | 3–15% trailing on longest-match loops (SHA-256 byte-exact) |
| Inflate L1/L6/L9 (12 streams) | `0.74× – 0.96×` | `1.04× – 1.35×` | Algorithmic: Rhenium uses an 11-bit primary Huffman LUT vs. `zlib`'s 9-bit table (not a compiler-proof win) |

Against installed system `libz.so.1.2.11` (`zlib-1.2.11-41.el9.x86_64`, Build ID `bbfe130d...`, default `-lz`), re-measured at `rhenium@5037ee9fd8` (Core 10, 3 warmup + 15 alternating iterations), Rhenium measured `0.80×` throughput on Adler-32 (reflecting different compilers/linkage), `1.38×` on CRC-32 (slice-by-8 vs. slice-by-4), `1.15×–1.76×` / `0.91×–1.02×` / `0.84×–1.01×` on Deflate L1/L6/L9, and `1.07×–1.23×` on Inflate. See [`zlib-scalar/README.md`](zlib-scalar/README.md) for per-corpus tables on the Clang 21 baseline, the updated system `-lz` summary table, and structural caveats.

---

## Reproducing

```bash
# Verify suites: compile, verify .rhcert proof certificates (domain_step=0),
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
