// SPDX-License-Identifier: Apache-2.0 OR MIT
// Reproducible SHA-256-Gated Macro Codec Benchmark Harness
// Workloads:
//   0. Clang A/A duplicate control (start, mid, end checkpoints — enforced <= 5% noise floor)
//   1. decimal.f64 (stream & tight) vs fast_float (stream & tight) & glibc strtod
//   2. lz4 (block + frame) vs upstream liblz4 (block + frame)
//   3. zlib v2 (inflate v2 + deflate v2 L1/L6) vs libdeflate (inflate/L1/L6) & system zlib (reusable z_stream)
//   4. json.pull (raw-span streaming pull + RFC 7946 GeoJSON bbox) vs simdjson On-Demand (raw & unescaped)
//
// Methodology:
//   - Self-tested FIPS 180-4 SHA-256 semantic equivalence check BEFORE any timed measurement starts.
//   - Counterbalanced ABBA paired blocks (rotating starting order across blocks).
//   - Per-invocation runtime status & output-token validation (zero silent timed failures).
//   - Fail-closed --strict mode validating every pinned corpus SHA-256 and requiring all rivals.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <sched.h>
#include <zlib.h>

extern "C" {
#include "decimal_f64.h"
#include "json_pull.h"
#include "lz4_block.h"
#include "lz4_frame.h"
#include "zlib_checksum.h"
#include "zlib_deflate_v2.h"
#include "zlib_inflate_v2.h"

uint64_t aa_a_checksum_mix(const uint8_t *data, size_t n);
uint64_t aa_b_checksum_mix(const uint8_t *data, size_t n);
}

#ifdef HAVE_FAST_FLOAT
#include "fast_float/fast_float.h"
#endif
#ifdef HAVE_LIBDEFLATE
#include "libdeflate.h"
#endif
#ifdef HAVE_LIBLZ4
#include "lz4.h"
#include "lz4frame.h"
#endif
#ifdef HAVE_SIMDJSON
#include "simdjson.h"
#endif

#ifndef BENCH_CPU_NAME
#define BENCH_CPU_NAME "unknown"
#endif
#ifndef BENCH_PINNING
#define BENCH_PINNING "unpinned"
#endif

// ============================================================================
// Self-contained FIPS 180-4 SHA-256 (self-tested against NIST vectors on startup)
// ============================================================================
struct Sha256 {
    uint32_t s[8];
    uint64_t count;
    uint8_t buf[64];

    static inline uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

    void init() {
        s[0] = 0x6a09e667u; s[1] = 0xbb67ae85u; s[2] = 0x3c6ef372u; s[3] = 0xa54ff53au;
        s[4] = 0x510e527fu; s[5] = 0x9b05688cu; s[6] = 0x1f83d9abu; s[7] = 0x5be0cd19u;
        count = 0;
    }

    void transform(const uint8_t blk[64]) {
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
        uint32_t w[64];
        for (int i = 0; i < 16; i++) {
            w[i] = ((uint32_t)blk[i*4] << 24) | ((uint32_t)blk[i*4+1] << 16)
                 | ((uint32_t)blk[i*4+2] << 8) | (uint32_t)blk[i*4+3];
        }
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = rotr(w[i-15], 7) ^ rotr(w[i-15], 18) ^ (w[i-15] >> 3);
            uint32_t s1 = rotr(w[i-2], 17) ^ rotr(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=s[0], b=s[1], c=s[2], d=s[3], e=s[4], f=s[5], g=s[6], h=s[7];
        for (int i = 0; i < 64; i++) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = h + S1 + ch + k[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        s[0]+=a; s[1]+=b; s[2]+=c; s[3]+=d; s[4]+=e; s[5]+=f; s[6]+=g; s[7]+=h;
    }

    void update(const uint8_t *data, size_t len) {
        size_t idx = (size_t)(count & 63u);
        count += len;
        size_t i = 0;
        if (idx > 0 && idx + len >= 64) {
            memcpy(buf + idx, data, 64 - idx);
            transform(buf);
            i = 64 - idx;
            idx = 0;
        }
        while (i + 64 <= len) {
            transform(data + i);
            i += 64;
        }
        if (i < len) memcpy(buf + idx, data + i, len - i);
    }

    void update_u8(uint8_t v) { update(&v, 1); }

    void update_u64_le(uint64_t v) {
        uint8_t b[8];
        for (int i = 0; i < 8; i++) b[i] = (uint8_t)(v >> (8 * i));
        update(b, 8);
    }

    std::string final_hex() {
        uint64_t bits = count * 8;
        uint8_t pad = 0x80;
        update(&pad, 1);
        uint8_t zero = 0;
        while ((count & 63u) != 56u) update(&zero, 1);
        uint8_t len_be[8];
        for (int i = 0; i < 8; i++) len_be[i] = (uint8_t)(bits >> (56 - 8*i));
        update(len_be, 8);
        char hex[65];
        for (int i = 0; i < 8; i++) snprintf(hex + i*8, 9, "%08x", s[i]);
        hex[64] = '\0';
        return std::string(hex);
    }
};

static std::string sha256_bytes(const void *p, size_t n) {
    Sha256 h;
    h.init();
    h.update((const uint8_t *)p, n);
    return h.final_hex();
}

static void sha256_selftest() {
    if (sha256_bytes("", 0) != "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
        || sha256_bytes("abc", 3) != "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        || sha256_bytes("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56)
               != "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") {
        fprintf(stderr, "FATAL: SHA-256 NIST FIPS 180-4 self-test failed!\n");
        exit(1);
    }
}

static inline uint64_t now_ns() {
    using clk = std::chrono::steady_clock;
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now().time_since_epoch()).count();
}

static inline uint64_t f64_to_u64(double d) {
    uint64_t b = 0;
    memcpy(&b, &d, 8);
    return b;
}

static volatile uint64_t g_sink = 0;

struct SampleRow {
    std::string suite;
    std::string workload;
    std::string variant;
    int block;
    int half;
    double elapsed_ns;
    double units;
    std::string unit_name;
    size_t out_bytes;
    std::string sha256;
    int parity_ok;
};

static bool file_exists(const std::string &p) {
    std::ifstream f(p, std::ios::binary);
    return f.good();
}

static std::vector<uint8_t> read_file(const std::string &p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) { fprintf(stderr, "ERROR: cannot open %s\n", p.c_str()); exit(1); }
    size_t sz = (size_t)f.tellg();
    f.seekg(0);
    std::vector<uint8_t> v(sz);
    if (sz > 0) f.read((char *)v.data(), (std::streamsize)sz);
    return v;
}

static std::string read_first_line(const std::string &p) {
    std::ifstream f(p);
    std::string line;
    if (f && std::getline(f, line)) return line;
    return "";
}

// Parse "corpora_sha256" object from manifest.json without external JSON parser dependencies.
static std::map<std::string, std::string> parse_manifest_corpora_sha256(const std::string &manifest_path) {
    std::map<std::string, std::string> out;
    if (manifest_path.empty() || !file_exists(manifest_path)) return out;
    auto bytes = read_file(manifest_path);
    std::string text((const char *)bytes.data(), bytes.size());
    size_t pos = text.find("\"corpora_sha256\"");
    if (pos == std::string::npos) return out;
    size_t ob = text.find('{', pos);
    size_t cb = text.find('}', ob);
    if (ob == std::string::npos || cb == std::string::npos) return out;
    std::string body = text.substr(ob + 1, cb - ob - 1);
    size_t i = 0;
    while (i < body.size()) {
        size_t k0 = body.find('"', i);
        if (k0 == std::string::npos) break;
        size_t k1 = body.find('"', k0 + 1);
        if (k1 == std::string::npos) break;
        size_t v0 = body.find('"', k1 + 1);
        if (v0 == std::string::npos) break;
        size_t v1 = body.find('"', v0 + 1);
        if (v1 == std::string::npos) break;
        out[body.substr(k0 + 1, k1 - k0 - 1)] = body.substr(v0 + 1, v1 - v0 - 1);
        i = v1 + 1;
    }
    return out;
}

static void verify_pinned_corpus_sha(
    const std::string &rel_key,
    const std::string &actual_sha,
    const std::map<std::string, std::string> &pinned,
    bool strict
) {
    auto it = pinned.find(rel_key);
    if (it == pinned.end()) {
        if (strict) {
            fprintf(stderr, "FATAL [--strict]: corpus '%s' missing from manifest.json corpora_sha256\n", rel_key.c_str());
            exit(1);
        }
        return;
    }
    if (it->second != actual_sha) {
        fprintf(stderr, "FATAL: corpus '%s' SHA-256 mismatch!\n  expected: %s\n  actual:   %s\n",
                rel_key.c_str(), it->second.c_str(), actual_sha.c_str());
        exit(1);
    }
}

static std::vector<uint8_t> make_synthetic_corpus(size_t n) {
    std::vector<uint8_t> out(n);
    uint64_t st = 0x123456789abcdef0ULL;
    auto xr = [&]() { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return st; };
    const char *phrase = "The quick brown fox jumps over the lazy dog. {\"id\":12345,\"val\":-73.567256,\"ok\":true}\n";
    size_t plen = strlen(phrase);
    size_t i = 0;
    while (i < n) {
        if ((xr() & 3u) != 0u) {
            size_t take = std::min(plen, n - i);
            memcpy(out.data() + i, phrase, take);
            i += take;
        } else {
            size_t take = std::min((size_t)32, n - i);
            for (size_t k = 0; k < take; k++) out[i + k] = (uint8_t)(xr() & 255u);
            i += take;
        }
    }
    return out;
}

// Measure variants with counterbalanced ABBA paired blocks:
//   - Block b rotates starting variant by `b % k` (so 2 variants alternate A,B,B,A and B,A,A,B).
//   - EVERY single timed invocation's token is stored into a preallocated buffer and verified
//     OUTSIDE the timed interval (zero silent intermediate failures).
static bool run_abba_checked(
    const std::string &suite,
    const std::string &workload,
    const std::string &unit_name,
    double units,
    int n_blocks,
    int inner_iters,
    const std::vector<std::string> &names,
    const std::vector<std::function<uint64_t()>> &fns,
    const std::vector<uint64_t> &expected_tokens,
    const std::vector<size_t> &out_bytes,
    const std::vector<std::string> &sha_digests,
    const std::string &ref_sha,
    std::vector<SampleRow> &rows,
    bool abort_on_fail = true
) {
    size_t k = names.size();
    std::vector<int> parity_flags(k, 0);
    for (size_t i = 0; i < k; i++) {
        parity_flags[i] = (sha_digests[i] == ref_sha && sha_digests[i].size() == 64) ? 1 : 0;
        if (parity_flags[i] != 1) {
            if (abort_on_fail) {
                fprintf(stderr, "FATAL: parity_ok=0 before timing %s/%s/%s!\n",
                        suite.c_str(), workload.c_str(), names[i].c_str());
                exit(1);
            }
            return false;
        }
        uint64_t tok = fns[i]();
        if (tok != expected_tokens[i]) {
            if (abort_on_fail) {
                fprintf(stderr, "FATAL: warmup token mismatch %s/%s/%s: got 0x%llx exp 0x%llx\n",
                        suite.c_str(), workload.c_str(), names[i].c_str(),
                        (unsigned long long)tok, (unsigned long long)expected_tokens[i]);
                exit(1);
            }
            return false;
        }
    }

    std::vector<uint64_t> iter_toks((size_t)inner_iters, 0);

    for (int b = 0; b < n_blocks; b++) {
        size_t rot = (size_t)b % k;
        // Forward rotated order
        for (size_t j = 0; j < k; j++) {
            size_t i = (j + rot) % k;
            uint64_t t0 = now_ns();
            for (int it = 0; it < inner_iters; it++) {
                iter_toks[(size_t)it] = fns[i]();
            }
            uint64_t dt = now_ns() - t0;
            for (int it = 0; it < inner_iters; it++) {
                g_sink ^= iter_toks[(size_t)it];
                if (iter_toks[(size_t)it] != expected_tokens[i]) {
                    if (abort_on_fail) {
                        fprintf(stderr, "FATAL: timed fwd token mismatch %s/%s/%s blk=%d iter=%d/%d: got 0x%llx exp 0x%llx\n",
                                suite.c_str(), workload.c_str(), names[i].c_str(), b, it, inner_iters,
                                (unsigned long long)iter_toks[(size_t)it], (unsigned long long)expected_tokens[i]);
                        exit(1);
                    }
                    return false;
                }
            }
            rows.push_back({suite, workload, names[i], b, 0, (double)dt / inner_iters,
                            units, unit_name, out_bytes[i], sha_digests[i], parity_flags[i]});
        }
        // Reverse rotated order
        for (size_t rj = 0; rj < k; rj++) {
            size_t i = (k - 1 - rj + rot) % k;
            uint64_t t0 = now_ns();
            for (int it = 0; it < inner_iters; it++) {
                iter_toks[(size_t)it] = fns[i]();
            }
            uint64_t dt = now_ns() - t0;
            for (int it = 0; it < inner_iters; it++) {
                g_sink ^= iter_toks[(size_t)it];
                if (iter_toks[(size_t)it] != expected_tokens[i]) {
                    if (abort_on_fail) {
                        fprintf(stderr, "FATAL: timed rev token mismatch %s/%s/%s blk=%d iter=%d/%d: got 0x%llx exp 0x%llx\n",
                                suite.c_str(), workload.c_str(), names[i].c_str(), b, it, inner_iters,
                                (unsigned long long)iter_toks[(size_t)it], (unsigned long long)expected_tokens[i]);
                        exit(1);
                    }
                    return false;
                }
            }
            rows.push_back({suite, workload, names[i], b, 1, (double)dt / inner_iters,
                            units, unit_name, out_bytes[i], sha_digests[i], parity_flags[i]});
        }
    }
    return true;
}

