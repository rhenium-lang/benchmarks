// SPDX-License-Identifier: Apache-2.0 OR MIT
// Pure scalar Rhenium zlib 1.2.11 port vs. C zlib 1.2.11 macro benchmark.
//
// Two-phase methodology:
//   Phase 1 (Validation — completes BEFORE any timed iteration runs):
//     1. Exact CRC-32 and Adler-32 parity on the 4 MiB checksum buffer & all 4 synthetic corpora.
//     2. 100% SHA-256 byte-for-byte deflate parity across ALL levels 0..9 on a mixed payload.
//     3. 100% SHA-256 byte-for-byte deflate parity across all 12 (corpus x level) streams.
//     4. Round-trip decompression parity on prefilled destination buffers for both decoders.
//   Phase 2 (Timing):
//     - Warmed up (3 warmup runs per operation).
//     - Alternating execution order (Rhenium/C on even iterations, C/Rhenium on odd iterations)
//       for EVERY operation (checksums, deflate, and inflate) to cancel frequency/thermal drift.
//     - Reports median and p95 (lower order statistic: sorted[floor((n - 1) * 0.95)]).
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>

#include "zlib_checksum_scalar.h"
#include "zlib_deflate_scalar.h"
#include "zlib_inflate_scalar.h"

#ifndef BENCH_C_ZLIB_DESC
#define BENCH_C_ZLIB_DESC "system C libz"
#endif

#ifndef BENCH_RHN_FLAGS_DESC
#define BENCH_RHN_FLAGS_DESC "-O2 --mcpu=generic --no-abort-alloc --verify-translation"
#endif

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "CHECK FAILED at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            exit(1);                                                             \
        }                                                                        \
    } while (0)

