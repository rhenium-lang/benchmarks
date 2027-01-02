# `zlib-scalar` — Bitstream-Compatible Scalar `zlib 1.2.11` Benchmark

A scalar macro benchmark comparing statically verified, zero-`unsafe` Rhenium (`--no-abort-alloc --verify-translation`) against C `zlib` with **zero explicit SIMD**, **zero runtime CPU dispatch**, and **100% SHA-256 byte-for-byte deflate parity** across levels 0–9 (verified across all levels 0–9 on a representative payload plus levels 1, 6, and 9 across four deterministic synthetic corpora).

## Modules

| File | Module | Obligations (`.rhcert`) | Algorithm |
| --- | --- | ---: | --- |
| `src/zlib_checksum_scalar.rhn` | `zlib_scalar.checksum` | 211 verified | Pure scalar slice-by-8 IEEE CRC-32 (`kCrcT0..kCrcT7`) and scalar 16-byte unrolled `DO16` / `NMAX=5552` Adler-32 derived from `adler32.c` |
| `src/zlib_inflate_scalar.rhn` | `zlib_scalar.inflate` | 1,146 verified | Pure scalar RFC 1950/1951 inflate (11-bit primary Huffman LUT, 64-bit refill, 8-byte overrun copy, strict Kraft-inequality checks) |
| `src/zlib_deflate_scalar.rhn` | `zlib_scalar.deflate` | 1,504 verified | Bitstream-compatible scalar port of `zlib 1.2.11` (`deflate.c` + `trees.c`), including exact `configuration_table`, hash chain, 8×-unrolled byte-by-byte `longest_match`, and `_tr_flush_block` |

Total: **2,861/2,861** proof obligations certified in `.rhcert` files and re-checked offline by the standalone proof kernel (`rhenium-verify-cert`) with zero prover-trusted steps (`domain_step=0`).

## Source & Disassembly Audit (`make disasm-check`)

1. **Source audit:** All SIMD types (`u8x32`, `u64x2`, etc.), SIMD/CLMUL intrinsics (`vload*`, `vsad`, `vdot*`, `clmul*`, `vmovemask`, `simd_mismatch*`), `target_feature`, `cpu_has`, 64-bit SWAR match comparators (`load_le64`/`ctz64`), and `fast_encode` presets are absent from `src/*.rhn`.
2. **Fail-closed object disassembly audit (`make disasm-check`):** Disassembles every compiled object via `objdump -d --no-show-raw-insn` (failing closed if disassembly fails or yields zero instructions) and fails on any AVX/AVX2/AVX-512/CLMUL/YMM/ZMM or packed SIMD arithmetic/compare instruction in Rhenium objects. Standard `-O2` compiler-emitted baseline SSE2 stack-zeroing and bulk memory copies remain permitted and are counted transparently:
   - `zlib_checksum_scalar.o`: `insns=312`, `avx/clmul=0`, `packed_simd_arith=0`, `total_xmm=0`.
   - `zlib_deflate_scalar.o`: `insns=3856`, `avx/clmul=0`, `packed_simd_arith=0`, `total_xmm=100` (stack-array `xorps`/`movaps`/`movups` zero-initialization only).
   - `zlib_inflate_scalar.o`: `insns=3974`, `avx/clmul=0`, `packed_simd_arith=0`, `total_xmm=79` (bulk `movdqu`/`movups`/`movaps` copies and two `movq`+`pshufd $0x44` 128-bit RLE fill splats).
3. **Installed system C `libz.so.1.2.11` audit:** Inspected `/usr/lib64/libz.so.1.2.11` (`zlib-1.2.11-41.el9.x86_64`, built Oct 30, 2023, ELF Build ID `bbfe130d201e36d9bd08bcfac1e05e7ae2bec96c`) via `objdump -d`:
   - **0** `pclmul`/`ymm`/`zmm` instructions across the entire library.
   - `crc32_z` is scalar slice-by-4 (8× unrolled = 32 B/iter; 4 KiB active table on little-endian x86-64 out of 8 endian-paired tables in static storage).
   - `adler32_z` is scalar `DO16` (`NMAX=5552`, 16 B/iter).
   - `longest_match` is scalar 8×-unrolled byte-by-byte comparison (`movzbl`/`cmp`/`jne`).
   - Baseline XMM instructions appear outside the checksum/match-search kernels (75 total: struct zeroing/copies, three SSE4.1 `pminud` instructions, and one `psubd`).