static void run_abba(
    const std::string &suite,
    const std::string &workload,
    const std::string &unit_name,
    double units,
    int n_blocks,
    int inner_iters,
    const std::vector<std::string> &names,
    const std::vector<std::function<uint64_t()>> &fns,
    const std::vector<uint64_t> &expected_tokens,
    const std::vector<size_t> &out_bytes,
    const std::vector<std::string> &sha_digests,
    const std::string &ref_sha,
    std::vector<SampleRow> &rows
) {
    (void)run_abba_checked(suite, workload, unit_name, units, n_blocks, inner_iters,
                           names, fns, expected_tokens, out_bytes, sha_digests, ref_sha, rows, true);
}

// Regression self-test proving run_abba_checked rejects intermediate timed-invocation token failures!
static void abba_intermediate_failure_selftest() {
    int calls = 0;
    std::vector<SampleRow> dummy_rows;
    std::string h = sha256_bytes("ok", 2);
    // Warmup (call 0) returns 0x42; timed iter 0 (call 1) returns 0x42; intermediate iter 1 (call 2) returns 0x99; iter 2 (call 3) returns 0x42!
    bool ok = run_abba_checked(
        "selftest", "intermediate_fail", "ops", 1.0, 1, 3,
        {"v0"},
        {[&]() -> uint64_t {
            int c = calls++;
            return (c == 2) ? 0x99ULL : 0x42ULL;
        }},
        {0x42ULL}, {0}, {h}, h, dummy_rows, false
    );
    if (ok) {
        fprintf(stderr, "FATAL: run_abba_checked failed to detect intermediate timed invocation mismatch!\n");
        exit(1);
    }
}

// ============================================================================
// Suite 0: Clang A/A Duplicate Control (run at start, mid, and end of session!)
// ============================================================================
static void suite_aa_control(const std::string &wl_name, bool verify_only, int n_blocks, std::vector<SampleRow> &rows) {
    static std::vector<uint8_t> buf = make_synthetic_corpus(1 << 20);
    uint64_t ha = aa_a_checksum_mix(buf.data(), buf.size());
    uint64_t hb = aa_b_checksum_mix(buf.data(), buf.size());
    if (ha != hb) { fprintf(stderr, "FAIL A/A parity\n"); exit(1); }
    std::string digest = sha256_bytes(&ha, sizeof(ha));
    printf("  [VERIFY PASS] aa_control/%-18s: digest=%s\n", wl_name.c_str(), digest.substr(0, 16).c_str());
    if (verify_only) return;

    // 40 inner iterations (~15-20 ms per half-block) so timer quantization is negligible
    run_abba("aa_control", wl_name, "bytes", (double)buf.size(), n_blocks, 40,
             {"clang_aa_a", "clang_aa_b"},
             {[&]() -> uint64_t { return aa_a_checksum_mix(buf.data(), buf.size()); },
              [&]() -> uint64_t { return aa_b_checksum_mix(buf.data(), buf.size()); }},
             {ha, hb}, {0, 0}, {digest, digest}, digest, rows);
}

// ============================================================================
// Suite 1: Verified Decimal Float Parser (decimal.f64 vs fast_float & strtod)
// ============================================================================
struct FloatCorpus {
    std::string name;
    std::string blob; // newline-separated streaming buffer with 64B tail padding
    std::vector<std::pair<size_t, size_t>> spans; // (offset, len)
};

// Extract ALL 111,126 JSON number tokens from canada.json using exact RFC 8259 tokenization!
static FloatCorpus make_canada_float_corpus(
    const std::string &json_dir,
    const std::map<std::string, std::string> &pinned,
    bool strict
) {
    FloatCorpus c;
    c.name = "canada_coords";
    std::string p = json_dir.empty() ? "" : (json_dir + "/canada.json");
    std::vector<std::string> toks;
    if (!p.empty() && file_exists(p)) {
        auto raw = read_file(p);
        verify_pinned_corpus_sha("json/canada.json", sha256_bytes(raw.data(), raw.size()), pinned, strict);
        JsonCursor cur{};
        JsonEvent ev{};
        rhn_json_pull_init(&cur);
        while (true) {
            uint32_t rc = rhn_json_pull_next(raw.data(), raw.size(), &cur, &ev);
            if (rc == 1) break; // ERR_EOF
            if (rc != 0) {
                fprintf(stderr, "FAIL extracting numbers from canada.json: rc=%u\n", rc);
                exit(1);
            }
            if (ev.kind == 3) { // EV_NUMBER
                toks.emplace_back((const char *)raw.data() + ev.span_start, ev.span_len);
            }
        }
    } else if (strict) {
        fprintf(stderr, "FATAL [--strict]: missing %s\n", p.c_str());
        exit(1);
    } else {
        uint64_t st = 0x1122334455667788ULL;
        for (int k = 0; k < 50000; k++) {
            st ^= st << 13; st ^= st >> 7; st ^= st << 17;
            double v = ((double)(int64_t)(st % 360000000ULL) - 180000000.0) / 1e6;
            char b[64];
            snprintf(b, sizeof(b), "%.15g", v);
            toks.emplace_back(b);
        }
    }
    for (const auto &t : toks) {
        size_t off = c.blob.size();
        c.blob.append(t);
        c.spans.push_back({off, t.size()});
        c.blob.push_back('\n');
    }
    c.blob.append(64, ' ');
    return c;
}

static FloatCorpus make_synthetic_floats(const std::string &name, size_t count, int mode) {
    // mode 0 = mesh_6dec, mode 1 = sci_mixed (held-out scientific), mode 2 = long_40_80d
    FloatCorpus c;
    c.name = name;
    uint64_t st = (mode == 2) ? 0xdeadbeefcafebabeULL
                : (mode == 1) ? 0x9e3779b97f4a7c15ULL
                : 0x55aa123499887766ULL;
    auto xr = [&]() { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return st; };
    for (size_t i = 0; i < count; i++) {
        size_t off = c.blob.size();
        std::string s;
        if (xr() & 1u) s.push_back('-');
        if (mode == 2) {
            int nd = 40 + (int)(xr() % 41);
            s.push_back((char)('1' + (xr() % 9)));
            s.push_back('.');
            for (int d = 1; d < nd; d++) s.push_back((char)('0' + (xr() % 10)));
            int exp = (int)(xr() % 401) - 200;
            s.push_back('e');
            s.append(std::to_string(exp));
        } else if (mode == 1) {
            // Held-out scientific-notation distribution: 1..16 fractional digits, exponent [-300, +300]
            int nfrac = 1 + (int)(xr() % 16);
            s.push_back((char)('1' + (xr() % 9)));
            s.push_back('.');
            for (int d = 0; d < nfrac; d++) s.push_back((char)('0' + (xr() % 10)));
            int exp = (int)(xr() % 601) - 300;
            s.push_back((xr() & 1u) ? 'e' : 'E');
            if (exp >= 0 && (xr() & 1u)) s.push_back('+');
            s.append(std::to_string(exp));
        } else {
            char b[64];
            int ip = (int)(xr() % 10000);
            int fp = (int)(xr() % 1000000);
            snprintf(b, sizeof(b), "%d.%06d", ip, fp);
            s.append(b);
        }
        c.blob.append(s);
        c.spans.push_back({off, s.size()});
        c.blob.push_back('\n');
    }
    c.blob.append(64, ' ');
    return c;
}

