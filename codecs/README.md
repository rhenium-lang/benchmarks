# `codecs` — SHA-256-Gated Macro Codec Benchmarks

Reproducible, fail-closed macro benchmark harness comparing four statically verified, zero-`unsafe` Rhenium libraries (`decimal.f64`, `lz4`, `zlib` v2, `json.pull`) against four static C/C++ rivals (`fast_float`, `liblz4`, `libdeflate`, `simdjson`) compiled on the identical Clang/LLVM 21.1 backend, plus dynamically linked system `zlib` (reusable `z_stream`) and `glibc` `strtod` references.

## Pinned Sources & Proof Certificates

Measured against **`rhenium-lang/rhenium@5037ee9fd8`** (`5037ee9fd8d285afea90ee51d8d8800821a51f30`) and **`rhenium-lang/libs@da69621c0667`** (`da69621c06677dc310ca2b2c71887fa2502a77c1`). Every module compiles with `-O3 --no-abort-alloc --verify-translation` and emits a `.rhcert` proof certificate re-checked offline by the standalone proof kernel (`rhenium-verify-cert`) using only elementary proof rules with zero prover-trusted `domain_step` fallbacks (`status: VERIFIED (kernel-only, 0 prover-trusted steps)`, `domain_step=0`). Each object is also audited for zero trap instructions (`ud2`, `int3`, `llvm.trap`, `llvm.ubsantrap`) and zero heap-allocator symbols:

| Module | Source (`rhenium-lang/libs@da69621c0667`) | Verified Obligations | `domain_step` |
| --- | --- | ---: | ---: |
| `decimal.f64` | `decimal/decimal_f64.rhn` | 1,039 | 0 |
| `lz4.block` | `lz4/lz4_block.rhn` | 1,440 | 0 |
| `lz4.frame` | `lz4/lz4_frame.rhn` | 349 | 0 |
| `zlib.checksum` | `zlib/zlib_checksum.rhn` | 442 | 0 |
| `zlib.inflate_v2` | `zlib/zlib_inflate_v2.rhn` | 4,392 | 0 |
| `zlib.deflate_v2` | `zlib/zlib_deflate_v2.rhn` | 4,318 | 0 |
| `json.pull` | `json_pull/json_pull.rhn` | 1,893 | 0 |
| **Total (7 modules)** | | **13,873** | **0** |

## Fairness & Audit Controls

1. **Identical LLVM backend (runtime-verified):** `audit_codecs.py` runs `LD_DEBUG=libs` probes across all three compilers (`rheniumc --emit-ir - --emit-obj=/dev/null`, `clang`, and `clang++`) and enforces exit-code-0 runtime loader resolution (`calling init: ...libLLVM...`, zero `ldd` fallback in strict mode) plus SHA-256 identity across all three.
2. **Verified rival build provenance:** `build_rivals.sh` compiles every static rival (`libdeflate` 11 TUs, `lz4` 4 TUs, `simdjson` 1 TU) with explicit `-O3 -march=<CPU> -mtune=generic -fPIC -fno-lto -DNDEBUG` (`-std=c++17` for C++), writes `build_manifest.json`, and `audit_codecs.py` unconditionally enforces exact distinct TU counts, archive SHA-256s, and `shlex`-parsed effective flags (rejecting `-O0/1/2/s/z` or contradictory overrides such as `-march=native`, `-flto`, `-UNDEBUG`). Both Rhenium and C/C++ rivals use LLVM 21.1 default function alignment (linked 16B/64B symbol alignment is reported in `audit.json`).
3. **Mandatory FIPS 180-4 SHA-256 semantic equivalence & per-invocation gate:** `bench_codecs` self-tests its SHA-256 implementation against NIST vectors and self-tests its ABBA verifier (`abba_intermediate_failure_selftest`), verifies all 16 pinned corpus SHA-256s in `--strict` mode, checks bit-exact output parity before timing (IEEE-754 float bits, Silesia-12 lossless round-trips, ordered canonical event-stream SHA-256 across all 4 JSON documents totaling 379,558 events / 41,714 on `gsoc-2018.json`, and 7-field bit-exact `canada_bbox` parity including identical left-to-right `coord_sum` accumulation), and validates every timed inner iteration's token outside `now_ns()`.
4. **Counterbalanced ABBA + 4 distributed A/A checkpoints + stability gate:** Each of the 20 declared workloads (58 variants, 928 sample rows) runs 8 counterbalanced ABBA blocks with paired whole-block bootstrap 95% CIs (4,000 resamples). Four chronologically bracketed, byte-identical Clang A/A checkpoints (`start`, `mid_lz4`, `mid_zlib`, `end`) are enforced within `±5%` point and `±10%` 95% CI, and every variant's whole-block max/min spread is enforced `<= 1.25×`. Runtime `sched_getaffinity`, start/end CPU IDs, governor, and start/end frequencies are recorded in each run manifest.
5. **Runtime ISA dispatch disclosure:** `x86-64` is a compile-time baseline, not a runtime ISA ceiling: `simdjson` records its active runtime implementation in `manifest.json` (e.g. `haswell`), while `libdeflate` and Rhenium `zlib.checksum` have runtime CPU feature dispatch enabled (selected kernels are not recorded in the manifest).