4. **Optional `ZLIB_SRC` audit:** When compiling upstream C `zlib` from source with standard `clang -O2 -march=x86-64 -mtune=generic`, `make disasm-check` audits all 10 C objects too. Note that Clang's standard `-O2` loop vectorizer auto-vectorizes C `zlib`'s `slide_hash` loop using SSE2 (`pcmpgtd`/`packssdw`/`psubusw`) while keeping `longest_match`, `adler32`, and `crc32` scalar—mirroring standard `-O2` compiler behavior on Rhenium. Pass `NO_VECTORIZE=1` (`-fno-vectorize -fno-slp-vectorize`) if you wish to suppress C loop/SLP vectorization explicitly (enforced by `disasm-check` when `NO_VECTORIZE=1`).

## Build, Verify, and Run

```bash
# Quick parity check (compiles, verifies 3 .rhcert proofs with domain_step=0, runs fail-closed disasm-check, 1 timed iteration)
make check

# Full benchmark (Phase 1 full L0..9 + 12/12 parity; Phase 2: 3 warmup + 15 alternating timed iterations)
make bench

# Same-LLVM-backend static C baseline: compile upstream C zlib from source with clang -O2
make bench CC=clang ZLIB_SRC=/path/to/zlib

# Optional strict non-vectorized C source baseline
make bench CC=clang ZLIB_SRC=/path/to/zlib NO_VECTORIZE=1
```

Override iteration count via `BENCH_ITERS=25 ./build/bench_zlib_scalar`. Configuration changes (`RHENIUMC`, `RHN_FLAGS`, `CC`, `CFLAGS`, `ZLIB_SRC`, `NO_VECTORIZE`) are tracked via `build/.build-config` and trigger automatic rebuilds.

---

## Measured Results — Same-Compiler Static Baseline (Clang 21.1.3 `-O2 -march=x86-64`, `zlib 1.3.1.2-audit`)

*Note: The same-compiler static `zlib 1.3.1.2-audit` table below was captured on commit `37be2cf` with `RHN_FLAGS="-O2 -g --mcpu=x86-64 --no-abort-alloc --verify-translation"` (default `Makefile` uses `--mcpu=generic`) and was not re-measured at `rhenium@5037ee9fd8`. Since `37be2cf`, both `adler32_block_scalar`'s inner 16-byte loop (refactored into a 16-iteration `for` loop on local `u64` accumulators for `domain_step=0` proof-kernel verification) and compiler codegen for `zlib_deflate_scalar.o` (`3,775 → 3,856` instructions, `64 → 100` XMM) and `zlib_inflate_scalar.o` (`3,817 → 3,974` instructions, `71 → 79` XMM) changed (`zlib_checksum_scalar.o` remained at `312` total instructions, `0` XMM). All 3 modules pass `make check` at `rhenium@5037ee9fd8` (`2,861/2,861` obligations, `domain_step=0`, L0..9 + 12/12 SHA-256 byte-exact). See the updated system `-lz` table below for fresh 15-iteration timings at `rhenium@5037ee9fd8`.*

**Host:** Linux x86-64, Intel Xeon Silver 4110 @ 2.10 GHz (pinned to logical CPU 11).  
**Rhenium:** `rheniumc` (LLVM 21.1 backend, `/usr/lib64/libLLVM.so.21.1`), `-O2 -g --mcpu=x86-64 --no-abort-alloc --verify-translation`.  
**C baseline:** Static `zlib 1.3.1.2-audit` (`ZLIB_SRC`) compiled with `clang 21.1.3 -O2 -march=x86-64 -mtune=generic` on the exact same `/usr/lib64/libLLVM.so.21.1`.  
**Trials:** Phase 1 validates all checksums + L0..9 + all 12 `(corpus, level)` SHA-256 digests and round-trip decodes before timing starts. Phase 2 runs 3 warmup + 15 alternating timed iterations (`Rhenium/C`, then `C/Rhenium`), reporting median throughput (MiB/s), median/p95 latency, **runtime ratio (`< 1.00×` faster)**, and **throughput ratio (`> 1.00×` faster)**.

### Checksums (4.00 MiB Synthetic Photo-Like Buffer)

