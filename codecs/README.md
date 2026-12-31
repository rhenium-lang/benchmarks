# `codecs` — SHA-256-Gated Macro Codec Benchmarks

Reproducible, fail-closed macro benchmark harness comparing four zero-`unsafe`, `--minimal-tcb`-certified Rhenium libraries (`decimal.f64`, `lz4`, `zlib` v2, `json.pull`) against C/C++ rivals (`fast_float`, `liblz4`, `libdeflate`, `simdjson`, plus reusable-`z_stream` system `zlib`) compiled on the identical Clang/LLVM 21.1 backend.

## Fairness & Audit Controls

1. **Identical LLVM backend (strict runtime-verified):** `audit_codecs.py` runs `LD_DEBUG=libs` probes across all three compilers (`rheniumc --emit-ir - --emit-obj=/dev/null`, `clang`, and `clang++`) and enforces exit-code-0 runtime loader resolution (`calling init: ...libLLVM...`, zero `ldd` fallback in strict mode) plus SHA-256 identity across all three.
2. **Verified rival build provenance:** `build_rivals.sh` compiles every static rival (`libdeflate` 11 TUs, `lz4` 4 TUs, `simdjson` 1 TU) with explicit `-O3 -march=<CPU> -mtune=generic -fPIC -fno-lto -DNDEBUG` (`-std=c++17` for C++), writes `build_manifest.json`, and `audit_codecs.py` unconditionally enforces exact distinct TU counts, archive SHA-256s, and `shlex`-parsed effective flags (rejecting `-O0/1/2/s/z` or contradictory overrides such as `-march=native`, `-flto`, `-UNDEBUG`). Both Rhenium and C/C++ rivals use LLVM 21.1 default function alignment (actual linked 16B/64B symbol alignment is reported in `audit.json`).
3. **Mandatory FIPS 180-4 SHA-256 semantic equivalence & per-invocation gate:** `bench_codecs` self-tests its SHA-256 implementation against NIST vectors and self-tests its ABBA verifier (`abba_intermediate_failure_selftest`), verifies all 16 pinned corpus SHA-256s in `--strict` mode, checks bit-exact output parity before timing (IEEE-754 float bits, Silesia-12 lossless round-trips, ordered canonical event-stream SHA-256 across all 4 JSON documents totaling 379,558 events / 41,714 on `gsoc-2018.json`, and 7-field bit-exact `canada_bbox` parity including identical left-to-right `coord_sum` accumulation), and validates EVERY timed inner iteration's token outside `now_ns()`.
4. **Counterbalanced ABBA + 4 distributed A/A checkpoints + stability gate:** Each of the 20 declared workloads (58 variants, 928 sample rows) runs 8 counterbalanced ABBA blocks with paired whole-block bootstrap 95% CIs (4,000 resamples). Four chronologically bracketed, byte-identical Clang A/A checkpoints (`start`, `mid_lz4`, `mid_zlib`, `end`) are enforced within `±5%` point AND `±10%` 95% CI, and every variant's whole-block max/min spread is enforced `<= 1.25×`. Actual runtime `sched_getaffinity`, start/end CPU IDs, governor, and start/end frequencies are recorded in each run manifest.
5. **Runtime ISA dispatch disclosure:** `x86-64` is a compile-time baseline, not a runtime ISA ceiling: `simdjson` (active implementation recorded in `manifest.json`, e.g. `haswell`), `libdeflate`, and Rhenium `zlib.checksum` dispatch AVX2/PCLMUL kernels at runtime on capable CPUs.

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

## Summary of Measured Results (Intel Xeon Silver 4110, Core 10, Clang/LLVM 21.1.3, 8 ABBA Blocks)

Ratios are **`baseline_time / variant_time`** (`> 1.00×` faster than baseline, `< 1.00×` slower). Compressed-size deltas are reported alongside throughput on every compression workload. All 7 benchmarked Rhenium modules verified `--minimal-tcb` (**6,302/6,302** elementary obligations, `domain_step=0`, zero trap instructions).

### `x86-64-v3` (AVX2 + BMI2, Core 10, `performance` 2.55–2.98 GHz, max block spread `1.137×`)

- **4 distributed Clang A/A checkpoints:** start `0.996×` `[0.956–1.015]`, mid_lz4 `1.001×` `[0.980–1.021]`, mid_zlib `0.993×` `[0.982–1.012]`, end `0.970×` `[0.952–1.001]`
- **`decimal.f64` vs `fast_float` / `glibc_strtod`:**
  - `canada_coords` (111,126 floats): stream `23.13 ns` (`1.04×` `[1.03–1.07]` vs `fast_float_stream` `24.16 ns`, parity with `fast_float_tight` `23.15 ns`, `8.22×` vs `strtod` `190.22 ns`); tight `34.47 ns` (`0.70×` vs `fast_float_stream`, `0.67×` vs `fast_float_tight`)
  - `mesh_6dec` (100,000 floats): stream `35.70 ns` (`0.76×` `[0.75–0.78]` vs `27.24 ns`); tight `31.24 ns` (`0.87×` vs `fast_float_stream`, `0.82×` vs `fast_float_tight` `25.54 ns`)
  - `sci_mixed` (50,000 held-out scientific): stream `63.56 ns` (`0.88×` `[0.86–0.90]` vs `55.72 ns`, `4.97×` vs `strtod`); tight `80.65 ns` (`0.69×` vs `fast_float_stream`, `0.66×` vs `fast_float_tight` `52.83 ns`)
  - `long_40_80d` (25,000 40–80d): stream `92.85 ns` (**`1.80×`** `[1.76–1.83]` vs `167.32 ns`); tight `101.95 ns` (**`1.64×`** vs `fast_float_stream`, **`1.49×`** vs `fast_float_tight` `152.34 ns`)