## Reproducing

```bash
# 1. Build static rivals with verified -O3 flags into RIVALS_DIR/build/<CPU>
make rivals CPU=x86-64-v3 RIVALS_DIR=/path/to/rivals
make rivals CPU=x86-64    RIVALS_DIR=/path/to/rivals

# 2. Strict audit + SHA-256 parity check (zero timing)
make check CPU=x86-64-v3 STRICT=1 \
    RHENIUM_ROOT=/path/to/rhenium LIBS_DIR=/path/to/libs \
    RIVALS_DIR=/path/to/rivals CORPORA_DIR=/path/to/corpora

# 3. Full pinned counterbalanced ABBA benchmark + paired whole-block bootstrap summary
make bench CPU=x86-64-v3 BLOCKS=8 STRICT=1 TASKSET="taskset -c 10" \
    RHENIUM_ROOT=/path/to/rhenium LIBS_DIR=/path/to/libs \
    RIVALS_DIR=/path/to/rivals CORPORA_DIR=/path/to/corpora
```

## Measured Results (Intel Xeon Silver 4110, Core 10, Clang/LLVM 21.1.3, 8 ABBA Blocks)

Ratios are **`baseline_time / variant_time`** (`> 1.00×` faster than the declared baseline, `< 1.00×` slower; secondary ratios are computed from unrounded block medians). Compressed-size deltas are reported alongside throughput on every compression workload. Both targets passed `audit_codecs.py --strict` with identical `/usr/lib64/libLLVM.so.21.1` (`sha256=46288054487b4a62...`), 7/7 proof-kernel certificates (**13,873/13,873** elementary obligations, `domain_step=0`), and byte-identical Clang A/A `.text`. Only results whose 95% CIs clear `1.00×` and exceed the ~2–3% A/A noise floor are bolded.

### `x86-64-v3` (AVX2 + BMI2, Core 10, `performance` governor, start/end `2.53` / `3.00 GHz`, max block spread `1.143×`)

- **4 distributed Clang A/A checkpoints:** `start` `1.010×` `[1.002–1.018]`, `mid_lz4` `0.991×` `[0.981–0.999]`, `mid_zlib` `0.993×` `[0.986–1.008]`, `end` `1.006×` `[0.994–1.014]`