| Kernel | Rhenium Scalar | Clang 21 `zlib 1.3.1.2-audit` | Runtime Ratio (`<1×` faster) | Throughput Ratio (`>1×` faster) | Match |
| --- | --- | --- | :---: | :---: | :---: |
| Adler-32 (scalar `DO16`) | 1,790.7 MiB/s (2.23 / 2.41 ms) | 1,770.7 MiB/s (2.26 / 2.41 ms) | **0.99×** | **1.01×** | `cbaa356e` |
| CRC-32 (slice-by-8 vs. 5-way braided)* | 1,374.4 MiB/s (2.91 / 3.04 ms) | 2,936.9 MiB/s (1.36 / 1.37 ms) | **2.14×** | **0.47×** | `0cdeab8b` |

*\*Algorithmic difference: `zlib 1.3.1.2-audit` uses 5-way braided CRC-32 whereas Rhenium uses scalar slice-by-8; neither uses PCLMUL or SIMD.*

### Deflate & Inflate Across 4 Synthetic Corpora × Levels 1, 6, 9

All 12 `(corpus, level)` compressed bitstreams (plus all levels L0..9 on a 128 KiB synthetic text payload) were verified **100% SHA-256 byte-for-byte identical** to C `zlib` in Phase 1 before timing began.

| Synthetic Corpus (Raw) | Lvl | Op | Rhenium Scalar (med / p95) | Clang 21 `zlib 1.3.1.2-audit` (med / p95) | Runtime Ratio | Tput Ratio | Compressed Size (% Raw) | SHA-256 Prefix |
| --- | :-: | --- | --- | --- | :-: | :-: | ---: | --- |
| `text-code` (1.00 MiB) | L1 | Deflate | 139.7 MiB/s (7.16 / 7.43 ms) | 131.7 MiB/s (7.59 / 7.85 ms) | 0.94× | 1.06× | 213,020 B (20.32%) | `54ab23ca87827991` |
| `text-code` (1.00 MiB) | L1 | Inflate | 325.5 MiB/s (3.07 / 3.25 ms) | 264.3 MiB/s (3.78 / 4.15 ms) | 0.81× | 1.23× | — | — |
| `text-code` (1.00 MiB) | L6 | Deflate | 38.2 MiB/s (26.18 / 27.17 ms) | 41.5 MiB/s (24.10 / 24.65 ms) | 1.09× | 0.92× | 148,572 B (14.17%) | `e36f29779e1a133a` |
| `text-code` (1.00 MiB) | L6 | Inflate | 498.4 MiB/s (2.01 / 2.19 ms) | 377.9 MiB/s (2.65 / 2.85 ms) | 0.76× | 1.32× | — | — |
| `text-code` (1.00 MiB) | L9 | Deflate | 18.2 MiB/s (54.81 / 56.38 ms) | 19.6 MiB/s (50.95 / 52.56 ms) | 1.08× | 0.93× | 142,323 B (13.57%) | `934b9849f4eb3143` |
| `text-code` (1.00 MiB) | L9 | Inflate | 488.1 MiB/s (2.05 / 2.28 ms) | 380.6 MiB/s (2.63 / 2.70 ms) | 0.78× | 1.28× | — | — |
| `binary-elf` (1.00 MiB) | L1 | Deflate | 85.2 MiB/s (11.74 / 12.16 ms) | 79.9 MiB/s (12.51 / 12.84 ms) | 0.94× | 1.07× | 332,170 B (31.68%) | `9841182faf8916b8` |
| `binary-elf` (1.00 MiB) | L1 | Inflate | 272.7 MiB/s (3.67 / 3.82 ms) | 222.1 MiB/s (4.50 / 4.70 ms) | 0.82× | 1.23× | — | — |
| `binary-elf` (1.00 MiB) | L6 | Deflate | 18.8 MiB/s (53.26 / 55.83 ms) | 20.8 MiB/s (48.19 / 49.57 ms) | 1.11× | 0.90× | 304,092 B (29.00%) | `95bcb94986b09850` |
| `binary-elf` (1.00 MiB) | L6 | Inflate | 318.8 MiB/s (3.14 / 3.27 ms) | 259.4 MiB/s (3.86 / 3.97 ms) | 0.81× | 1.23× | — | — |
| `binary-elf` (1.00 MiB) | L9 | Deflate | 1.6 MiB/s (627.13 / 655.38 ms) | 1.8 MiB/s (546.70 / 576.86 ms) | 1.15× | 0.87× | 296,306 B (28.26%) | `3725e8a7f28b387c` |
| `binary-elf` (1.00 MiB) | L9 | Inflate | 334.2 MiB/s (2.99 / 3.32 ms) | 266.4 MiB/s (3.75 / 3.99 ms) | 0.80× | 1.25× | — | — |
| `photo-rgba` (2.00 MiB) | L1 | Deflate | 42.1 MiB/s (47.48 / 48.93 ms) | 42.8 MiB/s (46.72 / 47.63 ms) | 1.02× | 0.98× | 1,160,024 B (55.31%) | `ca2669a960038749` |
| `photo-rgba` (2.00 MiB) | L1 | Inflate | 183.6 MiB/s (10.89 / 11.92 ms) | 160.4 MiB/s (12.47 / 12.82 ms) | 0.87× | 1.14× | — | — |
| `photo-rgba` (2.00 MiB) | L6 | Deflate | 21.3 MiB/s (93.75 / 96.59 ms) | 21.9 MiB/s (91.26 / 93.65 ms) | 1.03× | 0.97× | 1,112,256 B (53.04%) | `0ee893900ff25950` |
| `photo-rgba` (2.00 MiB) | L6 | Inflate | 166.2 MiB/s (12.03 / 12.65 ms) | 159.3 MiB/s (12.55 / 12.95 ms) | 0.96× | 1.04× | — | — |
| `photo-rgba` (2.00 MiB) | L9 | Deflate | 20.8 MiB/s (95.97 / 97.46 ms) | 21.5 MiB/s (92.83 / 97.05 ms) | 1.03× | 0.97× | 1,110,927 B (52.97%) | `8018a2031b750d30` |
| `photo-rgba` (2.00 MiB) | L9 | Inflate | 166.6 MiB/s (12.01 / 12.26 ms) | 155.2 MiB/s (12.88 / 13.28 ms) | 0.93× | 1.07× | — | — |
| `compressible` (2.00 MiB) | L1 | Deflate | 293.7 MiB/s (6.81 / 7.10 ms) | 272.6 MiB/s (7.34 / 7.64 ms) | 0.93× | 1.08× | 197,728 B (9.43%) | `8c7e86bdb644549a` |
| `compressible` (2.00 MiB) | L1 | Inflate | 703.3 MiB/s (2.84 / 3.06 ms) | 543.6 MiB/s (3.68 / 3.78 ms) | 0.77× | 1.29× | — | — |
| `compressible` (2.00 MiB) | L6 | Deflate | 75.1 MiB/s (26.61 / 27.24 ms) | 79.9 MiB/s (25.02 / 25.50 ms) | 1.06× | 0.94× | 132,935 B (6.34%) | `0bb511d9ab7f5e94` |
| `compressible` (2.00 MiB) | L6 | Inflate | 857.9 MiB/s (2.33 / 2.42 ms) | 634.4 MiB/s (3.15 / 3.23 ms) | 0.74× | 1.35× | — | — |
| `compressible` (2.00 MiB) | L9 | Deflate | 19.1 MiB/s (104.75 / 107.66 ms) | 21.1 MiB/s (94.60 / 101.73 ms) | 1.11× | 0.90× | 123,708 B (5.90%) | `045115fc6b3412ef` |
| `compressible` (2.00 MiB) | L9 | Inflate | 745.5 MiB/s (2.68 / 2.74 ms) | 554.1 MiB/s (3.61 / 3.72 ms) | 0.74× | 1.35× | — | — |

