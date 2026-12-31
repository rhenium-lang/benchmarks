#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# Reproducible same-LLVM rival builder for benchmarks/codecs/.
# Compiles libdeflate, liblz4, and simdjson with identical explicit Clang/LLVM flags
# (`-O3 -march=<CPU> -mtune=generic -fPIC -fno-lto -DNDEBUG`), verifies NO `-O2` or
# stray optimization overrides exist in any compile command, and emits a verifiable
# `build_manifest.json` containing exact commands, compiler/libLLVM hashes, git commits,
# and archive SHA-256 digests.
set -euo pipefail

if [[ $# -lt 2 ]]; then
    echo "Usage: $0 <RIVALS_DIR> <CPU: x86-64-v3|x86-64|skylake-avx512> [CLANG] [CLANGXX]" >&2
    exit 2
fi

RIVALS_DIR="$(cd "$1" && pwd)"
CPU="$2"
CLANG="${3:-clang}"
CLANGXX="${4:-clang++}"

CLANG_BIN="$(command -v "$CLANG")"
CLANGXX_BIN="$(command -v "$CLANGXX")"

case "$CPU" in
    x86-64)
        MARCH_FLAGS="-march=x86-64 -mtune=generic"
        ;;
    x86-64-v3)
        MARCH_FLAGS="-march=x86-64-v3 -mtune=generic"
        ;;
    skylake-avx512)
        MARCH_FLAGS="-march=skylake-avx512 -mtune=skylake-avx512"
        ;;
    *)
        echo "Unsupported CPU=$CPU" >&2
        exit 2
        ;;
esac

COMMON_CFLAGS="-O3 ${MARCH_FLAGS} -fPIC -fno-lto -DNDEBUG"
COMMON_CXXFLAGS="-std=c++17 ${COMMON_CFLAGS}"

OUT_ROOT="${RIVALS_DIR}/build/${CPU}"
rm -rf "${OUT_ROOT}"
mkdir -p "${OUT_ROOT}/libdeflate" "${OUT_ROOT}/lz4" "${OUT_ROOT}/simdjson"

echo "=== Building rivals for CPU=${CPU} using ${CLANG_BIN} / ${CLANGXX_BIN} ==="
echo "    C flags:   ${COMMON_CFLAGS}"
echo "    C++ flags: ${COMMON_CXXFLAGS}"

# 1. libdeflate (CMake with explicit empty CMAKE_C_FLAGS_RELEASE so CMake NEVER appends -O2!)
cmake -S "${RIVALS_DIR}/libdeflate" -B "${OUT_ROOT}/libdeflate/cmake_build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER="${CLANG_BIN}" \
    -DCMAKE_C_FLAGS="${COMMON_CFLAGS}" \
    -DCMAKE_C_FLAGS_RELEASE="" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DLIBDEFLATE_BUILD_SHARED_LIB=OFF \
    -DLIBDEFLATE_BUILD_GZIP=OFF \
    -DLIBDEFLATE_BUILD_TESTS=OFF \
    -DLIBDEFLATE_USE_SHARED_LIB=OFF >/dev/null
cmake --build "${OUT_ROOT}/libdeflate/cmake_build" -j"$(nproc)" >/dev/null
cp "${OUT_ROOT}/libdeflate/cmake_build/libdeflate.a" "${OUT_ROOT}/libdeflate/libdeflate.a"
cp "${OUT_ROOT}/libdeflate/cmake_build/compile_commands.json" "${OUT_ROOT}/libdeflate/compile_commands.json"

# 2. liblz4 (explicit direct Clang invocations — zero Makefile flag surprises!)
LZ4_SRC_DIR="${RIVALS_DIR}/lz4/lib"
LZ4_CMDS=()
LZ4_OBJS=()
for f in lz4.c lz4hc.c lz4frame.c xxhash.c; do
    obj="${OUT_ROOT}/lz4/${f%.c}.o"
    cmd="${CLANG_BIN} ${COMMON_CFLAGS} -I${LZ4_SRC_DIR} -c ${LZ4_SRC_DIR}/${f} -o ${obj}"
    ${cmd}
    LZ4_CMDS+=("${cmd}")
    LZ4_OBJS+=("${obj}")
done
ar rcs "${OUT_ROOT}/lz4/liblz4.a" "${LZ4_OBJS[@]}"

# 3. simdjson (explicit direct Clang++ C++17 invocation matching bench_codecs.cpp!)
SJ_SRC="${RIVALS_DIR}/simdjson/singleheader/simdjson.cpp"
SJ_INC="${RIVALS_DIR}/simdjson/singleheader"
SJ_OBJ="${OUT_ROOT}/simdjson/simdjson.o"
SJ_CMD="${CLANGXX_BIN} ${COMMON_CXXFLAGS} -I${SJ_INC} -c ${SJ_SRC} -o ${SJ_OBJ}"
${SJ_CMD}
ar rcs "${OUT_ROOT}/simdjson/libsimdjson.a" "${SJ_OBJ}"