static void suite_decimal(
    const std::string &json_dir,
    const std::map<std::string, std::string> &pinned,
    bool strict,
    bool verify_only,
    int n_blocks,
    std::vector<SampleRow> &rows
) {
    std::vector<FloatCorpus> corpora = {
        make_canada_float_corpus(json_dir, pinned, strict),
        make_synthetic_floats("mesh_6dec", 100000, 0),
        make_synthetic_floats("sci_mixed", 50000, 1),
        make_synthetic_floats("long_40_80d", 25000, 2),
    };

    for (const auto &c : corpora) {
        size_t n = c.spans.size();
        const uint8_t *base = (const uint8_t *)c.blob.data();
        size_t blen = c.blob.size();

        // Build NUL-terminated buffer for strtod oracle
        std::string zblob;
        std::vector<size_t> zoffs(n);
        for (size_t i = 0; i < n; i++) {
            zoffs[i] = zblob.size();
            zblob.append(c.blob, c.spans[i].first, c.spans[i].second);
            zblob.push_back('\0');
        }

        // Verify bit-for-bit parity (uint64_t IEEE-754 bits SHA-256!) across ALL parsers
        std::vector<uint64_t> bits_strtod(n), bits_rhn_stream(n), bits_rhn_tight(n);
        uint64_t tok_strtod = 0, tok_rhn = 0;
        for (size_t i = 0; i < n; i++) {
            char *endp = nullptr;
            const char *zp = zblob.c_str() + zoffs[i];
            double v = strtod(zp, &endp);
            if ((size_t)(endp - zp) != c.spans[i].second) {
                fprintf(stderr, "FAIL strtod endptr %s[%zu]: got %zu exp %zu\n",
                        c.name.c_str(), i, (size_t)(endp - zp), c.spans[i].second);
                exit(1);
            }
            uint64_t sb = f64_to_u64(v);
            bits_strtod[i] = sb;
            tok_strtod += sb + (uint64_t)(endp - zp);

            double vr = 0.0;
            size_t cons = 0;
            uint32_t rc = rhn_decimal_parse_f64(base + c.spans[i].first, blen - c.spans[i].first, &vr, &cons);
            if (rc != 0 || cons != c.spans[i].second) {
                fprintf(stderr, "FAIL decimal stream %s[%zu]: rc=%u cons=%zu exp=%zu\n",
                        c.name.c_str(), i, rc, cons, c.spans[i].second);
                exit(1);
            }
            bits_rhn_stream[i] = f64_to_u64(vr);

            double vt = 0.0;
            size_t ct = 0;
            rc = rhn_decimal_parse_f64(base + c.spans[i].first, c.spans[i].second, &vt, &ct);
            if (rc != 0 || ct != c.spans[i].second) {
                fprintf(stderr, "FAIL decimal tight %s[%zu]: rc=%u\n", c.name.c_str(), i, rc);
                exit(1);
            }
            bits_rhn_tight[i] = f64_to_u64(vt);
            tok_rhn += bits_rhn_tight[i] + ct;

            if (bits_rhn_stream[i] != bits_strtod[i] || bits_rhn_tight[i] != bits_strtod[i]) {
                fprintf(stderr, "FAIL decimal bit mismatch %s[%zu]\n", c.name.c_str(), i);
                exit(1);
            }
        }
        std::string h_strtod = sha256_bytes(bits_strtod.data(), n * 8);
        std::string h_rhn_s = sha256_bytes(bits_rhn_stream.data(), n * 8);
        std::string h_rhn_t = sha256_bytes(bits_rhn_tight.data(), n * 8);
        if (h_rhn_s != h_strtod || h_rhn_t != h_strtod) { fprintf(stderr, "FAIL decimal SHA\n"); exit(1); }

#ifdef HAVE_FAST_FLOAT
        std::vector<uint64_t> bits_ff_s(n), bits_ff_t(n);
        uint64_t tok_ff = 0;
        for (size_t i = 0; i < n; i++) {
            double vf = 0.0;
            const char *p0 = c.blob.data() + c.spans[i].first;
            auto res_s = fast_float::from_chars(p0, p0 + (blen - c.spans[i].first), vf);
            if (res_s.ec != std::errc() || (size_t)(res_s.ptr - p0) != c.spans[i].second) {
                fprintf(stderr, "FAIL fast_float_stream %s[%zu]\n", c.name.c_str(), i);
                exit(1);
            }
            bits_ff_s[i] = f64_to_u64(vf);

            double vft = 0.0;
            auto res_t = fast_float::from_chars(p0, p0 + c.spans[i].second, vft);
            if (res_t.ec != std::errc() || (size_t)(res_t.ptr - p0) != c.spans[i].second) {
                fprintf(stderr, "FAIL fast_float_tight %s[%zu]\n", c.name.c_str(), i);
                exit(1);
            }
            bits_ff_t[i] = f64_to_u64(vft);
            tok_ff += bits_ff_t[i] + (uint64_t)(res_t.ptr - p0);
        }
        std::string h_ff_s = sha256_bytes(bits_ff_s.data(), n * 8);
        std::string h_ff_t = sha256_bytes(bits_ff_t.data(), n * 8);
        if (h_ff_s != h_strtod || h_ff_t != h_strtod) { fprintf(stderr, "FAIL fast_float SHA mismatch\n"); exit(1); }
#endif
        printf("  [VERIFY PASS] decimal/%-14s (%zu floats): bit-exact SHA-256=%s\n",
               c.name.c_str(), n, h_strtod.substr(0, 16).c_str());
        if (verify_only) continue;

        std::vector<std::string> names;
        std::vector<std::function<uint64_t()>> fns;
        std::vector<uint64_t> toks;
        std::vector<size_t> obs;
        std::vector<std::string> shas;

#ifdef HAVE_FAST_FLOAT
        names.push_back("fast_float_stream");
        fns.push_back([&]() -> uint64_t {
            uint64_t acc = 0;
            for (size_t i = 0; i < n; i++) {
                double vf = 0.0;
                const char *p0 = c.blob.data() + c.spans[i].first;
                auto res = fast_float::from_chars(p0, p0 + (blen - c.spans[i].first), vf);
                if (res.ec != std::errc()) return 0xbadc0deULL;
                acc += f64_to_u64(vf) + (uint64_t)(res.ptr - p0);
            }
            return acc;
        });
        toks.push_back(tok_ff); obs.push_back(0); shas.push_back(h_ff_s);

        names.push_back("fast_float_tight");
        fns.push_back([&]() -> uint64_t {
            uint64_t acc = 0;
            for (size_t i = 0; i < n; i++) {
                double vf = 0.0;
                const char *p0 = c.blob.data() + c.spans[i].first;
                auto res = fast_float::from_chars(p0, p0 + c.spans[i].second, vf);
                if (res.ec != std::errc()) return 0xbadc0deULL;
                acc += f64_to_u64(vf) + (uint64_t)(res.ptr - p0);
            }
            return acc;
        });
        toks.push_back(tok_ff); obs.push_back(0); shas.push_back(h_ff_t);
#endif
        names.push_back("glibc_strtod");
        fns.push_back([&]() -> uint64_t {
            uint64_t acc = 0;
            for (size_t i = 0; i < n; i++) {
                char *ep = nullptr;
                const char *zp = zblob.c_str() + zoffs[i];
                double v = strtod(zp, &ep);
                acc += f64_to_u64(v) + (uint64_t)(ep - zp);
            }
            return acc;
        });
        toks.push_back(tok_strtod); obs.push_back(0); shas.push_back(h_strtod);

        names.push_back("rhenium_decimal_stream");
        fns.push_back([&]() -> uint64_t {
            uint64_t acc = 0;
            for (size_t i = 0; i < n; i++) {
                double vr = 0.0; size_t cons = 0;
                uint32_t rc = rhn_decimal_parse_f64(base + c.spans[i].first, blen - c.spans[i].first, &vr, &cons);
                if (rc != 0) return 0xbadc0deULL;
                acc += f64_to_u64(vr) + cons;
            }
            return acc;
        });
        toks.push_back(tok_rhn); obs.push_back(0); shas.push_back(h_rhn_s);

        names.push_back("rhenium_decimal_tight");
        fns.push_back([&]() -> uint64_t {
            uint64_t acc = 0;
            for (size_t i = 0; i < n; i++) {
                double vr = 0.0; size_t cons = 0;
                uint32_t rc = rhn_decimal_parse_f64(base + c.spans[i].first, c.spans[i].second, &vr, &cons);
                if (rc != 0) return 0xbadc0deULL;
                acc += f64_to_u64(vr) + cons;
            }
            return acc;
        });
        toks.push_back(tok_rhn); obs.push_back(0); shas.push_back(h_rhn_t);

        run_abba("decimal", c.name, "floats", (double)n, n_blocks, 3, names, fns, toks, obs, shas, h_strtod, rows);
    }
}

// ============================================================================
// Suite 2 & 3: LZ4 (Block + Frame) & Zlib v2 (Inflate v2 + Deflate v2 L1/L6)
// ============================================================================
struct CorpusFile {
    std::string name;
    std::vector<uint8_t> data;
    std::string sha256;
};

static std::vector<CorpusFile> load_silesia(
    const std::string &silesia_dir,
    const std::map<std::string, std::string> &pinned,
    bool strict
) {
    static const char *names[12] = {
        "dickens", "mozilla", "mr", "nci", "ooffice", "osdb",
        "reymont", "samba", "sao", "webster", "xml", "x-ray"
    };
    std::vector<CorpusFile> files;
    bool all_ok = !silesia_dir.empty();
    for (int i = 0; i < 12 && all_ok; i++) {
        if (!file_exists(silesia_dir + "/" + names[i])) all_ok = false;
    }
    if (all_ok) {
        for (int i = 0; i < 12; i++) {
            auto d = read_file(silesia_dir + "/" + names[i]);
            std::string h = sha256_bytes(d.data(), d.size());
            verify_pinned_corpus_sha(std::string("silesia/") + names[i], h, pinned, strict);
            files.push_back({names[i], std::move(d), h});
        }
    } else if (strict) {
        fprintf(stderr, "FATAL [--strict]: incomplete Silesia-12 corpus in '%s'\n", silesia_dir.c_str());
        exit(1);
    } else {
        auto d = make_synthetic_corpus(4 * 1024 * 1024);
        std::string h = sha256_bytes(d.data(), d.size());
        files.push_back({"synthetic_4m", std::move(d), h});
    }
    return files;
}