| Suite | Workload | Rhenium | Baseline (`-O3`) | vs. Baseline (95% CI) | Size Delta / Secondary Comparison |
| --- | --- | ---: | ---: | :---: | --- |
| `decimal` | `canada_coords` (stream / tight) | `19.47` / `19.63 ns` | `24.51 ns` (`fast_float_stream`) | **`1.26×`** `[1.25–1.28]` / **`1.25×`** `[1.23–1.26]` | `1.20×` / `1.19×` vs. `fast_float_tight` (`23.30 ns`); `9.72×` vs. `glibc_strtod` (`189.31 ns`) |
| `decimal` | `mesh_6dec` (stream / tight) | `17.76` / `17.63 ns` | `27.63 ns` (`fast_float_stream`) | **`1.56×`** `[1.55–1.57]` / **`1.57×`** `[1.55–1.58]` | `1.45×` / `1.46×` vs. `fast_float_tight` (`25.71 ns`); `8.59×` vs. `glibc_strtod` (`152.62 ns`) |
| `decimal` | `sci_mixed` (stream / tight) | `34.79` / `39.44 ns` | `55.85 ns` (`fast_float_stream`) | **`1.61×`** `[1.58–1.63]` / **`1.42×`** `[1.39–1.43]` | `1.51×` / `1.33×` vs. `fast_float_tight` (`52.57 ns`); `9.06×` vs. `glibc_strtod` (`315.10 ns`) |
| `decimal` | `long_40_80d` (stream / tight) | `62.67` / `74.08 ns` | `167.55 ns` (`fast_float_stream`) | **`2.67×`** `[2.60–2.70]` / **`2.26×`** `[2.22–2.32]` | `2.48×` / `2.10×` vs. `fast_float_tight` (`155.23 ns`); `7.78×` vs. `glibc_strtod` (`487.70 ns`) |
| `lz4` | `block_compress` (4 MiB/file) | `487.2 MiB/s` | `437.1 MiB/s` (`liblz4_block`) | **`1.11×`** `[1.11–1.12]` | `+0.61%` output size (`28,856,087` vs. `28,680,354 B`) |
| `lz4` | `block_decompress` | `2,833.8 MiB/s` | `2,888.8 MiB/s` (`liblz4_block`) | `0.98×` `[0.98–0.98]` | Same `liblz4` input blocks |
| `lz4` | `frame_compress` (202.1 MiB) | `422.8 MiB/s` | `390.8 MiB/s` (`liblz4_frame`) | **`1.08×`** `[1.07–1.09]` | `+0.75%` output size (`101,095,480` vs. `100,344,747 B`) |
| `lz4` | `frame_decompress` | `1,843.9 MiB/s` | `1,784.1 MiB/s` (`liblz4_frame`) | `1.03×` `[1.03–1.04]` | Same `liblz4` input frames |
| `zlib` | `silesia12_inflate` (202.1 MiB) | `681.6 MiB/s` | `683.1 MiB/s` (`libdeflate_inflate`) | `1.00×` `[0.99–1.00]` | `2.85×` vs. reusable `sys_zlib` (`239.3 MiB/s`) |
| `zlib` | `silesia12_deflate_L1` | `174.8 MiB/s` | `141.6 MiB/s` (`libdeflate_L1`) | **`1.23×`** `[1.22–1.24]` | `+6.52%` output size (`78,293,700` vs. `73,503,064 B`) |
| `zlib` | `silesia12_deflate_L6` | `71.2 MiB/s` | `66.8 MiB/s` (`libdeflate_L6`) | **`1.07×`** `[1.04–1.07]` | `+0.34%` vs. `libdeflate` (`67,741,780` vs. `67,510,056 B`); `3.64×` speed & `-0.70%` size vs. `sys_zlib` (`19.6 MiB/s`, `68,220,487 B`) |
| `json_pull` | `canada_bbox` (7-field GeoJSON) | `1,164.3 MiB/s` | `618.0 MiB/s` (`simdjson_ondemand_bbox`) | **`1.88×`** `[1.86–1.90]` | 7-field bit-exact incl. left-to-right `coord_sum` |
| `json_pull` | `canada.json` | `1,188.6 MiB/s` | `508.0 MiB/s` (`simdjson_ondemand_raw`) | **`2.34×`** `[2.31–2.37]` | `2.32×` vs. `simdjson_ondemand_unescaped` (`511.6 MiB/s`) |
| `json_pull` | `gsoc-2018.json` (41,714 events) | `4,196.9 MiB/s` | `3,810.6 MiB/s` (`simdjson_ondemand_raw`) | **`1.10×`** `[1.09–1.11]` | `1.78×` vs. `simdjson_ondemand_unescaped` (`2,353.5 MiB/s`) |
| `json_pull` | `citm_catalog.json` | `1,862.8 MiB/s` | `1,792.0 MiB/s` (`simdjson_ondemand_raw`) | `1.04×` `[1.04–1.07]` | `1.15×` vs. `simdjson_ondemand_unescaped` (`1,626.7 MiB/s`) |
| `json_pull` | `twitter.json` | `1,654.7 MiB/s` | `1,735.6 MiB/s` (`simdjson_ondemand_raw`) | `0.95×` `[0.94–0.96]` | `1.23×` vs. `simdjson_ondemand_unescaped` (`1,347.1 MiB/s`) |

### `x86-64` Compile Baseline (Core 10, `performance` governor, start/end `2.45` / `3.00 GHz`, max block spread `1.248×`; Runtime Dispatch: `simdjson=haswell`, enabled in `libdeflate` & `zlib.checksum`)

- **4 distributed Clang A/A checkpoints:** `start` `1.005×` `[0.974–1.030]`, `mid_lz4` `1.004×` `[0.992–1.028]`, `mid_zlib` `0.979×` `[0.963–0.995]`, `end` `1.002×` `[0.982–1.011]`