# 4. Validate ALL compile commands (HARD-FAIL if any -O0/-O1/-O2/-Os/-Oz appears!) and write build_manifest.json
python3 - "$RIVALS_DIR" "$CPU" "$CLANG_BIN" "$CLANGXX_BIN" "$COMMON_CFLAGS" "$COMMON_CXXFLAGS" "$OUT_ROOT" "$SJ_CMD" "${LZ4_CMDS[@]}" << 'PYEOF'
import hashlib, json, os, re, subprocess, sys

rivals_dir, cpu, clang_bin, clangxx_bin, cflags, cxxflags, out_root, sj_cmd = sys.argv[1:9]
lz4_cmds = sys.argv[9:]

def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def git_rev(repo):
    return subprocess.check_output(["git", "-C", repo, "rev-parse", "HEAD"], text=True).strip()

def find_libllvm(binary):
    out = subprocess.check_output(["ldd", binary], text=True)
    for line in out.splitlines():
        if "libLLVM" in line and "=>" in line:
            p = line.split("=>", 1)[1].strip().split()[0]
            return os.path.realpath(p)
    return ""

# Inspect every libdeflate compile command from CMake compile_commands.json
with open(os.path.join(out_root, "libdeflate", "compile_commands.json"), "r", encoding="utf-8") as f:
    ld_cc = json.load(f)

ld_cmds = [entry["command"] for entry in ld_cc]
all_cmds = [("libdeflate", c) for c in ld_cmds] + [("lz4", c) for c in lz4_cmds] + [("simdjson", sj_cmd)]

bad_opt = re.compile(r"(?:^|\s)-O(?:0|1|2|s|z)(?:\s|$)")
for lib, cmd in all_cmds:
    if bad_opt.search(cmd):
        raise SystemExit(f"FATAL: Disallowed optimization flag in {lib} compile command:\n  {cmd}")
    if " -O3 " not in f" {cmd} ":
        raise SystemExit(f"FATAL: Missing -O3 in {lib} compile command:\n  {cmd}")
    if f"-march={cpu}" not in cmd:
        raise SystemExit(f"FATAL: Missing -march={cpu} in {lib} compile command:\n  {cmd}")
    if cpu in ("x86-64", "x86-64-v3") and "-mtune=generic" not in cmd:
        raise SystemExit(f"FATAL: Missing -mtune=generic in {lib} compile command:\n  {cmd}")

clang_ver = subprocess.check_output([clang_bin, "--version"], text=True).splitlines()[0]
clangxx_ver = subprocess.check_output([clangxx_bin, "--version"], text=True).splitlines()[0]
clang_llvm = find_libllvm(clang_bin)
clangxx_llvm = find_libllvm(clangxx_bin)

manifest = {
    "cpu": cpu,
    "clang": clang_bin,
    "clang_version": clang_ver,
    "clang_libllvm": clang_llvm,
    "clang_libllvm_sha256": sha256_file(clang_llvm) if clang_llvm else "",
    "clangxx": clangxx_bin,
    "clangxx_version": clangxx_ver,
    "clangxx_libllvm": clangxx_llvm,
    "clangxx_libllvm_sha256": sha256_file(clangxx_llvm) if clangxx_llvm else "",
    "cflags": cflags,
    "cxxflags": cxxflags,
    "rivals": {
        "fast_float": {
            "commit": git_rev(os.path.join(rivals_dir, "fast_float")),
            "header_sha256": sha256_file(os.path.join(rivals_dir, "fast_float/include/fast_float/fast_float.h")),
        },
        "libdeflate": {
            "commit": git_rev(os.path.join(rivals_dir, "libdeflate")),
            "archive": os.path.join(out_root, "libdeflate/libdeflate.a"),
            "archive_sha256": sha256_file(os.path.join(out_root, "libdeflate/libdeflate.a")),
            "tu_count": len(ld_cmds),
            "compile_commands": ld_cmds,
        },
        "lz4": {
            "commit": git_rev(os.path.join(rivals_dir, "lz4")),
            "archive": os.path.join(out_root, "lz4/liblz4.a"),
            "archive_sha256": sha256_file(os.path.join(out_root, "lz4/liblz4.a")),
            "tu_count": len(lz4_cmds),
            "compile_commands": lz4_cmds,
        },
        "simdjson": {
            "commit": git_rev(os.path.join(rivals_dir, "simdjson")),
            "archive": os.path.join(out_root, "simdjson/libsimdjson.a"),
            "archive_sha256": sha256_file(os.path.join(out_root, "simdjson/libsimdjson.a")),
            "tu_count": 1,
            "compile_commands": [sj_cmd],
        },
    },
}

out_json = os.path.join(out_root, "build_manifest.json")
with open(out_json, "w", encoding="utf-8") as f:
    json.dump(manifest, f, indent=2)
print(f"Verified {len(all_cmds)} rival TUs (100% genuine -O3 -march={cpu}); wrote {out_json}")
PYEOF