static void suite_lz4(const std::vector<CorpusFile> &files, bool verify_only, int n_blocks, std::vector<SampleRow> &rows) {
    size_t tot_raw = 0;
    for (const auto &f : files) tot_raw += f.data.size();
    std::vector<uint32_t> rhn_ws(rhn_lz4_workspace_u32_len(0));

    std::vector<std::vector<uint8_t>> rhn_frames(files.size()), ref_frames(files.size());
    std::vector<std::vector<uint8_t>> rhn_blocks(files.size()), ref_blocks(files.size());
    size_t tot_rhn_frame_sz = 0, tot_ref_frame_sz = 0;
    size_t tot_rhn_blk_sz = 0, tot_ref_blk_sz = 0;
    size_t tot_blk_raw = 0;
    Sha256 h_raw_all, h_blk_raw_all;
    Sha256 h_rhn_fdec_all, h_ref_fdec_all, h_ref_fself_all;
    Sha256 h_rhn_bdec_all, h_ref_bdec_all, h_ref_bself_all;
    h_raw_all.init(); h_blk_raw_all.init();
    h_rhn_fdec_all.init(); h_ref_fdec_all.init(); h_ref_fself_all.init();
    h_rhn_bdec_all.init(); h_ref_bdec_all.init(); h_ref_bself_all.init();

    constexpr size_t BLK_CHUNK = 4 * 1024 * 1024;
    for (size_t i = 0; i < files.size(); i++) {
        const auto &raw = files[i].data;
        h_raw_all.update(raw.data(), raw.size());
        std::vector<uint8_t> dec(raw.size() + 64);

        // Rhenium Frame compress -> Rhenium self-roundtrip
        size_t fcap = rhn_lz4_frame_compress_bound(raw.size()) + 1024;
        rhn_frames[i].resize(fcap);
        int64_t rflen = rhn_lz4_frame_compress_ws(raw.data(), raw.size(), rhn_frames[i].data(), fcap,
                                                  rhn_ws.data(), rhn_ws.size());
        if (rflen <= 0) { fprintf(stderr, "FAIL lz4 rhn frame comp %s\n", files[i].name.c_str()); exit(1); }
        rhn_frames[i].resize((size_t)rflen);
        tot_rhn_frame_sz += (size_t)rflen;

        int64_t df = rhn_lz4_frame_decompress(rhn_frames[i].data(), rhn_frames[i].size(), dec.data(), raw.size());
        if (df != (int64_t)raw.size() || sha256_bytes(dec.data(), raw.size()) != files[i].sha256) {
            fprintf(stderr, "FAIL lz4 rhn frame roundtrip %s\n", files[i].name.c_str());
            exit(1);
        }

#ifdef HAVE_LIBLZ4
        LZ4F_preferences_t prefs = LZ4F_INIT_PREFERENCES;
        prefs.frameInfo.blockSizeID = LZ4F_max4MB;
        prefs.frameInfo.blockMode = LZ4F_blockIndependent;
        prefs.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
        prefs.frameInfo.contentSize = raw.size();
        size_t lfcap = LZ4F_compressFrameBound(raw.size(), &prefs) + 1024;
        ref_frames[i].resize(lfcap);
        size_t lflen = LZ4F_compressFrame(ref_frames[i].data(), lfcap, raw.data(), raw.size(), &prefs);
        if (LZ4F_isError(lflen)) { fprintf(stderr, "FAIL liblz4 frame comp\n"); exit(1); }
        ref_frames[i].resize(lflen);
        tot_ref_frame_sz += lflen;

        // Cross-check 1: Rhenium decodes liblz4 frame
        memset(dec.data(), 0, raw.size());
        df = rhn_lz4_frame_decompress(ref_frames[i].data(), ref_frames[i].size(), dec.data(), raw.size());
        if (df != (int64_t)raw.size() || sha256_bytes(dec.data(), raw.size()) != files[i].sha256) {
            fprintf(stderr, "FAIL liblz4->rhn frame decode %s\n", files[i].name.c_str());
            exit(1);
        }
        h_rhn_fdec_all.update(dec.data(), raw.size());

        // Cross-check 2: liblz4 decodes Rhenium frame (require exact lrc == 0 && full consumption!)
        LZ4F_dctx *dctx = nullptr;
        if (LZ4F_isError(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION))) exit(1);
        {
            size_t dst_sz = raw.size(), src_sz = rhn_frames[i].size();
            memset(dec.data(), 0, raw.size());
            size_t lrc = LZ4F_decompress(dctx, dec.data(), &dst_sz, rhn_frames[i].data(), &src_sz, nullptr);
            if (LZ4F_isError(lrc) || lrc != 0 || src_sz != rhn_frames[i].size()
                || dst_sz != raw.size() || sha256_bytes(dec.data(), raw.size()) != files[i].sha256) {
                fprintf(stderr, "FAIL rhn->liblz4 frame decode %s (lrc=%zu src=%zu/%zu dst=%zu/%zu)\n",
                        files[i].name.c_str(), lrc, src_sz, rhn_frames[i].size(), dst_sz, raw.size());
                exit(1);
            }
            h_ref_fdec_all.update(dec.data(), raw.size());
        }
        // Self-check 3: liblz4 decodes liblz4 frame (exact timed combination!)
        {
            size_t dst_sz = raw.size(), src_sz = ref_frames[i].size();
            memset(dec.data(), 0, raw.size());
            size_t lrc = LZ4F_decompress(dctx, dec.data(), &dst_sz, ref_frames[i].data(), &src_sz, nullptr);
            if (LZ4F_isError(lrc) || lrc != 0 || src_sz != ref_frames[i].size()
                || dst_sz != raw.size() || sha256_bytes(dec.data(), raw.size()) != files[i].sha256) {
                fprintf(stderr, "FAIL liblz4->liblz4 frame decode %s\n", files[i].name.c_str());
                exit(1);
            }
            h_ref_fself_all.update(dec.data(), raw.size());
        }
        LZ4F_freeDecompressionContext(dctx);
#else
        ref_frames[i] = rhn_frames[i];
        tot_ref_frame_sz = tot_rhn_frame_sz;
        h_rhn_fdec_all.update(dec.data(), raw.size());
        h_ref_fdec_all.update(dec.data(), raw.size());
        h_ref_fself_all.update(dec.data(), raw.size());
#endif

        // Raw Block (first min(4 MiB, file size) bytes of each file -> single LZ4 block)
        size_t bn = std::min(raw.size(), BLK_CHUNK);
        h_blk_raw_all.update(raw.data(), bn);
        tot_blk_raw += bn;
        size_t bcap = rhn_lz4_compress_bound(bn) + 64;
        rhn_blocks[i].resize(bcap);
        int64_t rbl = rhn_lz4_compress_block_ws(raw.data(), bn, rhn_blocks[i].data(), bcap, rhn_ws.data(), rhn_ws.size());
        if (rbl <= 0) { fprintf(stderr, "FAIL lz4 rhn block comp\n"); exit(1); }
        rhn_blocks[i].resize((size_t)rbl);
        tot_rhn_blk_sz += (size_t)rbl;

#ifdef HAVE_LIBLZ4
        ref_blocks[i].resize((size_t)LZ4_compressBound((int)bn) + 64);
        int lbl = LZ4_compress_default((const char *)raw.data(), (char *)ref_blocks[i].data(), (int)bn, (int)ref_blocks[i].size());
        if (lbl <= 0) { fprintf(stderr, "FAIL liblz4 block comp\n"); exit(1); }
        ref_blocks[i].resize((size_t)lbl);
        tot_ref_blk_sz += (size_t)lbl;

        int d1 = LZ4_decompress_safe((const char *)rhn_blocks[i].data(), (char *)dec.data(), (int)rhn_blocks[i].size(), (int)bn);
        if (d1 != (int)bn || memcmp(dec.data(), raw.data(), bn) != 0) { fprintf(stderr, "FAIL rhn->liblz4 block\n"); exit(1); }
        h_ref_bdec_all.update(dec.data(), bn);

        memset(dec.data(), 0, bn);
        int d1s = LZ4_decompress_safe((const char *)ref_blocks[i].data(), (char *)dec.data(), (int)ref_blocks[i].size(), (int)bn);
        if (d1s != (int)bn || memcmp(dec.data(), raw.data(), bn) != 0) { fprintf(stderr, "FAIL liblz4->liblz4 block\n"); exit(1); }
        h_ref_bself_all.update(dec.data(), bn);

        memset(dec.data(), 0, bn);
        int64_t d2 = rhn_lz4_decompress_block(ref_blocks[i].data(), ref_blocks[i].size(), dec.data(), bn);
        if (d2 != (int64_t)bn || memcmp(dec.data(), raw.data(), bn) != 0) { fprintf(stderr, "FAIL liblz4->rhn block\n"); exit(1); }
        h_rhn_bdec_all.update(dec.data(), bn);
#else
        ref_blocks[i] = rhn_blocks[i];
        tot_ref_blk_sz = tot_rhn_blk_sz;
        int64_t d2 = rhn_lz4_decompress_block(ref_blocks[i].data(), ref_blocks[i].size(), dec.data(), bn);
        if (d2 != (int64_t)bn || memcmp(dec.data(), raw.data(), bn) != 0) exit(1);
        h_rhn_bdec_all.update(dec.data(), bn);
        h_ref_bdec_all.update(dec.data(), bn);
        h_ref_bself_all.update(dec.data(), bn);
#endif
    }

    std::string sha_all = h_raw_all.final_hex();
    std::string sha_rhn_f = h_rhn_fdec_all.final_hex();
    std::string sha_ref_f = h_ref_fdec_all.final_hex();
    std::string sha_self_f = h_ref_fself_all.final_hex();
    if (sha_rhn_f != sha_all || sha_ref_f != sha_all || sha_self_f != sha_all) {
        fprintf(stderr, "FAIL lz4 frame aggregate SHA-256\n"); exit(1);
    }
    std::string sha_blk_raw = h_blk_raw_all.final_hex();
    std::string sha_rhn_b = h_rhn_bdec_all.final_hex();
    std::string sha_ref_b = h_ref_bdec_all.final_hex();
    std::string sha_self_b = h_ref_bself_all.final_hex();
    if (sha_rhn_b != sha_blk_raw || sha_ref_b != sha_blk_raw || sha_self_b != sha_blk_raw) {
        fprintf(stderr, "FAIL lz4 block aggregate SHA-256\n"); exit(1);
    }
    printf("  [VERIFY PASS] lz4/silesia (%zu files, %.1f MiB): frame=%zu vs %zu B | block=%zu vs %zu B | SHA-256=%s\n",
           files.size(), tot_raw / 1048576.0, tot_rhn_frame_sz, tot_ref_frame_sz,
           tot_rhn_blk_sz, tot_ref_blk_sz, sha_all.substr(0, 16).c_str());
    if (verify_only) return;

    size_t max_raw = 0;
    for (const auto &f : files) max_raw = std::max(max_raw, f.data.size());
    std::vector<uint8_t> scratch_out(rhn_lz4_frame_compress_bound(max_raw) + 4096);
    std::vector<uint8_t> scratch_dec(max_raw + 4096);

#ifdef HAVE_LIBLZ4
    LZ4F_preferences_t prefs = LZ4F_INIT_PREFERENCES;
    prefs.frameInfo.blockSizeID = LZ4F_max4MB;
    prefs.frameInfo.blockMode = LZ4F_blockIndependent;
    prefs.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;

    // 1. LZ4 Block Compress (all 12 files' <=4MiB blocks)
    run_abba("lz4", "block_compress", "bytes", (double)tot_blk_raw, n_blocks, 1,
             {"liblz4_block", "rhenium_lz4_block"},
             {[&]() -> uint64_t {
                 uint64_t s = 0;
                 for (const auto &f : files) {
                     size_t bn = std::min(f.data.size(), BLK_CHUNK);
                     int r = LZ4_compress_default((const char *)f.data.data(), (char *)scratch_out.data(),
                                                  (int)bn, (int)scratch_out.size());
                     if (r <= 0) return 0xbadc0deULL;
                     s += (uint64_t)r;
                 }
                 return s;
             },
              [&]() -> uint64_t {
                 uint64_t s = 0;
                 for (const auto &f : files) {
                     size_t bn = std::min(f.data.size(), BLK_CHUNK);
                     int64_t r = rhn_lz4_compress_block_ws(f.data.data(), bn, scratch_out.data(), scratch_out.size(),
                                                           rhn_ws.data(), rhn_ws.size());
                     if (r <= 0) return 0xbadc0deULL;
                     s += (uint64_t)r;
                 }
                 return s;
             }},
             {(uint64_t)tot_ref_blk_sz, (uint64_t)tot_rhn_blk_sz},
             {tot_ref_blk_sz, tot_rhn_blk_sz}, {sha_self_b, sha_ref_b}, sha_blk_raw, rows);

    // 2. LZ4 Block Decompress (same liblz4 compressed blocks!)
    run_abba("lz4", "block_decompress", "bytes", (double)tot_blk_raw, n_blocks, 2,
             {"liblz4_block", "rhenium_lz4_block"},
             {[&]() -> uint64_t {
                 uint64_t s = 0;
                 for (size_t i = 0; i < files.size(); i++) {
                     size_t bn = std::min(files[i].data.size(), BLK_CHUNK);
                     int r = LZ4_decompress_safe((const char *)ref_blocks[i].data(), (char *)scratch_dec.data(),
                                                 (int)ref_blocks[i].size(), (int)bn);
                     if (r != (int)bn) return 0xbadc0deULL;
                     s += (uint64_t)r;
                 }
                 return s;
             },
              [&]() -> uint64_t {
                 uint64_t s = 0;
                 for (size_t i = 0; i < files.size(); i++) {
                     size_t bn = std::min(files[i].data.size(), BLK_CHUNK);
                     int64_t r = rhn_lz4_decompress_block(ref_blocks[i].data(), ref_blocks[i].size(),
                                                          scratch_dec.data(), bn);
                     if (r != (int64_t)bn) return 0xbadc0deULL;
                     s += (uint64_t)r;
                 }
                 return s;
             }},
             {(uint64_t)tot_blk_raw, (uint64_t)tot_blk_raw},
             {tot_blk_raw, tot_blk_raw}, {sha_self_b, sha_rhn_b}, sha_blk_raw, rows);

    // 3. LZ4 Frame Compress (full Silesia-12)
    run_abba("lz4", "frame_compress", "bytes", (double)tot_raw, n_blocks, 1,
             {"liblz4_frame", "rhenium_lz4_frame"},
             {[&]() -> uint64_t {
                 uint64_t s = 0;
                 for (const auto &f : files) {
                     prefs.frameInfo.contentSize = f.data.size();
                     size_t r = LZ4F_compressFrame(scratch_out.data(), scratch_out.size(), f.data.data(), f.data.size(), &prefs);
                     if (LZ4F_isError(r)) return 0xbadc0deULL;
                     s += r;
                 }
                 return s;
             },
              [&]() -> uint64_t {
                 uint64_t s = 0;
                 for (const auto &f : files) {
                     int64_t r = rhn_lz4_frame_compress_ws(f.data.data(), f.data.size(), scratch_out.data(), scratch_out.size(),
                                                           rhn_ws.data(), rhn_ws.size());
                     if (r <= 0) return 0xbadc0deULL;
                     s += (uint64_t)r;
                 }
                 return s;
             }},
             {(uint64_t)tot_ref_frame_sz, (uint64_t)tot_rhn_frame_sz},
             {tot_ref_frame_sz, tot_rhn_frame_sz}, {sha_self_f, sha_ref_f}, sha_all, rows);

    // 4. LZ4 Frame Decompress (same liblz4 frames, enforcing lrc == 0 && full consumption!)
    LZ4F_dctx *dctx = nullptr;
    if (LZ4F_isError(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION))) exit(1);
    run_abba("lz4", "frame_decompress", "bytes", (double)tot_raw, n_blocks, 1,
             {"liblz4_frame", "rhenium_lz4_frame"},
             {[&]() -> uint64_t {
                 uint64_t s = 0;
                 for (size_t i = 0; i < files.size(); i++) {
                     size_t dst_sz = files[i].data.size(), src_sz = ref_frames[i].size();
                     size_t lrc = LZ4F_decompress(dctx, scratch_dec.data(), &dst_sz, ref_frames[i].data(), &src_sz, nullptr);
                     if (LZ4F_isError(lrc) || lrc != 0 || src_sz != ref_frames[i].size() || dst_sz != files[i].data.size()) {
                         return 0xbadc0deULL;
                     }
                     s += dst_sz;
                 }
                 return s;
             },
              [&]() -> uint64_t {
                 uint64_t s = 0;
                 for (size_t i = 0; i < files.size(); i++) {
                     int64_t r = rhn_lz4_frame_decompress(ref_frames[i].data(), ref_frames[i].size(),
                                                          scratch_dec.data(), files[i].data.size());
                     if (r != (int64_t)files[i].data.size()) return 0xbadc0deULL;
                     s += (uint64_t)r;
                 }
                 return s;
             }},
             {(uint64_t)tot_raw, (uint64_t)tot_raw},
             {tot_raw, tot_raw}, {sha_self_f, sha_rhn_f}, sha_all, rows);
    LZ4F_freeDecompressionContext(dctx);
#endif
}