Summary vs. same-compiler Clang 21 `zlib 1.3.1.2-audit`:
- **Adler-32 (scalar `DO16`):** **0.99× runtime / 1.01× throughput** (approximately equal throughput once both sides share Clang 21 `-O2 -march=x86-64`).
- **CRC-32:** **2.14× runtime / 0.47× throughput** (`zlib 1.3.1.2-audit` uses 5-way braided CRC-32 vs. Rhenium's slice-by-8).
- **Deflate:** L1 **0.93×–1.02×** runtime (`0.98×–1.08×` throughput), L6 **1.03×–1.11×** runtime (`0.90×–0.97×` throughput), L9 **1.03×–1.15×** runtime (`0.87×–0.97×` throughput).
- **Inflate:** **0.74×–0.96×** runtime (`1.04×–1.35×` throughput) — algorithmic (11-bit primary Huffman LUT in Rhenium vs. 9-bit table in `zlib`), not a compiler-proof claim.

---

## Reference Results — Default System `-lz` (`zlib-1.2.11-41.el9.x86_64`, `rhenium@5037ee9fd8`)

Measured at `rhenium@5037ee9fd8` on Core 10 with default `-lz` (dynamically linked host `zlib-1.2.11-41.el9.x86_64`, Build ID `bbfe130d201e36d9bd08bcfac1e05e7ae2bec96c`, compiled with the distro toolchain rather than Clang 21; default `RHN_FLAGS="-O2 -g --mcpu=generic --no-abort-alloc --verify-translation"`, 3 warmup + 15 alternating iterations):

| Operation | Rhenium Scalar | System C `zlib 1.2.11` | Throughput Ratio (Rhn/C) | Note |
| --- | ---: | ---: | :---: | --- |
| Adler-32 (scalar `DO16`, 4 MiB) | 1,917.7 MiB/s | 2,411.5 MiB/s | 0.80× | Conflates distro compiler vs. Clang 21 (see same-Clang-21 comparison above) |
| CRC-32 (4 MiB) | 1,451.0 MiB/s | 1,054.9 MiB/s | 1.38× | Scalar slice-by-8 (Rhenium) vs. scalar slice-by-4 (C `zlib 1.2.11`) |
| Deflate L1 (4 corpora) | 45.4 – 324.0 MiB/s | 39.5 – 184.5 MiB/s | 1.15× – 1.76× | 4/4 SHA-256 byte-exact |
| Deflate L6 (4 corpora) | 18.6 – 70.2 MiB/s | 20.4 – 68.6 MiB/s | 0.91× – 1.02× | 4/4 SHA-256 byte-exact |
| Deflate L9 (4 corpora) | 1.6 – 21.1 MiB/s | 1.9 – 20.9 MiB/s | 0.84× – 1.01× | 4/4 SHA-256 byte-exact |
| Inflate (12 streams) | 166.2 – 883.9 MiB/s | 155.0 – 718.0 MiB/s | 1.07× – 1.23× | Scalar 11-bit LUT vs. 9-bit `inffast.c` |

## Caveats & Structural Differences

These results compare two concrete implementations on deterministic synthetic workloads; they do **not** attempt to isolate language or verifier overhead from the structural differences listed below:

1. **One-shot contiguous buffer vs. streaming `z_stream`:** Rhenium operates directly on contiguous `src`/`dst` slices without copying input through `zlib`'s 64 KiB sliding `window[]` (`fill_window` + `memcpy`). C `compress2`/`uncompress` invoke `z_stream` initialization, sliding-window buffering, and teardown internally.
2. **Hash-table element width (`u32` vs. `u16` + `slide_hash`):** Rhenium stores absolute offsets in `u32[32768]` `head`/`prev` tables (256 KiB total) rather than `u16[32768]` window-relative offsets (128 KiB total) shifted by `slide_hash` every 32 KiB.
3. **Bit-buffer flush width, code reversal, and block metadata:** Rhenium flushes 32 bits (`store_le32`) in `emit_compressed_tokens` (vs. `zlib`'s 16-bit `put_short`), reverses Huffman codes via `bitreverse32` (vs. `zlib`'s `bi_reverse` loop), and omits `zlib`'s optional `detect_data_type` scan in `_tr_flush_block` (which does not affect the output bitstream).
4. **Compiler, zlib version & linkage:** Default `make bench` links dynamically against the host's installed `libz`, while Rhenium links statically via LLVM. Pass `ZLIB_SRC=/path/to/zlib CC=clang` to build C `zlib` statically with the exact same Clang backend and flags (as in the Clang 21 table above).
5. **Adler-32:** Both implementations execute the scalar `DO16` / `NMAX=5552` loop (`u64` accumulators in Rhenium vs. `unsigned long` in C `zlib`), reaching `0.99×` runtime (`1.01×` throughput) when compiled with identical Clang 21 `-O2 -march=x86-64`.
6. **CRC-32:** Rhenium uses scalar slice-by-8 (8 KiB table); C `zlib 1.2.11` uses scalar slice-by-4 (4 KiB active table on LE), while `zlib 1.3.x` uses 5-way braided CRC-32 (Rhenium takes `2.14×` its runtime / `0.47×` its throughput). All variants are pure scalar.
7. **Inflate:** `zlib_inflate_scalar.rhn` is a pure-scalar variant of `rhenium-lang/libs/zlib/zlib_inflate.rhn`, using an 11-bit primary Huffman LUT, 64-bit refill, and 8-byte overrun copies (whereas C `zlib` uses a streaming 9-bit 2-level table in `inffast.c`).

## License & Attribution

Original Rhenium code and benchmark harnesses are dual-licensed under [Apache-2.0](../LICENSE-APACHE) or [MIT](../LICENSE-MIT), at your option. The scalar modules in `src/` retain the upstream `zlib` and `libdeflate` copyright and license notices in [`../THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md).