static double now_sec(void) {
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int cmp_double(const void* a, const void* b) {
    double da = *(const double*)a;
    double db = *(const double*)b;
    return (da > db) - (da < db);
}

typedef struct {
    double median;
    double p95;
} BenchStats;

// Lower order-statistic estimator: p95 = sorted[floor((n - 1) * 0.95)].
static BenchStats compute_stats(double* samples, int n) {
    qsort(samples, (size_t)n, sizeof(double), cmp_double);
    BenchStats st;
    st.median = (n % 2 == 1) ? samples[n / 2] : 0.5 * (samples[n / 2 - 1] + samples[n / 2]);
    int p95_idx = (int)((double)(n - 1) * 0.95);
    if (p95_idx < 0) p95_idx = 0;
    if (p95_idx >= n) p95_idx = n - 1;
    st.p95 = samples[p95_idx];
    return st;
}

static uint32_t xorshift32(uint32_t* s) {
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

// Compact FIPS 180-4 SHA-256 for self-contained byte-for-byte parity verification.
static void sha256_hex(const uint8_t* data, size_t len, char out_hex[65]) {
    static const uint32_t k[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t h[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    uint64_t bit_len = (uint64_t)len * 8u;
    size_t total_blocks = (len + 9 + 63) / 64;
    for (size_t blk = 0; blk < total_blocks; blk++) {
        uint8_t chunk[64];
        memset(chunk, 0, 64);
        size_t off = blk * 64;
        for (size_t i = 0; i < 64; i++) {
            size_t idx = off + i;
            if (idx < len) chunk[i] = data[idx];
            else if (idx == len) chunk[i] = 0x80u;
        }
        if (blk + 1 == total_blocks) {
            for (int i = 0; i < 8; i++) chunk[56 + i] = (uint8_t)(bit_len >> (56 - i * 8));
        }
        uint32_t w[64];
        for (int i = 0; i < 16; i++) {
            w[i] = ((uint32_t)chunk[i*4]<<24)|((uint32_t)chunk[i*4+1]<<16)|((uint32_t)chunk[i*4+2]<<8)|chunk[i*4+3];
        }
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = ((w[i-15]>>7)|(w[i-15]<<25)) ^ ((w[i-15]>>18)|(w[i-15]<<14)) ^ (w[i-15]>>3);
            uint32_t s1 = ((w[i-2]>>17)|(w[i-2]<<15)) ^ ((w[i-2]>>19)|(w[i-2]<<13)) ^ (w[i-2]>>10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t S1 = ((e>>6)|(e<<26)) ^ ((e>>11)|(e<<21)) ^ ((e>>25)|(e<<7));
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            uint32_t S0 = ((a>>2)|(a<<30)) ^ ((a>>13)|(a<<19)) ^ ((a>>22)|(a<<10));
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    for (int i = 0; i < 8; i++) sprintf(out_hex + i * 8, "%08x", h[i]);
    out_hex[64] = '\0';
}

// ---------------------------------------------------------------------------
// Deterministic synthetic benchmark corpora (4 distinct data profiles)
// ---------------------------------------------------------------------------

// 1. Synthetic text-like code/JSON/log stream (1.00 MiB)
static void gen_corpus_text(uint8_t* dst, size_t len) {
    static const char* const kVerbs[] = {
        "validate", "compress", "schedule", "dispatch", "encode", "decode",
        "serialize", "rebalance", "allocate", "checkpoint", "verify", "commit"
    };
    static const char* const kNouns[] = {
        "window_state", "hash_chain", "huffman_tree", "bit_writer", "stream_header",
        "scanline_row", "proof_obligations", "ring_buffer", "checksum_acc", "block_frame"
    };
    static const char* const kStatus[] = { "OK", "RETRY", "CACHED", "FLUSH", "FINAL", "PARTIAL" };
    uint32_t rng = 0x13579BDFu;
    size_t pos = 0;
    uint32_t seq = 1;
    while (pos < len) {
        char line[256];
        uint32_t r = xorshift32(&rng);
        int n = 0;
        if ((seq & 7u) == 0) {
            n = snprintf(
                line, sizeof(line),
                "// block=%06u component=%s_%02u invariant: pos <= limit && count <= %u\n",
                seq, kNouns[r % 10], (r >> 8) & 31u, 1024u + (r & 4095u)
            );
        } else if ((seq & 3u) == 1) {
            n = snprintf(
                line, sizeof(line),
                "{\"id\":%u,\"op\":\"%s\",\"target\":\"%s\",\"status\":\"%s\",\"bytes\":%u,\"crc\":\"%08x\"}\n",
                seq, kVerbs[r % 12], kNouns[(r >> 4) % 10], kStatus[(r >> 9) % 6],
                64u + (r & 16383u), xorshift32(&rng)
            );
        } else {
            n = snprintf(
                line, sizeof(line),
                "if (%s(ctx, &%s[%u], %u) != STATUS_%s) { return err_code_%u; }\n",
                kVerbs[r % 12], kNouns[(r >> 5) % 10], (r >> 11) & 255u,
                (r >> 19) & 1023u, kStatus[(r >> 2) % 6], (r >> 13) & 15u
            );
        }
        if (n <= 0) break;
        size_t take = ((size_t)n <= len - pos) ? (size_t)n : (len - pos);
        memcpy(dst + pos, line, take);
        pos += take;
        seq++;
    }
}

// 2. Synthetic executable/table binary-like data (1.00 MiB)
static void gen_corpus_binary(uint8_t* dst, size_t len) {
    uint32_t rng = 0x2468ACE1u;
    static const uint8_t kPrologue[16] = {
        0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56,
        0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x83, 0xec
    };
    static const uint8_t kEpilogue[12] = {
        0x48, 0x83, 0xc4, 0x28, 0x5b, 0x41, 0x5c, 0x41,
        0x5d, 0x41, 0x5e, 0xc3
    };
    size_t pos = 0;
    uint32_t sym = 0;
    while (pos < len) {
        uint32_t r = xorshift32(&rng);
        size_t rem = len - pos;
        if ((r & 15u) == 0 && rem >= 16) {
            memcpy(dst + pos, kPrologue, 16);
            pos += 16;
        } else if ((r & 15u) == 1 && rem >= 12) {
            memcpy(dst + pos, kEpilogue, 12);
            pos += 12;
        } else if ((r & 7u) == 2 && rem >= 32) {
            uint32_t addr = 0x00400000u + (sym * 64u);
            uint32_t size = 16u + (r & 0x3f0u);
            memset(dst + pos, 0, 32);
            dst[pos + 0] = (uint8_t)(addr & 0xff);
            dst[pos + 1] = (uint8_t)((addr >> 8) & 0xff);
            dst[pos + 2] = (uint8_t)((addr >> 16) & 0xff);
            dst[pos + 3] = (uint8_t)((addr >> 24) & 0xff);
            dst[pos + 8] = (uint8_t)(size & 0xff);
            dst[pos + 9] = (uint8_t)((size >> 8) & 0xff);
            dst[pos + 16] = (uint8_t)(r & 7u);
            dst[pos + 24] = (uint8_t)((r >> 8) & 0xff);
            dst[pos + 25] = (uint8_t)((r >> 16) & 0xff);
            pos += 32;
            sym++;
        } else if ((r & 31u) == 3 && rem >= 24) {
            char tag[24];
            int n = snprintf(tag, sizeof(tag), "sym_fn_%04u_handler", sym & 0x1ffu);
            memset(dst + pos, 0, 24);
            if (n > 0) memcpy(dst + pos, tag, (size_t)(n < 24 ? n : 24));
            pos += 24;
            sym++;
        } else {
            dst[pos++] = ((r & 3u) == 0)
                ? (uint8_t)((r >> 8) & 0xffu)
                : (uint8_t)(((r >> 4) & 0x3fu) | (((r >> 16) & 1u) ? 0x40u : 0x00u));
        }
    }
}

// 3. Synthetic photo-like RGBA8 image payload (2.00 MiB = 1024x512x4)
static void gen_corpus_photo(uint8_t* dst, size_t len) {
    const uint32_t W = 1024;
    const uint32_t H = (uint32_t)(len / ((size_t)W * 4));
    uint32_t rng = 0x9E3779B9u;
    for (uint32_t y = 0; y < H; y++) {
        for (uint32_t x = 0; x < W; x++) {
            uint32_t rv = xorshift32(&rng);
            int noise = (int)(rv & 7u) - 3;
            int r = (int)((x * 220u) / W) + ((y / 64u) % 2u == 0 ? 20 : 0) + noise;
            int g = (int)((y * 220u) / H) + (((x + y) / 96u) % 3u == 0 ? 18 : 0) + noise;
            int b = (int)(((x ^ y) & 127u) + 64u) + noise;
            int dx = (int)x - (int)(W / 2);
            int dy = (int)y - (int)(H / 2);
            if (dx * dx + dy * dy < (int)((H / 3) * (H / 3))) {
                r = 240 - (dx + dy) / 6;
                g = 120 + (dx - dy) / 8;
                b = 60 + dy / 6;
            }
            if (y < 64) { r = 32; g = 44; b = 64; }
            if (r < 0) r = 0;
            if (r > 255) r = 255;
            if (g < 0) g = 0;
            if (g > 255) g = 255;
            if (b < 0) b = 0;
            if (b > 255) b = 255;
            size_t off = ((size_t)y * W + x) * 4;
            dst[off + 0] = (uint8_t)r;
            dst[off + 1] = (uint8_t)g;
            dst[off + 2] = (uint8_t)b;
            dst[off + 3] = 255;
        }
    }
}

// 4. Synthetic high-redundancy telemetry records (2.00 MiB)
static void gen_corpus_compressible(uint8_t* dst, size_t len) {
    uint32_t rng = 0xCAFE1234u;
    size_t pos = 0;
    uint32_t tick = 0;
    while (pos < len) {
        char rec[192];
        uint32_t r = xorshift32(&rng);
        int n = snprintf(
            rec, sizeof(rec),
            "2026-12-31T00:%02u:%02uZ host=node-%02u region=us-east-1 service=telemetry-ingest "
            "metric=latency_us p50=%u p95=%u p99=%u status=healthy\n",
            (tick / 60u) % 60u, tick % 60u, (tick % 8u) + 1u,
            120u + (r & 15u), 240u + ((r >> 4) & 31u), 480u + ((r >> 9) & 63u)
        );
        if (n <= 0) break;
        size_t take = ((size_t)n <= len - pos) ? (size_t)n : (len - pos);
        memcpy(dst + pos, rec, take);
        pos += take;
        tick++;
    }
}

static int parse_iters(const char* env_val, int def_val) {
    if (!env_val || env_val[0] == '\0') return def_val;
    errno = 0;
    char* end = NULL;
    long v = strtol(env_val, &end, 10);
    if (errno != 0 || end == env_val || *end != '\0' || v < 1) {
        fprintf(stderr, "Invalid BENCH_ITERS='%s'\n", env_val);
        exit(1);
    }
    return (v > 64) ? 64 : (int)v;
}

typedef struct {
    const char* name;
    size_t len;
    void (*gen)(uint8_t*, size_t);
} CorpusSpec;

typedef struct {
    uint8_t* src;
    size_t raw_len;
    size_t zbound;
    uint8_t* c_z[3];
    size_t c_clen[3];
    char sha[3][65];
} PreparedCorpus;

int main(void) {
    const int n_iters = parse_iters(getenv("BENCH_ITERS"), 15);
    const int n_warmup = (n_iters >= 3) ? 3 : 1;

    static const CorpusSpec kCorpora[] = {
        { "text-code",    1024u * 1024u,      gen_corpus_text },
        { "binary-elf",   1024u * 1024u,      gen_corpus_binary },
        { "photo-rgba",   2u * 1024u * 1024u, gen_corpus_photo },
        { "compressible", 2u * 1024u * 1024u, gen_corpus_compressible },
    };
    static const int kLevels[3] = { 1, 6, 9 };
    const size_t n_corpora = sizeof(kCorpora) / sizeof(kCorpora[0]);

    printf("=== Pure-Scalar Rhenium zlib 1.2.11 Port vs. C zlib %s ===\n", zlibVersion());
    printf("C baseline : %s\n", BENCH_C_ZLIB_DESC);
    printf("Rhenium    : rheniumc %s (scalar algorithms, zero explicit SIMD / CPU dispatch)\n",
           BENCH_RHN_FLAGS_DESC);
    printf("Workloads  : 4 deterministic synthetic corpora (text-like, binary-like, photo-like, telemetry-like)\n");
    printf("Methodology: Phase 1 verifies ALL checksum & SHA-256 parity before any timing starts;\n");
    printf("             Phase 2 runs %d warmup + %d alternating timed iterations (median, p95 = sorted[floor((n-1)*0.95)]).\n",
           n_warmup, n_iters);

    // -----------------------------------------------------------------------
    // PHASE 1: Complete Validation Before Any Timing Starts
    // -----------------------------------------------------------------------
    const size_t ck_len = 4u * 1024u * 1024u;
    uint8_t* ck_buf = (uint8_t*)malloc(ck_len);
    CHECK(ck_buf != NULL);
    gen_corpus_photo(ck_buf, ck_len);

    const uLong crc0 = crc32(0L, Z_NULL, 0);
    const uLong adl0 = adler32(0L, Z_NULL, 0);
    const uint32_t expected_crc = (uint32_t)crc32(crc0, ck_buf, (uInt)ck_len);
    const uint32_t expected_adl = (uint32_t)adler32(adl0, ck_buf, (uInt)ck_len);
    CHECK(rhn_scalar_crc32(ck_buf, ck_len) == expected_crc);
    CHECK(rhn_scalar_adler32(ck_buf, ck_len) == expected_adl);

    // All-level 0..9 SHA-256 parity check on a 128 KiB synthetic text payload
    {
        const size_t all_lvl_len = 128u * 1024u;
        uint8_t* sample = (uint8_t*)malloc(all_lvl_len);
        size_t sbound = rhn_scalar_zlib_compress_bound(all_lvl_len);
        uint8_t* rz = (uint8_t*)malloc(sbound);
        uint8_t* cz = (uint8_t*)malloc(sbound);
        uint8_t* dec = (uint8_t*)malloc(all_lvl_len);
        CHECK(sample && rz && cz && dec && sbound > 0);
        gen_corpus_text(sample, all_lvl_len);
        for (int lvl = 0; lvl <= 9; lvl++) {
            int64_t rn = rhn_scalar_zlib_compress(sample, all_lvl_len, rz, sbound, (uint8_t)lvl);
            CHECK(rn > 0);
            uLongf cn = (uLongf)sbound;
            CHECK(compress2(cz, &cn, sample, (uLong)all_lvl_len, lvl) == Z_OK);
            char rsha[65], csha[65];
            sha256_hex(rz, (size_t)rn, rsha);
            sha256_hex(cz, (size_t)cn, csha);
            CHECK((size_t)rn == (size_t)cn && memcmp(rz, cz, (size_t)cn) == 0 && strcmp(rsha, csha) == 0);
            memset(dec, 0xA5, all_lvl_len);
            CHECK(rhn_scalar_zlib_decompress(cz, (size_t)cn, dec, all_lvl_len) == (int64_t)all_lvl_len);
            CHECK(memcmp(dec, sample, all_lvl_len) == 0);
        }
        free(dec);
        free(cz);
        free(rz);
        free(sample);
    }

    // Prepare and validate all 4 corpora x {L1, L6, L9} BEFORE any timing runs
    PreparedCorpus prepared[4];
    int parity_checks = 0;
    for (size_t ci = 0; ci < n_corpora; ci++) {
        const size_t raw_len = kCorpora[ci].len;
        const size_t zbound = rhn_scalar_zlib_compress_bound(raw_len);
        CHECK(zbound > 0);
        prepared[ci].src = (uint8_t*)malloc(raw_len);
        prepared[ci].raw_len = raw_len;
        prepared[ci].zbound = zbound;
        CHECK(prepared[ci].src != NULL);
        kCorpora[ci].gen(prepared[ci].src, raw_len);

        CHECK(rhn_scalar_crc32(prepared[ci].src, raw_len) == (uint32_t)crc32(crc0, prepared[ci].src, (uInt)raw_len));
        CHECK(rhn_scalar_adler32(prepared[ci].src, raw_len) == (uint32_t)adler32(adl0, prepared[ci].src, (uInt)raw_len));

        uint8_t* rhn_z = (uint8_t*)malloc(zbound);
        uint8_t* dec = (uint8_t*)malloc(raw_len);
        CHECK(rhn_z && dec);

        for (size_t li = 0; li < 3; li++) {
            int lvl = kLevels[li];
            prepared[ci].c_z[li] = (uint8_t*)malloc(zbound);
            CHECK(prepared[ci].c_z[li] != NULL);

            int64_t rhn_clen = rhn_scalar_zlib_compress(prepared[ci].src, raw_len, rhn_z, zbound, (uint8_t)lvl);
            CHECK(rhn_clen > 0);
            uLongf c_clen = (uLongf)zbound;
            CHECK(compress2(prepared[ci].c_z[li], &c_clen, prepared[ci].src, (uLong)raw_len, lvl) == Z_OK);

            char rhn_sha[65], c_sha[65];
            sha256_hex(rhn_z, (size_t)rhn_clen, rhn_sha);
            sha256_hex(prepared[ci].c_z[li], (size_t)c_clen, c_sha);
            if ((size_t)rhn_clen != (size_t)c_clen ||
                memcmp(rhn_z, prepared[ci].c_z[li], (size_t)c_clen) != 0 ||
                strcmp(rhn_sha, c_sha) != 0) {
                fprintf(stderr,
                        "SHA-256 PARITY MISMATCH on corpus=%s L%d: rhn=%lld B (%s) vs C=%lu B (%s)\n",
                        kCorpora[ci].name, lvl, (long long)rhn_clen, rhn_sha, (unsigned long)c_clen, c_sha);
                exit(1);
            }
            prepared[ci].c_clen[li] = (size_t)c_clen;
            memcpy(prepared[ci].sha[li], c_sha, 65);
            parity_checks++;

            // Verify both decoders round-trip identically on prefilled buffers
            memset(dec, 0xA5, raw_len);
            CHECK(rhn_scalar_zlib_decompress(prepared[ci].c_z[li], (size_t)c_clen, dec, raw_len) == (int64_t)raw_len);
            CHECK(memcmp(dec, prepared[ci].src, raw_len) == 0);
            memset(dec, 0x5A, raw_len);
            uLongf ulen = (uLongf)raw_len;
            CHECK(uncompress(dec, &ulen, rhn_z, (uLong)rhn_clen) == Z_OK);
            CHECK(ulen == raw_len && memcmp(dec, prepared[ci].src, raw_len) == 0);
        }

        free(dec);
        free(rhn_z);
    }

    printf("[Phase 1 PASS] All-level (L0..9) + %d/%d (corpus x level) SHA-256 parity & checksums verified.\n",
           parity_checks, (int)(n_corpora * 3));

    // -----------------------------------------------------------------------
    // PHASE 2: Alternating Timed Benchmarks
    // -----------------------------------------------------------------------
    double rhn_times[64];
    double c_times[64];

    // Part 2A: Pure-scalar checksums (4.00 MiB, alternating order)
    {
        volatile uint32_t sink = 0;
        for (int i = 0; i < n_warmup; i++) {
            sink ^= rhn_scalar_crc32(ck_buf, ck_len);
            sink ^= (uint32_t)crc32(crc0, ck_buf, (uInt)ck_len);
            sink ^= rhn_scalar_adler32(ck_buf, ck_len);
            sink ^= (uint32_t)adler32(adl0, ck_buf, (uInt)ck_len);
        }

        for (int i = 0; i < n_iters; i++) {
            if ((i & 1) == 0) {
                double t0 = now_sec();
                uint32_t rv = rhn_scalar_adler32(ck_buf, ck_len);
                rhn_times[i] = now_sec() - t0;
                CHECK(rv == expected_adl);
                sink ^= rv;

                double t1 = now_sec();
                uint32_t cv = (uint32_t)adler32(adl0, ck_buf, (uInt)ck_len);
                c_times[i] = now_sec() - t1;
                CHECK(cv == expected_adl);
                sink ^= cv;
            } else {
                double t1 = now_sec();
                uint32_t cv = (uint32_t)adler32(adl0, ck_buf, (uInt)ck_len);
                c_times[i] = now_sec() - t1;
                CHECK(cv == expected_adl);
                sink ^= cv;

                double t0 = now_sec();
                uint32_t rv = rhn_scalar_adler32(ck_buf, ck_len);
                rhn_times[i] = now_sec() - t0;
                CHECK(rv == expected_adl);
                sink ^= rv;
            }
        }
        BenchStats rhn_adl = compute_stats(rhn_times, n_iters);
        BenchStats c_adl = compute_stats(c_times, n_iters);

        for (int i = 0; i < n_iters; i++) {
            if ((i & 1) == 0) {
                double t0 = now_sec();
                uint32_t rv = rhn_scalar_crc32(ck_buf, ck_len);
                rhn_times[i] = now_sec() - t0;
                CHECK(rv == expected_crc);
                sink ^= rv;

                double t1 = now_sec();
                uint32_t cv = (uint32_t)crc32(crc0, ck_buf, (uInt)ck_len);
                c_times[i] = now_sec() - t1;
                CHECK(cv == expected_crc);
                sink ^= cv;
            } else {
                double t1 = now_sec();
                uint32_t cv = (uint32_t)crc32(crc0, ck_buf, (uInt)ck_len);
                c_times[i] = now_sec() - t1;
                CHECK(cv == expected_crc);
                sink ^= cv;

                double t0 = now_sec();
                uint32_t rv = rhn_scalar_crc32(ck_buf, ck_len);
                rhn_times[i] = now_sec() - t0;
                CHECK(rv == expected_crc);
                sink ^= rv;
            }
        }
        BenchStats rhn_crc = compute_stats(rhn_times, n_iters);
        BenchStats c_crc = compute_stats(c_times, n_iters);

        double mib = (double)ck_len / (1024.0 * 1024.0);
        printf("\n--- Pure-Scalar Checksums (4.00 MiB synthetic photo-like buffer) ---\n");
        printf("Adler-32 (1:1 DO16):     Rhenium=%7.1f MiB/s (%5.2f ms, p95 %5.2f) | C zlib=%7.1f MiB/s (%5.2f ms, p95 %5.2f) | ratio=%.2fx | match=%08x\n",
               mib / rhn_adl.median, rhn_adl.median * 1000.0, rhn_adl.p95 * 1000.0,
               mib / c_adl.median, c_adl.median * 1000.0, c_adl.p95 * 1000.0,
               c_adl.median / rhn_adl.median, expected_adl);
        printf("CRC-32   (scalar s8)*:   Rhenium=%7.1f MiB/s (%5.2f ms, p95 %5.2f) | C zlib=%7.1f MiB/s (%5.2f ms, p95 %5.2f) | ratio=%.2fx | match=%08x\n",
               mib / rhn_crc.median, rhn_crc.median * 1000.0, rhn_crc.p95 * 1000.0,
               mib / c_crc.median, c_crc.median * 1000.0, c_crc.p95 * 1000.0,
               c_crc.median / rhn_crc.median, expected_crc);
        printf("  *Note: Rhenium uses scalar slice-by-8 (8 KiB table); C zlib %s uses its native scalar CRC-32 (slice-by-4 in 1.2.x; 5-way braided in 1.3.x).\n",
               zlibVersion());
        (void)sink;
    }

    // Part 2B: Alternating Deflate & Inflate timings across all 4 corpora x L1/L6/L9
    for (size_t ci = 0; ci < n_corpora; ci++) {
        const char* cname = kCorpora[ci].name;
        const size_t raw_len = prepared[ci].raw_len;
        const size_t zbound = prepared[ci].zbound;
        const double mib = (double)raw_len / (1024.0 * 1024.0);

        uint8_t* rhn_z = (uint8_t*)malloc(zbound);
        uint8_t* tmp_cz = (uint8_t*)malloc(zbound);
        uint8_t* dec = (uint8_t*)malloc(raw_len);
        CHECK(rhn_z && tmp_cz && dec);

        printf("\n--- Synthetic Corpus: %s (%.2f MiB = %zu B) ---\n", cname, mib, raw_len);
        for (size_t li = 0; li < 3; li++) {
            const int lvl = kLevels[li];
            const size_t expected_clen = prepared[ci].c_clen[li];

            for (int i = 0; i < n_warmup; i++) {
                CHECK(rhn_scalar_zlib_compress(prepared[ci].src, raw_len, rhn_z, zbound, (uint8_t)lvl) == (int64_t)expected_clen);
                uLongf cl = (uLongf)zbound;
                CHECK(compress2(tmp_cz, &cl, prepared[ci].src, (uLong)raw_len, lvl) == Z_OK && cl == expected_clen);
                CHECK(rhn_scalar_zlib_decompress(prepared[ci].c_z[li], expected_clen, dec, raw_len) == (int64_t)raw_len);
                uLongf ulen = (uLongf)raw_len;
                CHECK(uncompress(dec, &ulen, prepared[ci].c_z[li], (uLong)expected_clen) == Z_OK && ulen == raw_len);
            }

            for (int i = 0; i < n_iters; i++) {
                if ((i & 1) == 0) {
                    double t0 = now_sec();
                    int64_t n = rhn_scalar_zlib_compress(prepared[ci].src, raw_len, rhn_z, zbound, (uint8_t)lvl);
                    rhn_times[i] = now_sec() - t0;
                    CHECK(n == (int64_t)expected_clen);

                    uLongf cl = (uLongf)zbound;
                    double t1 = now_sec();
                    int rc = compress2(tmp_cz, &cl, prepared[ci].src, (uLong)raw_len, lvl);
                    c_times[i] = now_sec() - t1;
                    CHECK(rc == Z_OK && cl == expected_clen);
                } else {
                    uLongf cl = (uLongf)zbound;
                    double t1 = now_sec();
                    int rc = compress2(tmp_cz, &cl, prepared[ci].src, (uLong)raw_len, lvl);
                    c_times[i] = now_sec() - t1;
                    CHECK(rc == Z_OK && cl == expected_clen);

                    double t0 = now_sec();
                    int64_t n = rhn_scalar_zlib_compress(prepared[ci].src, raw_len, rhn_z, zbound, (uint8_t)lvl);
                    rhn_times[i] = now_sec() - t0;
                    CHECK(n == (int64_t)expected_clen);
                }
            }
            BenchStats rhn_e = compute_stats(rhn_times, n_iters);
            BenchStats c_e = compute_stats(c_times, n_iters);

            for (int i = 0; i < n_iters; i++) {
                if ((i & 1) == 0) {
                    double t0 = now_sec();
                    int64_t n = rhn_scalar_zlib_decompress(prepared[ci].c_z[li], expected_clen, dec, raw_len);
                    rhn_times[i] = now_sec() - t0;
                    CHECK(n == (int64_t)raw_len);

                    uLongf ulen = (uLongf)raw_len;
                    double t1 = now_sec();
                    int rc = uncompress(dec, &ulen, prepared[ci].c_z[li], (uLong)expected_clen);
                    c_times[i] = now_sec() - t1;
                    CHECK(rc == Z_OK && ulen == raw_len);
                } else {
                    uLongf ulen = (uLongf)raw_len;
                    double t1 = now_sec();
                    int rc = uncompress(dec, &ulen, prepared[ci].c_z[li], (uLong)expected_clen);
                    c_times[i] = now_sec() - t1;
                    CHECK(rc == Z_OK && ulen == raw_len);

                    double t0 = now_sec();
                    int64_t n = rhn_scalar_zlib_decompress(prepared[ci].c_z[li], expected_clen, dec, raw_len);
                    rhn_times[i] = now_sec() - t0;
                    CHECK(n == (int64_t)raw_len);
                }
            }
            BenchStats rhn_d = compute_stats(rhn_times, n_iters);
            BenchStats c_d = compute_stats(c_times, n_iters);

            double pct = 100.0 * (double)expected_clen / (double)raw_len;
            printf("  L%d Deflate: Rhenium=%6.1f MiB/s (%6.2f ms, p95 %6.2f) | C zlib=%6.1f MiB/s (%6.2f ms, p95 %6.2f) | ratio=%.2fx | %7zu B (%5.2f%%) | SHA-256=%.16s... [EXACT]\n",
                   lvl,
                   mib / rhn_e.median, rhn_e.median * 1000.0, rhn_e.p95 * 1000.0,
                   mib / c_e.median, c_e.median * 1000.0, c_e.p95 * 1000.0,
                   c_e.median / rhn_e.median,
                   expected_clen, pct, prepared[ci].sha[li]);
            printf("  L%d Inflate: Rhenium=%6.1f MiB/s (%6.2f ms, p95 %6.2f) | C zlib=%6.1f MiB/s (%6.2f ms, p95 %6.2f) | ratio=%.2fx\n",
                   lvl,
                   mib / rhn_d.median, rhn_d.median * 1000.0, rhn_d.p95 * 1000.0,
                   mib / c_d.median, c_d.median * 1000.0, c_d.p95 * 1000.0,
                   c_d.median / rhn_d.median);
        }

        free(dec);
        free(tmp_cz);
        free(rhn_z);
    }

    for (size_t ci = 0; ci < n_corpora; ci++) {
        for (size_t li = 0; li < 3; li++) free(prepared[ci].c_z[li]);
        free(prepared[ci].src);
    }
    free(ck_buf);

    printf("\n=== SHA-256 PARITY SUMMARY: L0..9 + %d/%d (corpus x level) streams 100%% BYTE-EXACT ===\n",
           parity_checks, (int)(n_corpora * 3));
    return 0;
}