| Suite | Workload | Rhenium | Baseline (`-O3`) | vs. Baseline (95% CI) | Size Delta / Secondary Comparison |
| --- | --- | ---: | ---: | :---: | --- |
| `decimal` | `canada_coords` (stream / tight) | `20.94` / `21.40 ns` | `24.54 ns` (`fast_float_stream`) | **`1.17×`** `[1.17–1.18]` / **`1.15×`** `[1.13–1.16]` | `1.16×` / `1.14×` vs. `fast_float_tight` (`24.37 ns`); `9.02×` vs. `glibc_strtod` (`188.80 ns`) |
| `decimal` | `mesh_6dec` (stream / tight) | `19.42` / `22.13 ns` | `28.65 ns` (`fast_float_stream`) | **`1.48×`** `[1.41–1.55]` / **`1.29×`** `[1.27–1.32]` | `1.39×` / `1.22×` vs. `fast_float_tight` (`26.92 ns`); `7.99×` vs. `glibc_strtod` (`155.21 ns`) |
| `decimal` | `sci_mixed` (stream / tight) | `37.95` / `43.14 ns` | `58.54 ns` (`fast_float_stream`) | **`1.54×`** `[1.50–1.56]` / **`1.36×`** `[1.33–1.39]` | `1.43×` / `1.26×` vs. `fast_float_tight` (`54.42 ns`); `8.38×` vs. `glibc_strtod` (`318.15 ns`) |
| `decimal` | `long_40_80d` (stream / tight) | `64.34` / `74.34 ns` | `162.53 ns` (`fast_float_stream`) | **`2.53×`** `[2.49–2.54]` / **`2.19×`** `[2.16–2.20]` | `2.32×` / `2.00×` vs. `fast_float_tight` (`148.99 ns`); `7.53×` vs. `glibc_strtod` (`484.42 ns`) |
| `lz4` | `block_compress` (4 MiB/file) | `483.1 MiB/s` | `452.1 MiB/s` (`liblz4_block`) | `1.07×` `[0.99–1.09]` | `+0.61%` output size (`28,856,087` vs. `28,680,354 B`); CI crosses `1.00×`, max-spread variant (`1.248×`) |
| `lz4` | `block_decompress` | `2,978.7 MiB/s` | `2,967.3 MiB/s` (`liblz4_block`) | `1.00×` `[0.99–1.01]` | Same `liblz4` input blocks |
| `lz4` | `frame_compress` (202.1 MiB) | `427.4 MiB/s` | `386.7 MiB/s` (`liblz4_frame`) | **`1.11×`** `[1.09–1.11]` | `+0.75%` output size (`101,095,480` vs. `100,344,747 B`) |
| `lz4` | `frame_decompress` | `1,904.9 MiB/s` | `1,803.4 MiB/s` (`liblz4_frame`) | **`1.06×`** `[1.05–1.07]` | Same `liblz4` input frames |
| `zlib` | `silesia12_inflate` (202.1 MiB) | `559.0 MiB/s` | `694.3 MiB/s` (`libdeflate_inflate`) | `0.81×` `[0.80–0.81]` | `2.31×` vs. reusable `sys_zlib` (`241.9 MiB/s`) |
| `zlib` | `silesia12_deflate_L1` | `168.8 MiB/s` | `145.4 MiB/s` (`libdeflate_L1`) | **`1.16×`** `[1.15–1.17]` | `+6.52%` output size (`78,293,700` vs. `73,503,064 B`) |
| `zlib` | `silesia12_deflate_L6` | `65.1 MiB/s` | `67.4 MiB/s` (`libdeflate_L6`) | `0.97×` `[0.96–0.99]` | `+0.34%` vs. `libdeflate` (`67,741,780` vs. `67,510,056 B`); `3.31×` speed & `-0.70%` size vs. `sys_zlib` (`19.7 MiB/s`, `68,220,487 B`) |
| `json_pull` | `canada_bbox` (7-field GeoJSON) | `1,099.3 MiB/s` | `555.8 MiB/s` (`simdjson_ondemand_bbox`) | **`1.98×`** `[1.95–2.00]` | 7-field bit-exact incl. left-to-right `coord_sum` |
| `json_pull` | `canada.json` | `1,133.4 MiB/s` | `472.5 MiB/s` (`simdjson_ondemand_raw`) | **`2.40×`** `[2.35–2.42]` | `2.35×` vs. `simdjson_ondemand_unescaped` (`482.1 MiB/s`) |
| `json_pull` | `gsoc-2018.json` (41,714 events) | `3,856.3 MiB/s` | `3,524.0 MiB/s` (`simdjson_ondemand_raw`) | **`1.09×`** `[1.06–1.12]` | `1.78×` vs. `simdjson_ondemand_unescaped` (`2,170.1 MiB/s`) |
| `json_pull` | `citm_catalog.json` | `1,537.6 MiB/s` | `1,794.6 MiB/s` (`simdjson_ondemand_raw`) | `0.86×` `[0.84–0.88]` | `0.95×` vs. `simdjson_ondemand_unescaped` (`1,613.1 MiB/s`) |
| `json_pull` | `twitter.json` | `1,626.1 MiB/s` | `1,738.1 MiB/s` (`simdjson_ondemand_raw`) | `0.94×` `[0.92–0.97]` | `1.19×` vs. `simdjson_ondemand_unescaped` (`1,365.5 MiB/s`) |