// Reusable z_stream helpers for system zlib (eliminates per-file malloc/free asymmetry!)
static size_t sys_zlib_deflate_reuse(z_stream &zs, const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_cap) {
    if (deflateReset(&zs) != Z_OK) return 0;
    zs.next_in = (Bytef *)src;
    zs.avail_in = (uInt)src_len;
    zs.next_out = (Bytef *)dst;
    zs.avail_out = (uInt)dst_cap;
    int rc = deflate(&zs, Z_FINISH);
    if (rc != Z_STREAM_END) return 0;
    return (size_t)zs.total_out;
}

static size_t sys_zlib_inflate_reuse(z_stream &zs, const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_cap) {
    if (inflateReset(&zs) != Z_OK) return 0;
    zs.next_in = (Bytef *)src;
    zs.avail_in = (uInt)src_len;
    zs.next_out = (Bytef *)dst;
    zs.avail_out = (uInt)dst_cap;
    int rc = inflate(&zs, Z_FINISH);
    if (rc != Z_STREAM_END || zs.avail_in != 0) return 0;
    return (size_t)zs.total_out;
}

static void suite_zlib(const std::vector<CorpusFile> &files, bool verify_only, int n_blocks, std::vector<SampleRow> &rows) {
    size_t tot_raw = 0, max_raw = 0;
    for (const auto &f : files) { tot_raw += f.data.size(); max_raw = std::max(max_raw, f.data.size()); }

    std::vector<uint32_t> inf_ws(rhn_zlib_v2_inflate_workspace_u32_len(0));
    std::vector<uint32_t> def_ws(rhn_zlib_v2_deflate_workspace_u32_len(0));
    std::vector<uint8_t> scratch_out(rhn_zlib_v2_compress_bound(max_raw) + 4096);
    std::vector<uint8_t> scratch_dec(max_raw + 4096);

    z_stream zs_def6{}, zs_inf{};
    if (deflateInit(&zs_def6, 6) != Z_OK || inflateInit(&zs_inf) != Z_OK) {
        fprintf(stderr, "FAIL sys_zlib stream init\n");
        exit(1);
    }

#ifdef HAVE_LIBDEFLATE
    auto *ld_c1 = libdeflate_alloc_compressor(1);
    auto *ld_c6 = libdeflate_alloc_compressor(6);
    auto *ld_d = libdeflate_alloc_decompressor();
#endif

    std::vector<std::vector<uint8_t>> ld_l6_streams(files.size());
    size_t tot_rhn_l1 = 0, tot_rhn_l6 = 0, tot_ld_l1 = 0, tot_ld_l6 = 0, tot_sys_l6 = 0;
    Sha256 h_raw, h_rhn_inf, h_sys_inf, h_ld_inf;
    Sha256 h_rhn_l1_rt, h_rhn_l6_rt, h_ld_l1_rt, h_ld_l6_rt, h_sys_l6_rt;
    h_raw.init(); h_rhn_inf.init(); h_sys_inf.init(); h_ld_inf.init();
    h_rhn_l1_rt.init(); h_rhn_l6_rt.init(); h_ld_l1_rt.init(); h_ld_l6_rt.init(); h_sys_l6_rt.init();

    for (size_t i = 0; i < files.size(); i++) {
        const auto &raw = files[i].data;
        h_raw.update(raw.data(), raw.size());

        // 1. Verify Rhenium L1 -> system zlib inflate + SHA-256
        int64_t r1 = rhn_zlib_v2_compress_ws(raw.data(), raw.size(), scratch_out.data(), scratch_out.size(), 1, def_ws.data(), def_ws.size());
        if (r1 <= 6) { fprintf(stderr, "FAIL zlib rhn L1 %s\n", files[i].name.c_str()); exit(1); }
        tot_rhn_l1 += (size_t)r1;
        {
            size_t zout = sys_zlib_inflate_reuse(zs_inf, scratch_out.data(), (size_t)r1, scratch_dec.data(), scratch_dec.size());
            if (zout != raw.size() || sha256_bytes(scratch_dec.data(), raw.size()) != files[i].sha256) {
                fprintf(stderr, "FAIL zlib rhn L1 roundtrip %s\n", files[i].name.c_str()); exit(1);
            }
            h_rhn_l1_rt.update(scratch_dec.data(), raw.size());
        }

        // 2. Verify Rhenium L6 -> system zlib inflate + SHA-256
        int64_t r6 = rhn_zlib_v2_compress_ws(raw.data(), raw.size(), scratch_out.data(), scratch_out.size(), 6, def_ws.data(), def_ws.size());
        if (r6 <= 6) { fprintf(stderr, "FAIL zlib rhn L6 %s\n", files[i].name.c_str()); exit(1); }
        tot_rhn_l6 += (size_t)r6;
        {
            size_t zout = sys_zlib_inflate_reuse(zs_inf, scratch_out.data(), (size_t)r6, scratch_dec.data(), scratch_dec.size());
            if (zout != raw.size() || sha256_bytes(scratch_dec.data(), raw.size()) != files[i].sha256) {
                fprintf(stderr, "FAIL zlib rhn L6 roundtrip %s\n", files[i].name.c_str()); exit(1);
            }
            h_rhn_l6_rt.update(scratch_dec.data(), raw.size());
        }

        // 3. Verify System zlib L6 (reusable z_stream) -> round-trip SHA-256!
        {
            size_t zc = sys_zlib_deflate_reuse(zs_def6, raw.data(), raw.size(), scratch_out.data(), scratch_out.size());
            if (zc <= 6) { fprintf(stderr, "FAIL sys_zlib L6 comp %s\n", files[i].name.c_str()); exit(1); }
            tot_sys_l6 += zc;
            size_t zout = sys_zlib_inflate_reuse(zs_inf, scratch_out.data(), zc, scratch_dec.data(), scratch_dec.size());
            if (zout != raw.size() || sha256_bytes(scratch_dec.data(), raw.size()) != files[i].sha256) {
                fprintf(stderr, "FAIL sys_zlib L6 roundtrip %s\n", files[i].name.c_str()); exit(1);
            }
            h_sys_l6_rt.update(scratch_dec.data(), raw.size());
#ifndef HAVE_LIBDEFLATE
            ld_l6_streams[i].assign(scratch_out.data(), scratch_out.data() + zc);
            tot_ld_l6 += zc;
            tot_ld_l1 += zc;
            h_ld_l1_rt.update(scratch_dec.data(), raw.size());
            h_ld_l6_rt.update(scratch_dec.data(), raw.size());
#endif
        }

#ifdef HAVE_LIBDEFLATE
        // 4. Verify libdeflate L1 -> round-trip SHA-256!
        size_t l1 = libdeflate_zlib_compress(ld_c1, raw.data(), raw.size(), scratch_out.data(), scratch_out.size());
        if (l1 == 0) { fprintf(stderr, "FAIL libdeflate L1 %s\n", files[i].name.c_str()); exit(1); }
        tot_ld_l1 += l1;
        {
            size_t zout = sys_zlib_inflate_reuse(zs_inf, scratch_out.data(), l1, scratch_dec.data(), scratch_dec.size());
            if (zout != raw.size() || sha256_bytes(scratch_dec.data(), raw.size()) != files[i].sha256) {
                fprintf(stderr, "FAIL libdeflate L1 roundtrip %s\n", files[i].name.c_str()); exit(1);
            }
            h_ld_l1_rt.update(scratch_dec.data(), raw.size());
        }

        // 5. Verify libdeflate L6 -> round-trip SHA-256!
        size_t l6 = libdeflate_zlib_compress(ld_c6, raw.data(), raw.size(), scratch_out.data(), scratch_out.size());
        if (l6 == 0) { fprintf(stderr, "FAIL libdeflate L6 %s\n", files[i].name.c_str()); exit(1); }
        tot_ld_l6 += l6;
        ld_l6_streams[i].assign(scratch_out.data(), scratch_out.data() + l6);
        {
            size_t zout = sys_zlib_inflate_reuse(zs_inf, ld_l6_streams[i].data(), l6, scratch_dec.data(), scratch_dec.size());
            if (zout != raw.size() || sha256_bytes(scratch_dec.data(), raw.size()) != files[i].sha256) {
                fprintf(stderr, "FAIL libdeflate L6 roundtrip %s\n", files[i].name.c_str()); exit(1);
            }
            h_ld_l6_rt.update(scratch_dec.data(), raw.size());
        }
#endif

        // 6. Verify all 3 decompressors on the EXACT SAME L6 stream!
        memset(scratch_dec.data(), 0, raw.size());
        int64_t ri = rhn_zlib_v2_decompress_ws(ld_l6_streams[i].data(), ld_l6_streams[i].size(),
                                               scratch_dec.data(), raw.size(), inf_ws.data(), inf_ws.size());
        if (ri != (int64_t)raw.size() || sha256_bytes(scratch_dec.data(), raw.size()) != files[i].sha256) {
            fprintf(stderr, "FAIL zlib rhn inflate %s\n", files[i].name.c_str()); exit(1);
        }
        h_rhn_inf.update(scratch_dec.data(), raw.size());

        memset(scratch_dec.data(), 0, raw.size());
        size_t zout = sys_zlib_inflate_reuse(zs_inf, ld_l6_streams[i].data(), ld_l6_streams[i].size(),
                                             scratch_dec.data(), scratch_dec.size());
        if (zout != raw.size() || sha256_bytes(scratch_dec.data(), raw.size()) != files[i].sha256) {
            fprintf(stderr, "FAIL sys_zlib inflate %s\n", files[i].name.c_str()); exit(1);
        }
        h_sys_inf.update(scratch_dec.data(), raw.size());

#ifdef HAVE_LIBDEFLATE
        memset(scratch_dec.data(), 0, raw.size());
        size_t lout = 0;
        if (libdeflate_zlib_decompress(ld_d, ld_l6_streams[i].data(), ld_l6_streams[i].size(),
                                       scratch_dec.data(), raw.size(), &lout) != LIBDEFLATE_SUCCESS
            || lout != raw.size() || sha256_bytes(scratch_dec.data(), raw.size()) != files[i].sha256) {
            fprintf(stderr, "FAIL libdeflate inflate %s\n", files[i].name.c_str()); exit(1);
        }
        h_ld_inf.update(scratch_dec.data(), raw.size());
#else
        h_ld_inf.update(scratch_dec.data(), raw.size());
#endif
    }

    std::string sha_all = h_raw.final_hex();
    std::string s_rhn_inf = h_rhn_inf.final_hex();
    std::string s_sys_inf = h_sys_inf.final_hex();
    std::string s_ld_inf = h_ld_inf.final_hex();
    std::string s_rhn_l1 = h_rhn_l1_rt.final_hex();
    std::string s_rhn_l6 = h_rhn_l6_rt.final_hex();
    std::string s_ld_l1 = h_ld_l1_rt.final_hex();
    std::string s_ld_l6 = h_ld_l6_rt.final_hex();
    std::string s_sys_l6 = h_sys_l6_rt.final_hex();
    if (s_rhn_inf != sha_all || s_sys_inf != sha_all || s_ld_inf != sha_all
        || s_rhn_l1 != sha_all || s_rhn_l6 != sha_all || s_ld_l1 != sha_all
        || s_ld_l6 != sha_all || s_sys_l6 != sha_all) {
        fprintf(stderr, "FAIL zlib aggregate SHA-256\n"); exit(1);
    }
    printf("  [VERIFY PASS] zlib/silesia (%zu files, %.1f MiB): L6 rhn=%zu vs ld=%zu (%+.2f%%) vs sys=%zu | SHA-256=%s\n",
           files.size(), tot_raw / 1048576.0, tot_rhn_l6, tot_ld_l6,
           100.0 * ((double)tot_rhn_l6 - (double)tot_ld_l6) / (double)tot_ld_l6,
           tot_sys_l6, sha_all.substr(0, 16).c_str());
    if (verify_only) {
        deflateEnd(&zs_def6);
        inflateEnd(&zs_inf);
#ifdef HAVE_LIBDEFLATE
        libdeflate_free_compressor(ld_c1); libdeflate_free_compressor(ld_c6); libdeflate_free_decompressor(ld_d);
#endif
        return;
    }

    // 1. Inflate (full Silesia-12, identical L6 compressed streams, reusable contexts on all 3!)
    {
        std::vector<std::string> names;
        std::vector<std::function<uint64_t()>> fns;
        std::vector<uint64_t> toks;
        std::vector<size_t> obs;
        std::vector<std::string> shas;
#ifdef HAVE_LIBDEFLATE
        names.push_back("libdeflate_inflate");
        fns.push_back([&]() -> uint64_t {
            uint64_t s = 0;
            for (size_t i = 0; i < files.size(); i++) {
                size_t out = 0;
                if (libdeflate_zlib_decompress(ld_d, ld_l6_streams[i].data(), ld_l6_streams[i].size(),
                                               scratch_dec.data(), files[i].data.size(), &out) != LIBDEFLATE_SUCCESS
                    || out != files[i].data.size()) return 0xbadc0deULL;
                s += out;
            }
            return s;
        });
        toks.push_back(tot_raw); obs.push_back(tot_raw); shas.push_back(s_ld_inf);
#endif
        names.push_back("sys_zlib_inflate");
        fns.push_back([&]() -> uint64_t {
            uint64_t s = 0;
            for (size_t i = 0; i < files.size(); i++) {
                size_t out = sys_zlib_inflate_reuse(zs_inf, ld_l6_streams[i].data(), ld_l6_streams[i].size(),
                                                    scratch_dec.data(), scratch_dec.size());
                if (out != files[i].data.size()) return 0xbadc0deULL;
                s += out;
            }
            return s;
        });
        toks.push_back(tot_raw); obs.push_back(tot_raw); shas.push_back(s_sys_inf);

        names.push_back("rhenium_inflate_v2");
        fns.push_back([&]() -> uint64_t {
            uint64_t s = 0;
            for (size_t i = 0; i < files.size(); i++) {
                int64_t r = rhn_zlib_v2_decompress_ws(ld_l6_streams[i].data(), ld_l6_streams[i].size(),
                                                      scratch_dec.data(), files[i].data.size(),
                                                      inf_ws.data(), inf_ws.size());
                if (r != (int64_t)files[i].data.size()) return 0xbadc0deULL;
                s += (uint64_t)r;
            }
            return s;
        });
        toks.push_back(tot_raw); obs.push_back(tot_raw); shas.push_back(s_rhn_inf);

        run_abba("zlib", "silesia12_inflate", "bytes", (double)tot_raw, n_blocks, 1, names, fns, toks, obs, shas, sha_all, rows);
    }

    // 2. Deflate L1 (full Silesia-12)
    {
        std::vector<std::string> names;
        std::vector<std::function<uint64_t()>> fns;
        std::vector<uint64_t> toks;
        std::vector<size_t> obs;
        std::vector<std::string> shas;
#ifdef HAVE_LIBDEFLATE
        names.push_back("libdeflate_L1");
        fns.push_back([&]() -> uint64_t {
            uint64_t s = 0;
            for (const auto &f : files) {
                size_t r = libdeflate_zlib_compress(ld_c1, f.data.data(), f.data.size(), scratch_out.data(), scratch_out.size());
                if (r == 0) return 0xbadc0deULL;
                s += r;
            }
            return s;
        });
        toks.push_back(tot_ld_l1); obs.push_back(tot_ld_l1); shas.push_back(s_ld_l1);
#endif
        names.push_back("rhenium_deflate_v2_L1");
        fns.push_back([&]() -> uint64_t {
            uint64_t s = 0;
            for (const auto &f : files) {
                int64_t r = rhn_zlib_v2_compress_ws(f.data.data(), f.data.size(), scratch_out.data(), scratch_out.size(),
                                                    1, def_ws.data(), def_ws.size());
                if (r <= 6) return 0xbadc0deULL;
                s += (uint64_t)r;
            }
            return s;
        });
        toks.push_back(tot_rhn_l1); obs.push_back(tot_rhn_l1); shas.push_back(s_rhn_l1);

        run_abba("zlib", "silesia12_deflate_L1", "bytes", (double)tot_raw, n_blocks, 1, names, fns, toks, obs, shas, sha_all, rows);
    }

    // 3. Deflate L6 (full Silesia-12, reusable z_stream on sys_zlib too!)
    {
        std::vector<std::string> names;
        std::vector<std::function<uint64_t()>> fns;
        std::vector<uint64_t> toks;
        std::vector<size_t> obs;
        std::vector<std::string> shas;
#ifdef HAVE_LIBDEFLATE
        names.push_back("libdeflate_L6");
        fns.push_back([&]() -> uint64_t {
            uint64_t s = 0;
            for (const auto &f : files) {
                size_t r = libdeflate_zlib_compress(ld_c6, f.data.data(), f.data.size(), scratch_out.data(), scratch_out.size());
                if (r == 0) return 0xbadc0deULL;
                s += r;
            }
            return s;
        });
        toks.push_back(tot_ld_l6); obs.push_back(tot_ld_l6); shas.push_back(s_ld_l6);
#endif
        names.push_back("sys_zlib_L6");
        fns.push_back([&]() -> uint64_t {
            uint64_t s = 0;
            for (const auto &f : files) {
                size_t r = sys_zlib_deflate_reuse(zs_def6, f.data.data(), f.data.size(), scratch_out.data(), scratch_out.size());
                if (r <= 6) return 0xbadc0deULL;
                s += r;
            }
            return s;
        });
        toks.push_back(tot_sys_l6); obs.push_back(tot_sys_l6); shas.push_back(s_sys_l6);

        names.push_back("rhenium_deflate_v2_L6");
        fns.push_back([&]() -> uint64_t {
            uint64_t s = 0;
            for (const auto &f : files) {
                int64_t r = rhn_zlib_v2_compress_ws(f.data.data(), f.data.size(), scratch_out.data(), scratch_out.size(),
                                                    6, def_ws.data(), def_ws.size());
                if (r <= 6) return 0xbadc0deULL;
                s += (uint64_t)r;
            }
            return s;
        });
        toks.push_back(tot_rhn_l6); obs.push_back(tot_rhn_l6); shas.push_back(s_rhn_l6);

        run_abba("zlib", "silesia12_deflate_L6", "bytes", (double)tot_raw, n_blocks, 1, names, fns, toks, obs, shas, sha_all, rows);
    }

    deflateEnd(&zs_def6);
    inflateEnd(&zs_inf);
#ifdef HAVE_LIBDEFLATE
    libdeflate_free_compressor(ld_c1);
    libdeflate_free_compressor(ld_c6);
    libdeflate_free_decompressor(ld_d);
#endif
}