- **`lz4` vs `liblz4` (Silesia-12):**
  - Block compress (4 MiB/file): `297.4` vs `449.0 MiB/s` (`0.66×` `[0.66–0.67]`, `+1.14%` size)
  - Block decompress: `1,292.5` vs `3,015.0 MiB/s` (`0.43×` `[0.43–0.43]`)
  - Frame compress (202.1 MiB): `286.3` vs `382.5 MiB/s` (`0.75×` `[0.75–0.75]`, `+1.32%` size)
  - Frame decompress: `992.7` vs `1,810.7 MiB/s` (`0.55×` `[0.55–0.56]`)
- **`zlib` v2 vs `libdeflate` (`-O3`) & reusable-`z_stream` `sys_zlib` (Silesia-12, 202.1 MiB):**
  - Inflate v2: `404.0 MiB/s` (**`1.68×`** vs `sys_zlib` `240.2 MiB/s`, `0.57×` `[0.57–0.57]` vs `libdeflate` `710.1 MiB/s`)
  - Deflate v2 L1 (fast): `127.1` vs `139.7 MiB/s` (`0.91×` `[0.91–0.91]`, `+8.26%` larger output)
  - Deflate v2 L6 (lazy matcher): `42.9 MiB/s` (**`2.19×`** vs `sys_zlib` `19.6 MiB/s`, `0.64×` `[0.63–0.64]` vs `libdeflate` `67.4 MiB/s`; `+1.86%` vs `libdeflate`, `+0.80%` vs `sys_zlib`)
- **`json.pull` vs `simdjson` On-Demand (`haswell`, ordered event-stream SHA-256 verified):**
  - `canada.json`: `442.3 MiB/s` (`0.89×` `[0.88–0.91]` vs `simdjson_raw` `495.1`, `0.87×` vs `simdjson_unescaped` `508.7`)
  - `canada_bbox` (RFC 7946 GeoJSON bbox, 7-field bit-exact): `381.3` vs `611.6 MiB/s` (`0.62×` `[0.62–0.64]`)
  - `gsoc-2018.json` (41,714 events): `2,472.8 MiB/s` (`0.70×` `[0.68–0.71]` vs `simdjson_raw` `3,538.7`, `1.10×` vs `simdjson_unescaped` `2,256.2`)
  - `citm_catalog.json`: `924.1 MiB/s` (`0.54×` `[0.52–0.55]` vs `simdjson_raw` `1,719.4`)
  - `twitter.json`: `725.6 MiB/s` (`0.43×` `[0.42–0.44]` vs `simdjson_raw` `1,681.6`)

### `x86-64` Compile Baseline (Core 10, `performance` 2.40–2.44 GHz, max block spread `1.091×`; Runtime Dispatch Active in `simdjson=haswell`, `libdeflate`, `zlib.checksum`)

- **4 distributed Clang A/A checkpoints:** start `1.022×` `[0.993–1.028]`, mid_lz4 `1.007×` `[0.981–1.028]`, mid_zlib `1.021×` `[0.992–1.030]`, end `1.006×` `[0.973–1.012]`
- **`decimal.f64`:** `long_40_80d` stream **`1.51×`** `[1.49–1.53]` (`113.19` vs `171.32 ns`) & tight `1.42×` vs `fast_float_stream` (`120.38` vs `161.05 ns` tight = `1.34×`); `canada_coords` stream `0.62×` (`42.31` vs `26.34 ns`) & tight `0.75×` vs stream / `0.74×` vs tight (`35.10` vs `25.92 ns`); `mesh_6dec` tight `0.85×` vs stream / `0.80×` vs tight (`32.36` vs `27.35` / `25.81 ns`); `sci_mixed` stream `0.74×` (`80.05` vs `59.52 ns`).
- **`lz4`:** block comp `0.69×` (`295.0` vs `430.6 MiB/s`, `+1.14%`), block decomp `0.47×` (`1,323.9` vs `2,811.1`), frame comp `0.74×` (`283.8` vs `383.1`, `+1.32%`), frame decomp `0.58×` (`1,010.1` vs `1,737.7`).
- **`zlib` v2:** inflate `364.6 MiB/s` (`1.52×` vs `sys_zlib` `239.2`, `0.52×` vs `libdeflate` `707.9`), L1 `0.90×` (`125.9` vs `140.2`, `+8.26%`), L6 `42.9 MiB/s` (`2.20×` vs `sys_zlib` `19.5`, `0.65×` vs `libdeflate` `66.3`, `+1.86%`).
- **`json.pull`:** `canada` `0.64×` (`307.7` vs `479.7`), `canada_bbox` `0.46×` (`274.1` vs `601.2`), `gsoc` `0.71×` vs raw (`2,439.8` vs `3,453.7`; `1.09×` vs unescaped `2,231.6`), `citm` `0.54×` (`911.6` vs `1,686.7`), `twitter` `0.45×` (`724.4` vs `1,621.4`).