## Caveats & Interpretation

- **Measurement noise floor:** Across the 8 distributed Clang A/A checkpoints (4 per target), identical-code ratios ranged from `0.979×` to `1.010×` with 95% CIs spanning `[0.963–1.030]` (and three A/A CIs excluded `1.00×`). Differences within ~2–3%—including `zlib/silesia12_inflate` (`1.00×`, nominally `681.6` vs. `683.1 MiB/s`) on `x86-64-v3` and `lz4/block_decompress` (`1.00×`) on `x86-64`—are at parity, and small single-digit effects just above that range (`lz4/frame_decompress` at `1.03×` / `+3.35%` and `json_pull/citm_catalog.json` at `1.04×` / `+3.95%` on `x86-64-v3`) are also left un-bolded conservatively. On `x86-64`, `lz4/block_compress` (`1.07× [0.99–1.09]`) has a CI crossing `1.00×` and is the run's max-spread variant (`1.248×` against the `1.25×` stability gate), so it is not distinguishable from parity.
- **Compression-ratio tradeoffs:** Rhenium's `zlib` v2 L1 produces `+6.52%` larger output than `libdeflate_L1` (`78,293,700` vs. `73,503,064 B`); `zlib` v2 L6 is `+0.34%` larger than `libdeflate_L6` (`-0.70%` smaller than `sys_zlib_L6`); and `lz4` is `+0.61%` larger on block and `+0.75%` larger on frame than `liblz4`. Throughput and compressed size should be read together.
- **Trailing workloads:** With 95% CIs excluding `1.00×`, Rhenium trails on `lz4/block_decompress` on `x86-64-v3` (`0.98× [0.98–0.98]`, `2,833.8` vs. `2,888.8 MiB/s`), `zlib` v2 L6 on `x86-64` (`0.97× [0.96–0.99]`, `65.1` vs. `67.4 MiB/s`), `zlib` v2 inflate on `x86-64` (`0.81× [0.80–0.81]`), `citm_catalog.json` on `x86-64` (`0.86× [0.84–0.88]`), and escape-/string-heavy `twitter.json` on both targets (`4.7%` slower on `x86-64-v3` at `0.95× [0.94–0.96]` and `6.4%` slower on `x86-64` at `0.94× [0.92–0.97]` vs. `simdjson_ondemand_raw`, while leading `simdjson_ondemand_unescaped` at `1.23×` / `1.19×`).
- **Target-level sensitivity:** The `x86-64` deficits on `rhenium_inflate_v2` (`0.81×` vs. `libdeflate_inflate`), `rhenium_deflate_v2_L6` (`0.97×` vs. `libdeflate_L6`), and `citm_catalog.json` (`0.86×` vs. `simdjson_ondemand_raw`) likely reflect the absence of static BMI2/AVX2 codegen in the `x86-64` Rhenium build while `simdjson` (`haswell`) selects AVX2 at runtime and `libdeflate` has runtime CPU feature dispatch enabled; under `x86-64-v3`, `rhenium_inflate_v2` reaches `1.00×` (`681.6` vs. `683.1 MiB/s`), `rhenium_deflate_v2_L6` reaches `1.07×` (`71.2` vs. `66.8 MiB/s`), and `citm_catalog.json` reaches `1.04×` (`1,862.8` vs. `1,792.0 MiB/s`).