// ============================================================================
// Suite 4: Verified JSON Streaming Pull Parser (json.pull vs simdjson On-Demand)
// ============================================================================
struct BboxOut {
    double min_lon;
    double max_lon;
    double min_lat;
    double max_lat;
    uint64_t coord_count;
    uint64_t f64_bits_xor;
    double coord_sum;
};

static inline uint64_t mix_bbox_token(const BboxOut &b) {
    uint64_t h = b.coord_count ^ b.f64_bits_xor;
    h ^= f64_to_u64(b.min_lon) * 0x9e3779b97f4a7c15ULL;
    h ^= f64_to_u64(b.max_lon) * 0xbf58476d1ce4e5b9ULL;
    h ^= f64_to_u64(b.min_lat) * 0x94d049bb133111ebULL;
    h ^= f64_to_u64(b.max_lat) * 0x517cc1b727220a95ULL;
    h ^= f64_to_u64(b.coord_sum) * 0x2545f4914f6cdd1dULL;
    return h;
}

static std::string sha256_bbox(const BboxOut &b) {
    Sha256 h;
    h.init();
    h.update_u64_le(f64_to_u64(b.min_lon));
    h.update_u64_le(f64_to_u64(b.max_lon));
    h.update_u64_le(f64_to_u64(b.min_lat));
    h.update_u64_le(f64_to_u64(b.max_lat));
    h.update_u64_le(b.coord_count);
    h.update_u64_le(b.f64_bits_xor);
    h.update_u64_le(f64_to_u64(b.coord_sum));
    return h.final_hex();
}

#ifdef HAVE_SIMDJSON
// Compute raw inner byte length of a simdjson raw_json_string (pointer starts right after opening '"')
static inline size_t raw_json_string_inner_len(const char *p, const char *end) {
    const char *q = p;
    while (q < end) {
        if (*q == '\\') {
            q += 2;
        } else if (*q == '"') {
            return (size_t)(q - p);
        } else {
            q++;
        }
    }
    return (size_t)(end - p);
}

// Keep non-inlined so audit/disassembly can verify minsd/maxsd bounding-box updates survive optimization!
__attribute__((noinline))
static BboxOut simdjson_canada_bbox_compute(simdjson::ondemand::parser &sjp, simdjson::padded_string &ps) {
    BboxOut out{0.0, 0.0, 0.0, 0.0, 0, 0, 0.0};
    bool has_coord = false;
    auto d = sjp.iterate(ps);
    for (auto feat : d["features"].get_array()) {
        for (auto poly : feat["geometry"]["coordinates"].get_array()) {
            for (auto pt : poly.get_array()) {
                auto arr = pt.get_array();
                auto it = arr.begin();
                double lon = (*it).get_double().value(); ++it;
                double lat = (*it).get_double().value();
                // Accumulate ordinates in identical left-to-right scalar order as Rhenium!
                out.coord_sum += lon;
                out.coord_sum += lat;
                out.coord_count += 2;
                out.f64_bits_xor ^= f64_to_u64(lon) ^ f64_to_u64(lat);
                if (!has_coord) {
                    out.min_lon = out.max_lon = lon;
                    out.min_lat = out.max_lat = lat;
                    has_coord = true;
                } else {
                    if (lon < out.min_lon) out.min_lon = lon;
                    if (lon > out.max_lon) out.max_lon = lon;
                    if (lat < out.min_lat) out.min_lat = lat;
                    if (lat > out.max_lat) out.max_lat = lat;
                }
            }
        }
    }
    return out;
}
#endif

// Ordered canonical event stream SHA-256 for Rhenium json.pull (hashes EVERY structural token, key, string, bool, null, number!)
static std::string hash_rhenium_ordered_events(const std::vector<uint8_t> &buf, JsonScanStats &verify_stats) {
    Sha256 h;
    h.init();
    verify_stats = JsonScanStats{};
    JsonCursor cur{};
    JsonEvent ev{};
    rhn_json_pull_init(&cur);
    while (true) {
        uint32_t rc = rhn_json_pull_next(buf.data(), buf.size(), &cur, &ev);
        if (rc == 1) break; // ERR_EOF
        if (rc != 0) {
            fprintf(stderr, "FAIL json.pull ordered hash: rc=%u pos=%zu\n", rc, cur.pos);
            exit(1);
        }
        switch (ev.kind) {
            case 8: // OBJECT_BEGIN
                h.update_u8(1);
                verify_stats.objects++;
                break;
            case 9: // OBJECT_END
                h.update_u8(2);
                break;
            case 6: // ARRAY_BEGIN
                h.update_u8(3);
                verify_stats.arrays++;
                break;
            case 7: // ARRAY_END
                h.update_u8(4);
                break;
            case 1: // NULL
                h.update_u8(5);
                verify_stats.nulls++;
                break;
            case 2: // BOOL
                h.update_u8(6);
                h.update_u8((ev.flags & 2u) ? 1u : 0u);
                verify_stats.bools++;
                break;
            case 5: // KEY
                h.update_u8(7);
                h.update_u64_le((uint64_t)ev.span_len);
                h.update(buf.data() + ev.span_start, ev.span_len);
                verify_stats.keys++;
                verify_stats.string_bytes += ev.span_len;
                break;
            case 4: // STRING
                h.update_u8(8);
                h.update_u64_le((uint64_t)ev.span_len);
                h.update(buf.data() + ev.span_start, ev.span_len);
                verify_stats.strings++;
                verify_stats.string_bytes += ev.span_len;
                break;
            case 3: { // NUMBER
                uint64_t fb = f64_to_u64(ev.f64_val);
                h.update_u8(9);
                h.update_u64_le(fb);
                verify_stats.numbers++;
                verify_stats.f64_bits_xor ^= fb;
                verify_stats.f64_sum += ev.f64_val;
                break;
            }
            default:
                fprintf(stderr, "FAIL unexpected json.pull event kind %u\n", ev.kind);
                exit(1);
        }
    }
    return h.final_hex();
}

static inline uint64_t mix_json_stats_token(
    uint64_t objs, uint64_t arrs, uint64_t keys, uint64_t strs,
    uint64_t nums, uint64_t bools, uint64_t nulls, uint64_t xorb
) {
    uint64_t h = xorb;
    h ^= (objs * 0x9e3779b97f4a7c15ULL);
    h ^= (arrs * 0xbf58476d1ce4e5b9ULL);
    h ^= (keys * 0x94d049bb133111ebULL);
    h ^= (strs * 0x517cc1b727220a95ULL);
    h ^= (nums * 0x2545f4914f6cdd1dULL);
    h ^= (bools * 0x27d4eb2f165667c5ULL);
    h ^= (nulls * 0x165667b19e3779f9ULL);
    return h;
}

static void suite_json(
    const std::string &json_dir,
    const std::map<std::string, std::string> &pinned,
    bool strict,
    bool verify_only,
    int n_blocks,
    std::vector<SampleRow> &rows
) {
    std::vector<std::string> jnames = {"canada.json", "gsoc-2018.json", "citm_catalog.json", "twitter.json"};
    std::vector<CorpusFile> jfiles;
    for (const auto &jn : jnames) {
        std::string p = json_dir.empty() ? "" : (json_dir + "/" + jn);
        if (!p.empty() && file_exists(p)) {
            auto d = read_file(p);
            std::string h = sha256_bytes(d.data(), d.size());
            verify_pinned_corpus_sha("json/" + jn, h, pinned, strict);
            jfiles.push_back({jn, std::move(d), h});
        } else if (strict) {
            fprintf(stderr, "FATAL [--strict]: missing JSON corpus '%s'\n", p.c_str());
            exit(1);
        }
    }
    if (jfiles.empty()) {
        std::string syn = "{\"items\":[";
        for (int i = 0; i < 20000; i++) {
            if (i > 0) syn.push_back(',');
            syn += "{\"id\":" + std::to_string(i) + ",\"lon\":-73.567256,\"lat\":45.501689,\"ok\":true}";
        }
        syn += "]}";
        jfiles.push_back({"synthetic.json", std::vector<uint8_t>(syn.begin(), syn.end()), ""});
    }

#ifdef HAVE_SIMDJSON
    simdjson::ondemand::parser sjp;

    // Ordered canonical event-stream SHA-256 walker for simdjson (preflight equivalence gate!)
    auto sj_hash_walk = [](auto &&self, simdjson::ondemand::value v, const char *buf_end, Sha256 &h) -> void {
        switch (v.type().value()) {
            case simdjson::ondemand::json_type::object:
                h.update_u8(1);
                for (auto field : v.get_object()) {
                    auto rk = field.key().value();
                    const char *p = rk.raw();
                    size_t len = raw_json_string_inner_len(p, buf_end);
                    h.update_u8(7);
                    h.update_u64_le((uint64_t)len);
                    h.update((const uint8_t *)p, len);
                    self(self, field.value(), buf_end, h);
                }
                h.update_u8(2);
                break;
            case simdjson::ondemand::json_type::array:
                h.update_u8(3);
                for (auto elem : v.get_array()) self(self, elem.value(), buf_end, h);
                h.update_u8(4);
                break;
            case simdjson::ondemand::json_type::null:
                (void)v.is_null().value();
                h.update_u8(5);
                break;
            case simdjson::ondemand::json_type::boolean: {
                bool b = v.get_bool().value();
                h.update_u8(6);
                h.update_u8(b ? 1u : 0u);
                break;
            }
            case simdjson::ondemand::json_type::string: {
                auto rs = v.get_raw_json_string().value();
                const char *p = rs.raw();
                size_t len = raw_json_string_inner_len(p, buf_end);
                h.update_u8(8);
                h.update_u64_le((uint64_t)len);
                h.update((const uint8_t *)p, len);
                break;
            }
            case simdjson::ondemand::json_type::number: {
                double d = v.get_double().value();
                h.update_u8(9);
                h.update_u64_le(f64_to_u64(d));
                break;
            }
            default:
                fprintf(stderr, "FAIL unexpected simdjson type\n");
                exit(1);
        }
    };

    // Timed walker 1 (apples-to-apples raw-span traversal: field.key() + get_raw_json_string())
    struct SjCounts {
        uint64_t objs = 0, arrs = 0, keys = 0, strs = 0, nums = 0, bools = 0, nulls = 0;
        uint64_t xorb = 0;
        uint64_t raw_ptr_mix = 0;
    };
    auto sj_walk_raw = [](auto &&self, simdjson::ondemand::value v, const char *base_p, SjCounts &c) -> void {
        switch (v.type().value()) {
            case simdjson::ondemand::json_type::array:
                c.arrs++;
                for (auto elem : v.get_array()) self(self, elem.value(), base_p, c);
                break;
            case simdjson::ondemand::json_type::object:
                c.objs++;
                for (auto field : v.get_object()) {
                    auto rk = field.key().value();
                    c.keys++;
                    c.raw_ptr_mix ^= (uint64_t)(rk.raw() - base_p);
                    self(self, field.value(), base_p, c);
                }
                break;
            case simdjson::ondemand::json_type::number: {
                double d = v.get_double().value();
                c.xorb ^= f64_to_u64(d);
                c.nums++;
                break;
            }
            case simdjson::ondemand::json_type::string: {
                auto rs = v.get_raw_json_string().value();
                c.strs++;
                c.raw_ptr_mix ^= (uint64_t)(rs.raw() - base_p);
                break;
            }
            case simdjson::ondemand::json_type::boolean:
                (void)v.get_bool().value();
                c.bools++;
                break;
            case simdjson::ondemand::json_type::null:
                (void)v.is_null().value();
                c.nulls++;
                break;
            default: break;
        }
    };

    // Timed walker 2 (full unescaped string materialization: unescaped_key() + get_string())
    auto sj_walk_unesc = [](auto &&self, simdjson::ondemand::value v, SjCounts &c) -> void {
        switch (v.type().value()) {
            case simdjson::ondemand::json_type::array:
                c.arrs++;
                for (auto elem : v.get_array()) self(self, elem.value(), c);
                break;
            case simdjson::ondemand::json_type::object:
                c.objs++;
                for (auto field : v.get_object()) {
                    auto uk = field.unescaped_key().value();
                    c.keys++;
                    c.raw_ptr_mix += uk.size();
                    self(self, field.value(), c);
                }
                break;
            case simdjson::ondemand::json_type::number: {
                double d = v.get_double().value();
                c.xorb ^= f64_to_u64(d);
                c.nums++;
                break;
            }
            case simdjson::ondemand::json_type::string: {
                auto us = v.get_string().value();
                c.strs++;
                c.raw_ptr_mix += us.size();
                break;
            }
            case simdjson::ondemand::json_type::boolean:
                (void)v.get_bool().value();
                c.bools++;
                break;
            case simdjson::ondemand::json_type::null:
                (void)v.is_null().value();
                c.nulls++;
                break;
            default: break;
        }
    };
#endif

    for (const auto &jf : jfiles) {
        JsonScanStats st_step{};
        std::string h_rhn = hash_rhenium_ordered_events(jf.data, st_step);

        JsonScanStats st{};
        uint32_t rc = rhn_json_pull_scan_doc(jf.data.data(), jf.data.size(), &st);
        if (rc != 0) {
            fprintf(stderr, "FAIL json.pull on %s: rc=%u off=%zu\n", jf.name.c_str(), rc, st.error_offset);
            exit(1);
        }
        if (st.objects != st_step.objects || st.arrays != st_step.arrays
            || st.keys != st_step.keys || st.strings != st_step.strings
            || st.numbers != st_step.numbers || st.bools != st_step.bools
            || st.nulls != st_step.nulls || st.string_bytes != st_step.string_bytes
            || st.f64_bits_xor != st_step.f64_bits_xor) {
            fprintf(stderr, "FAIL json.pull scan_doc vs pull_next stats mismatch on %s\n", jf.name.c_str());
            exit(1);
        }
        uint64_t expected_tok = mix_json_stats_token(
            st.objects, st.arrays, st.keys, st.strings, st.numbers, st.bools, st.nulls, st.f64_bits_xor
        );

#ifdef HAVE_SIMDJSON
        simdjson::padded_string ps((const char *)jf.data.data(), jf.data.size());
        Sha256 sj_sha;
        sj_sha.init();
        {
            auto doc = sjp.iterate(ps);
            sj_hash_walk(sj_hash_walk, doc.get_value().value(), ps.data() + ps.size(), sj_sha);
        }
        std::string h_sj = sj_sha.final_hex();
        if (h_sj != h_rhn) {
            fprintf(stderr, "FAIL ordered event-stream SHA-256 parity on %s!\n  rhenium:  %s\n  simdjson: %s\n",
                    jf.name.c_str(), h_rhn.c_str(), h_sj.c_str());
            exit(1);
        }
        // Also preflight-verify simdjson_ondemand_unescaped traverses every key/string with exact structural/number parity!
        {
            SjCounts uc{};
            auto doc_u = sjp.iterate(ps);
            sj_walk_unesc(sj_walk_unesc, doc_u.get_value().value(), uc);
            uint64_t utok = mix_json_stats_token(uc.objs, uc.arrs, uc.keys, uc.strs, uc.nums, uc.bools, uc.nulls, uc.xorb);
            if (utok != expected_tok || uc.objs != st.objects || uc.arrs != st.arrays
                || uc.keys != st.keys || uc.strs != st.strings || uc.nums != st.numbers
                || uc.bools != st.bools || uc.nulls != st.nulls || uc.xorb != st.f64_bits_xor) {
                fprintf(stderr, "FAIL simdjson_ondemand_unescaped preflight parity on %s!\n", jf.name.c_str());
                exit(1);
            }
        }
#endif
        printf("  [VERIFY PASS] json/%-18s (%.2f MiB, objs=%llu keys=%llu strs=%llu nums=%llu): ordered SHA-256=%s\n",
               jf.name.c_str(), jf.data.size() / 1048576.0,
               (unsigned long long)st.objects, (unsigned long long)st.keys,
               (unsigned long long)st.strings, (unsigned long long)st.numbers,
               h_rhn.substr(0, 16).c_str());

        // Verify RFC 7946 GeoJSON bounding box (all 7 fields including coord_sum!) INSIDE --verify-only too!
        if (jf.name == "canada.json") {
            JsonBboxResult rb{};
            if (rhn_json_pull_canada_bbox(jf.data.data(), jf.data.size(), &rb) != 0) {
                fprintf(stderr, "FAIL rhn_json_pull_canada_bbox\n"); exit(1);
            }
            BboxOut rhn_b{rb.min_lon, rb.max_lon, rb.min_lat, rb.max_lat, rb.coord_count, rb.f64_bits_xor, rb.coord_sum};
            std::string h_rb = sha256_bbox(rhn_b);
            uint64_t bbox_tok = mix_bbox_token(rhn_b);

#ifdef HAVE_SIMDJSON
            BboxOut sj_b = simdjson_canada_bbox_compute(sjp, ps);
            std::string h_sjb = sha256_bbox(sj_b);
            if (h_sjb != h_rb || sj_b.coord_count != rhn_b.coord_count
                || f64_to_u64(sj_b.min_lon) != f64_to_u64(rhn_b.min_lon)
                || f64_to_u64(sj_b.max_lon) != f64_to_u64(rhn_b.max_lon)
                || f64_to_u64(sj_b.min_lat) != f64_to_u64(rhn_b.min_lat)
                || f64_to_u64(sj_b.max_lat) != f64_to_u64(rhn_b.max_lat)
                || f64_to_u64(sj_b.coord_sum) != f64_to_u64(rhn_b.coord_sum)) {
                fprintf(stderr, "FAIL canada_bbox full 7-field parity mismatch!\n"
                        "  rhn: cnt=%llu lon=[%.17g,%.17g] lat=[%.17g,%.17g] sum=%.17g\n"
                        "  sj : cnt=%llu lon=[%.17g,%.17g] lat=[%.17g,%.17g] sum=%.17g\n",
                        (unsigned long long)rhn_b.coord_count, rhn_b.min_lon, rhn_b.max_lon, rhn_b.min_lat, rhn_b.max_lat, rhn_b.coord_sum,
                        (unsigned long long)sj_b.coord_count, sj_b.min_lon, sj_b.max_lon, sj_b.min_lat, sj_b.max_lat, sj_b.coord_sum);
                exit(1);
            }
            printf("  [VERIFY PASS] json/canada_bbox        (cnt=%llu lon=[%.6f,%.6f] lat=[%.6f,%.6f] sum=%.6f): 7-field SHA-256=%s\n",
                   (unsigned long long)rhn_b.coord_count, rhn_b.min_lon, rhn_b.max_lon, rhn_b.min_lat, rhn_b.max_lat, rhn_b.coord_sum,
                   h_rb.substr(0, 16).c_str());
#endif
            if (!verify_only) {
#ifdef HAVE_SIMDJSON
                run_abba("json_pull", "canada_bbox", "bytes", (double)jf.data.size(), n_blocks, 4,
                         {"simdjson_ondemand_bbox", "rhenium_json_pull_bbox"},
                         {[&]() -> uint64_t {
                              BboxOut b = simdjson_canada_bbox_compute(sjp, ps);
                              return mix_bbox_token(b);
                          },
                          [&]() -> uint64_t {
                              JsonBboxResult b{};
                              if (rhn_json_pull_canada_bbox(jf.data.data(), jf.data.size(), &b) != 0) return 0xbadc0deULL;
                              BboxOut ob{b.min_lon, b.max_lon, b.min_lat, b.max_lat, b.coord_count, b.f64_bits_xor, b.coord_sum};
                              return mix_bbox_token(ob);
                          }},
                         {bbox_tok, bbox_tok}, {0, 0}, {h_sjb, h_rb}, h_rb, rows);
#endif
            }
        }

        if (verify_only) continue;

        std::vector<std::string> names;
        std::vector<std::function<uint64_t()>> fns;
        std::vector<uint64_t> toks;
        std::vector<size_t> obs;
        std::vector<std::string> shas;
#ifdef HAVE_SIMDJSON
        names.push_back("simdjson_ondemand_raw");
        fns.push_back([&]() -> uint64_t {
            SjCounts c{};
            auto d = sjp.iterate(ps);
            sj_walk_raw(sj_walk_raw, d.get_value().value(), ps.data(), c);
            g_sink ^= c.raw_ptr_mix;
            return mix_json_stats_token(c.objs, c.arrs, c.keys, c.strs, c.nums, c.bools, c.nulls, c.xorb);
        });
        toks.push_back(expected_tok); obs.push_back(0); shas.push_back(h_sj);

        names.push_back("simdjson_ondemand_unescaped");
        fns.push_back([&]() -> uint64_t {
            SjCounts c{};
            auto d = sjp.iterate(ps);
            sj_walk_unesc(sj_walk_unesc, d.get_value().value(), c);
            g_sink ^= c.raw_ptr_mix;
            return mix_json_stats_token(c.objs, c.arrs, c.keys, c.strs, c.nums, c.bools, c.nulls, c.xorb);
        });
        toks.push_back(expected_tok); obs.push_back(0); shas.push_back(h_sj);
#endif
        names.push_back("rhenium_json_pull");
        fns.push_back([&]() -> uint64_t {
            JsonScanStats s{};
            if (rhn_json_pull_scan_doc(jf.data.data(), jf.data.size(), &s) != 0) return 0xbadc0deULL;
            g_sink ^= s.string_bytes;
            return mix_json_stats_token(s.objects, s.arrays, s.keys, s.strings, s.numbers, s.bools, s.nulls, s.f64_bits_xor);
        });
        toks.push_back(expected_tok); obs.push_back(0); shas.push_back(h_rhn);

        int json_iters = (jf.name == "twitter.json") ? 16 : ((jf.name == "canada.json") ? 4 : 8);
        run_abba("json_pull", jf.name, "bytes", (double)jf.data.size(), n_blocks, json_iters, names, fns, toks, obs, shas, h_rhn, rows);
    }
}

static std::string query_runtime_affinity(int &first_cpu) {
    cpu_set_t mask;
    CPU_ZERO(&mask);
    first_cpu = sched_getcpu();
    if (first_cpu < 0) first_cpu = 0;
    if (sched_getaffinity(0, sizeof(mask), &mask) != 0) return "unknown";
    std::string out;
    bool got_first = false;
    for (int c = 0; c < CPU_SETSIZE; c++) {
        if (CPU_ISSET(c, &mask)) {
            if (!got_first) { first_cpu = c; got_first = true; }
            if (!out.empty()) out.push_back(',');
            out += std::to_string(c);
        }
    }
    return out.empty() ? "unknown" : out;
}

int main(int argc, char **argv) {
    sha256_selftest();
    abba_intermediate_failure_selftest();

    bool verify_only = false;
    bool strict = false;
    int n_blocks = 8;
    std::string corpora_dir, csv_path, manifest_path, manifest_in_path;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--verify-only") verify_only = true;
        else if (a == "--strict") strict = true;
        else if (a.rfind("--blocks=", 0) == 0) n_blocks = std::max(1, std::atoi(a.c_str() + 9));
        else if (a.rfind("--corpora=", 0) == 0) corpora_dir = a.substr(10);
        else if (a.rfind("--csv=", 0) == 0) csv_path = a.substr(6);
        else if (a.rfind("--manifest=", 0) == 0) manifest_path = a.substr(11);
        else if (a.rfind("--manifest-in=", 0) == 0) manifest_in_path = a.substr(14);
    }

    if (strict) {
#if !defined(HAVE_FAST_FLOAT) || !defined(HAVE_LIBDEFLATE) || !defined(HAVE_LIBLZ4) || !defined(HAVE_SIMDJSON)
        fprintf(stderr, "FATAL [--strict]: all 4 C/C++ rivals (fast_float, libdeflate, liblz4, simdjson) must be compiled in!\n");
        return 1;
#endif
        if (corpora_dir.empty()) {
            fprintf(stderr, "FATAL [--strict]: --corpora=<dir> is required in strict mode!\n");
            return 1;
        }
        if (manifest_in_path.empty() || !file_exists(manifest_in_path)) {
            fprintf(stderr, "FATAL [--strict]: --manifest-in=<manifest.json> is required in strict mode!\n");
            return 1;
        }
    }

    auto pinned_sha = parse_manifest_corpora_sha256(manifest_in_path);
    std::string silesia_dir = corpora_dir.empty() ? "" : (corpora_dir + "/silesia");
    std::string json_dir = corpora_dir.empty() ? "" : (corpora_dir + "/json");

    std::string sj_impl = "none";
#ifdef HAVE_SIMDJSON
    sj_impl = std::string(simdjson::get_active_implementation()->name());
#endif

    int pinned_cpu = 0;
    std::string runtime_affinity = query_runtime_affinity(pinned_cpu);
    std::string cpufreq_dir = "/sys/devices/system/cpu/cpu" + std::to_string(pinned_cpu) + "/cpufreq/";
    std::string gov_pinned = read_first_line(cpufreq_dir + "scaling_governor");
    std::string freq_start_khz = read_first_line(cpufreq_dir + "scaling_cur_freq");

    printf("=== Rhenium Verified Codecs Benchmark (%s, blocks=%d, strict=%d, verify_only=%d, cpu_affinity=%s, simdjson_impl=%s) ===\n",
           BENCH_CPU_NAME, n_blocks, (int)strict, (int)verify_only, runtime_affinity.c_str(), sj_impl.c_str());

    std::vector<SampleRow> rows;
    suite_aa_control("checksum_1m_start", verify_only, n_blocks, rows);
    suite_decimal(json_dir, pinned_sha, strict, verify_only, n_blocks, rows);

    auto silesia_files = load_silesia(silesia_dir, pinned_sha, strict);
    suite_lz4(silesia_files, verify_only, n_blocks, rows);
    // Distributed A/A checkpoint between LZ4 and Zlib!
    suite_aa_control("checksum_1m_mid_lz4", verify_only, n_blocks, rows);
    suite_zlib(silesia_files, verify_only, n_blocks, rows);

    // Distributed A/A checkpoint between Zlib and JSON!
    suite_aa_control("checksum_1m_mid_zlib", verify_only, n_blocks, rows);
    suite_json(json_dir, pinned_sha, strict, verify_only, n_blocks, rows);
    // End-of-session A/A checkpoint!
    suite_aa_control("checksum_1m_end", verify_only, n_blocks, rows);

    std::string freq_end_khz = read_first_line(cpufreq_dir + "scaling_cur_freq");
    int end_cpu = sched_getcpu();

    if (!verify_only && !csv_path.empty()) {
        std::ofstream f(csv_path);
        f << "suite,workload,variant,block,half,elapsed_ns,units,unit_name,out_bytes,sha256,parity_ok\n";
        for (const auto &r : rows) {
            f << r.suite << "," << r.workload << "," << r.variant << ","
              << r.block << "," << r.half << "," << std::fixed << std::setprecision(2) << r.elapsed_ns << ","
              << std::setprecision(0) << r.units << "," << r.unit_name << ","
              << r.out_bytes << "," << r.sha256 << "," << r.parity_ok << "\n";
        }
        printf("Wrote %zu counterbalanced ABBA sample rows to %s\n", rows.size(), csv_path.c_str());
    }

    if (!verify_only && !manifest_path.empty()) {
        std::string cpu_model;
        {
            std::ifstream ci("/proc/cpuinfo");
            std::string line;
            while (std::getline(ci, line)) {
                if (line.rfind("model name", 0) == 0) {
                    size_t col = line.find(':');
                    if (col != std::string::npos) {
                        cpu_model = line.substr(col + 1);
                        while (!cpu_model.empty() && cpu_model[0] == ' ') cpu_model.erase(0, 1);
                    }
                    break;
                }
            }
        }
        std::ofstream m(manifest_path);
        m << "{\n"
          << "  \"cpu_target\": \"" << BENCH_CPU_NAME << "\",\n"
          << "  \"cpu_model\": \"" << cpu_model << "\",\n"
          << "  \"runtime_cpu_affinity\": \"" << runtime_affinity << "\",\n"
          << "  \"pinned_cpu_id\": " << pinned_cpu << ",\n"
          << "  \"end_cpu_id\": " << end_cpu << ",\n"
          << "  \"scaling_governor\": \"" << gov_pinned << "\",\n"
          << "  \"scaling_cur_freq_start_khz\": \"" << freq_start_khz << "\",\n"
          << "  \"scaling_cur_freq_end_khz\": \"" << freq_end_khz << "\",\n"
          << "  \"configured_pinning\": \"" << BENCH_PINNING << "\",\n"
          << "  \"blocks\": " << n_blocks << ",\n"
          << "  \"strict\": " << (strict ? "true" : "false") << ",\n"
          << "  \"corpora_dir\": \"" << corpora_dir << "\",\n"
          << "  \"silesia_file_count\": " << silesia_files.size() << ",\n"
          << "  \"active_runtime_dispatch\": {\n"
          << "    \"simdjson_active_impl\": \"" << sj_impl << "\",\n"
          << "    \"libdeflate_runtime_dispatch_policy\": true,\n"
          << "    \"rhenium_zlib_checksum_runtime_dispatch_policy\": true\n"
          << "  },\n"
          << "  \"rivals\": {\n"
          << "    \"fast_float\": "
#ifdef HAVE_FAST_FLOAT
          << "true,\n"
#else
          << "false,\n"
#endif
          << "    \"libdeflate\": "
#ifdef HAVE_LIBDEFLATE
          << "true,\n"
#else
          << "false,\n"
#endif
          << "    \"liblz4\": "
#ifdef HAVE_LIBLZ4
          << "true,\n"
#else
          << "false,\n"
#endif
          << "    \"simdjson\": "
#ifdef HAVE_SIMDJSON
          << "true,\n"
#else
          << "false,\n"
#endif
          << "    \"system_zlib\": \"" << zlibVersion() << " (reusable z_stream)\"\n"
          << "  },\n"
          << "  \"total_samples\": " << rows.size() << "\n"
          << "}\n";
    }

    printf("=== DONE (sink=0x%llx) ===\n", (unsigned long long)g_sink);
    return 0;
}
