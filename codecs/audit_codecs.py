#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR MIT
"""Fail-closed audit & paired whole-block bootstrap summary for benchmarks/codecs/."""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import os
import random
import re
import shlex
import statistics
import subprocess
import sys
from collections import defaultdict


EXPECTED_MODULES = [
    "decimal_f64",
    "lz4_block",
    "lz4_frame",
    "zlib_checksum",
    "zlib_inflate_v2",
    "zlib_deflate_v2",
    "json_pull",
]


def sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def run_cmd(cmd: list[str], env: dict[str, str] | None = None) -> tuple[str, str]:
    res = subprocess.run(cmd, capture_output=True, text=True, check=False, env=env)
    if res.returncode != 0:
        raise RuntimeError(
            f"Command failed ({res.returncode}): {' '.join(cmd)}\n"
            f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}"
        )
    return res.stdout, res.stderr


def find_libllvm_ldd(binary: str) -> str | None:
    if not binary:
        return None
    out, _ = run_cmd(["ldd", binary])
    for line in out.splitlines():
        if "libLLVM" in line and "=>" in line:
            parts = line.split("=>", 1)[1].strip().split()
            if parts and os.path.exists(parts[0]):
                return os.path.realpath(parts[0])
    return None


HEX64_RE = re.compile(r"\A[0-9a-f]{64}\Z")
COMPILED_RIVALS = ("libdeflate", "lz4", "simdjson")


def find_libllvm_runtime_cmd(
    cmd: list[str], stdin_text: str, binary: str, strict: bool
) -> tuple[str | None, str, str]:
    """Observe actual runtime dynamic-loader resolution via LD_DEBUG=libs during codegen.
    Returns (resolved_path_or_None, method, error_detail).
    In strict mode, requires exit code 0 AND explicit LD_DEBUG 'calling init:' evidence (no ldd fallback).
    """
    if not binary:
        return (None, "none", "empty binary path")
    env = dict(os.environ)
    env["LD_DEBUG"] = "libs"
    res = subprocess.run(
        cmd,
        input=stdin_text,
        capture_output=True,
        text=True,
        check=False,
        env=env,
    )
    if res.returncode == 0:
        combined = res.stderr + "\n" + res.stdout
        for line in combined.splitlines():
            m = re.search(r"calling init:\s+(\S*libLLVM\S+)", line)
            if m and os.path.exists(m.group(1)):
                return (os.path.realpath(m.group(1)), "LD_DEBUG=libs", "")
        detail = f"probe exited 0 but no LD_DEBUG calling init libLLVM line observed for {binary}"
    else:
        detail = f"probe exited {res.returncode} for {binary}: {res.stderr.strip()[:200]}"
    if strict:
        return (None, "failed", detail)
    ldd_path = find_libllvm_ldd(binary)
    if ldd_path:
        return (ldd_path, "ldd_fallback", detail)
    return (None, "failed", detail)


SAFE_WARN_RE = re.compile(r"\A-W[a-z][a-z0-9-]*\Z")
SAFE_SRC_RE = re.compile(r"\A[^\n\r]+\.(?:c|cc|cpp|cxx)\Z")
SAFE_OBJ_RE = re.compile(r"\A[^\n\r]+\.o\Z")


def validate_rival_compile_cmd(
    rname: str, cmd: str, cpu: str, expected_compiler_path: str = ""
) -> tuple[list[str], str]:
    """Fail-closed strict allowlist validator for rival compile commands.
    Any flag outside the explicit verified -O3 compile flag set (including response files,
    -Xclang/-mllvm/-Wp overrides, conflicting -O/-march/-mtune/-std/-U/-flto spellings)
    is rejected by default. Returns (list_of_errors, canonical_source_path_or_empty).
    """
    errs: list[str] = []
    if not isinstance(cmd, str) or not cmd.strip():
        return ([f"Empty or non-string compile command in {rname}"], "")
    try:
        toks = shlex.split(cmd)
    except ValueError as e:
        return ([f"Malformed shell command in {rname}: {e} ({cmd})"], "")
    if len(toks) < 2:
        return ([f"Too few tokens in {rname} compile command: {cmd}"], "")

    # Pre-scan EVERY token for response files before consuming option operands
    for tok in toks:
        if tok.startswith("@"):
            errs.append(f"Disallowed response-file token {tok!r} in {rname}: {cmd}")

    compiler_base = os.path.basename(toks[0])
    if rname == "simdjson":
        if compiler_base != "clang++":
            errs.append(f"Unexpected C++ compiler {toks[0]!r} in simdjson (expected exact 'clang++'): {cmd}")
    else:
        if compiler_base != "clang":
            errs.append(f"Unexpected C compiler {toks[0]!r} in {rname} (expected exact 'clang'): {cmd}")
    if expected_compiler_path:
        if not os.path.exists(toks[0]) or os.path.realpath(toks[0]) != expected_compiler_path:
            errs.append(
                f"Rival {rname} compiler path {toks[0]!r} does not resolve to audited compiler {expected_compiler_path!r}: {cmd}"
            )

    args = toks[1:]
    has_c_flag = False
    has_fpic = False
    has_fno_lto = False
    has_ndebug = False
    opt_count = 0
    march_count = 0
    mtune_count = 0
    c_std_count = 0
    cxx_std_count = 0
    out_objs: list[str] = []
    sources: list[str] = []

    exp_march = f"-march={cpu}"
    allowed_mtune = {"-mtune=generic"} if cpu in ("x86-64", "x86-64-v3") else {f"-mtune={cpu}", "-mtune=generic"}

    i = 0
    while i < len(args):
        t = args[i]
        if t.startswith("@"):
            i += 1
            continue
        if t == "-c":
            has_c_flag = True
        elif t == "-O3":
            opt_count += 1
        elif t == exp_march:
            march_count += 1
        elif t in allowed_mtune:
            mtune_count += 1
        elif t == "-fPIC":
            has_fpic = True
        elif t == "-fno-lto":
            has_fno_lto = True
        elif t == "-DNDEBUG":
            has_ndebug = True
        elif rname == "simdjson" and t == "-std=c++17":
            cxx_std_count += 1
        elif rname != "simdjson" and t in ("-std=gnu11", "-std=c11", "-std=c99"):
            c_std_count += 1
        elif SAFE_WARN_RE.fullmatch(t):
            pass
        elif t == "-I":
            if i + 1 >= len(args) or args[i + 1].startswith("-") or args[i + 1].startswith("@"):
                errs.append(f"Invalid '-I' operand in {rname}: {cmd}")
            i += 2
            continue
        elif t.startswith("-I") and len(t) > 2:
            if t[2:].startswith("@"):
                errs.append(f"Disallowed response-file include {t!r} in {rname}: {cmd}")
        elif t == "-o":
            if i + 1 >= len(args) or args[i + 1].startswith("-") or args[i + 1].startswith("@") or not SAFE_OBJ_RE.fullmatch(args[i + 1]):
                errs.append(f"Invalid '-o' operand in {rname}: {cmd}")
            else:
                out_objs.append(args[i + 1])
            i += 2
            continue
        elif not t.startswith("-"):
            if not SAFE_SRC_RE.fullmatch(t):
                errs.append(f"Invalid source file operand {t!r} in {rname}: {cmd}")
            else:
                sources.append(t)
        else:
            errs.append(f"Disallowed/unrecognized compile flag {t!r} in {rname}: {cmd}")
        i += 1

    if not has_c_flag:
        errs.append(f"Missing '-c' compile flag in {rname}: {cmd}")
    if opt_count < 1:
        errs.append(f"Missing required '-O3' flag in {rname}: {cmd}")
    if march_count < 1:
        errs.append(f"Missing required '{exp_march}' flag in {rname}: {cmd}")
    if cpu in ("x86-64", "x86-64-v3") and mtune_count < 1:
        errs.append(f"Missing required '-mtune=generic' flag in {rname}: {cmd}")
    if not has_fpic:
        errs.append(f"Missing required '-fPIC' flag in {rname}: {cmd}")
    if not has_fno_lto:
        errs.append(f"Missing required '-fno-lto' flag in {rname}: {cmd}")
    if not has_ndebug:
        errs.append(f"Missing required '-DNDEBUG' flag in {rname}: {cmd}")
    if rname == "simdjson" and cxx_std_count != 1:
        errs.append(f"Missing or duplicate '-std=c++17' flag in simdjson: {cmd}")
    if rname != "simdjson" and c_std_count > 1:
        errs.append(f"Duplicate C standard flag in {rname}: {cmd}")
    if len(out_objs) != 1:
        errs.append(f"Expected exactly 1 '-o <obj>.o' output in {rname}, got {out_objs}: {cmd}")
    if len(sources) != 1:
        errs.append(f"Expected exactly 1 source file operand in {rname}, got {sources}: {cmd}")
        return (errs, "")

    src = sources[0]
    canon_src = os.path.realpath(src) if os.path.exists(src) else os.path.normpath(src)
    return (errs, canon_src)


def resolve_bin(name: str) -> str:
    if os.path.exists(name):
        return os.path.realpath(name)
    out, _ = run_cmd(["which", name])
    return os.path.realpath(out.strip())


def inspect_symbol_alignment(bench_bin: str) -> dict:
    """Report actual linked symbol alignments (16B and 64B) for Rhenium vs rival functions."""
    out, _ = run_cmd(["nm", "-n", bench_bin])
    groups = {
        "rhn_*": [],
        "libdeflate_*": [],
        "LZ4*": [],
    }
    for line in out.splitlines():
        parts = line.split()
        if len(parts) < 3 or parts[1] not in ("T", "t"):
            continue
        addr = int(parts[0], 16)
        sym = parts[2]
        if sym.startswith("rhn_"):
            groups["rhn_*"].append(addr)
        elif sym.startswith("libdeflate_"):
            groups["libdeflate_*"].append(addr)
        elif sym.startswith("LZ4"):
            groups["LZ4*"].append(addr)
    res = {}
    for g, addrs in groups.items():
        res[g] = {
            "count": len(addrs),
            "aligned_16": sum(1 for a in addrs if (a & 15) == 0),
            "aligned_64": sum(1 for a in addrs if (a & 63) == 0),
        }
    return res


def audit_build(
    bdir: str,
    cpu: str,
    rheniumc: str,
    clang: str,
    clangxx: str,
    verify_cert: str,
    objdump: str,
    manifest_in: dict,
    rivals_manifest_path: str,
    strict: bool,
) -> dict:
    report: dict = {
        "cpu_target": cpu,
        "bdir": os.path.realpath(bdir),
        "strict": strict,
        "checks": {},
        "certificates": {},
        "nm_u": {},
        "provenance": {},
        "errors": [],
    }
    errors: list[str] = report["errors"]

    if strict:
        schema_ver = manifest_in.get("schema_version")
        if schema_ver != 3:
            errors.append(f"Strict mode: unsupported or missing manifest schema_version={schema_ver!r} (expected 3)")

    bench_bin = os.path.join(bdir, "bench_codecs")
    if os.path.exists(bench_bin):
        report["provenance"]["bench_bin_sha256"] = sha256_file(bench_bin)
        report["checks"]["linked_function_alignment"] = inspect_symbol_alignment(bench_bin)
    else:
        errors.append(f"Missing benchmark binary: {bench_bin}")

    # 1. Actual runtime LD_DEBUG=libs libLLVM identity across rheniumc, clang, AND clang++
    clang_path = resolve_bin(clang)
    clangxx_path = resolve_bin(clangxx)
    rhn_path = resolve_bin(rheniumc)

    clang_llvm, clang_meth, clang_err = find_libllvm_runtime_cmd(
        [clang_path, "-x", "c", "-", "-S", "-emit-llvm", "-o", "/dev/null"],
        "int f(void) { return 0; }\n",
        clang_path,
        strict,
    )
    clangxx_llvm, clangxx_meth, clangxx_err = find_libllvm_runtime_cmd(
        [clangxx_path, "-x", "c++", "-", "-S", "-emit-llvm", "-o", "/dev/null"],
        "int f() { return 0; }\n",
        clangxx_path,
        strict,
    )
    rhn_llvm, rhn_meth, rhn_err = find_libllvm_runtime_cmd(
        [rhn_path, "--emit-ir", "-", "--emit-obj=/dev/null"],
        "module _probe; pub i32 f() { return 0; }\n",
        rhn_path,
        strict,
    )

    report["provenance"]["rheniumc"] = rhn_path
    report["provenance"]["clang"] = clang_path
    report["provenance"]["clangxx"] = clangxx_path

    if not clang_llvm or not clangxx_llvm or not rhn_llvm:
        errors.append(
            f"Could not resolve runtime libLLVM paths: "
            f"clang=({clang_llvm}, {clang_meth}, {clang_err}), "
            f"clang++=({clangxx_llvm}, {clangxx_meth}, {clangxx_err}), "
            f"rhenium=({rhn_llvm}, {rhn_meth}, {rhn_err})"
        )
    else:
        c_hash = sha256_file(clang_llvm)
        cxx_hash = sha256_file(clangxx_llvm)
        r_hash = sha256_file(rhn_llvm)
        identical = (c_hash == r_hash == cxx_hash)
        report["checks"]["libllvm"] = {
            "clang_libllvm_runtime": clang_llvm,
            "clang_method": clang_meth,
            "clangxx_libllvm_runtime": clangxx_llvm,
            "clangxx_method": clangxx_meth,
            "rhenium_libllvm_runtime": rhn_llvm,
            "rhenium_method": rhn_meth,
            "clang_sha256": c_hash,
            "clangxx_sha256": cxx_hash,
            "rhenium_sha256": r_hash,
            "identical": identical,
        }
        if not identical:
            errors.append(
                f"libLLVM SHA-256 mismatch: clang={c_hash[:16]} clang++={cxx_hash[:16]} rhenium={r_hash[:16]}"
            )
        if strict and (clang_meth != "LD_DEBUG=libs" or clangxx_meth != "LD_DEBUG=libs" or rhn_meth != "LD_DEBUG=libs"):
            errors.append(
                f"Strict mode requires LD_DEBUG=libs resolution on all 3 compilers: "
                f"clang={clang_meth} clang++={clangxx_meth} rhenium={rhn_meth}"
            )

    # 2. Verify exact 7 expected modules (cert + IR + object + header) with default kernel-only verifier
    expected_mods = manifest_in.get("expected_modules", EXPECTED_MODULES)
    rhn_dir = os.path.join(bdir, "rhenium")
    if not os.path.isdir(rhn_dir):
        errors.append(f"Missing Rhenium build dir: {rhn_dir}")
        return report

    found_certs = sorted(f[:-7] for f in os.listdir(rhn_dir) if f.endswith(".rhcert"))
    if sorted(expected_mods) != found_certs:
        errors.append(f"Module set mismatch: expected={sorted(expected_mods)} found={found_certs}")

    total_obligations = 0
    total_domain_steps = 0
    verified_modules = 0
    forbidden_syms = {"malloc", "calloc", "realloc", "free", "abort", "__rhn_abort", "__assert_fail"}
    forbidden_insns = re.compile(r"\b(ud2|int3)\b")

    for mod in expected_mods:
        cpath = os.path.join(rhn_dir, f"{mod}.rhcert")
        opath = os.path.join(rhn_dir, f"{mod}.o")
        llpath = os.path.join(rhn_dir, f"{mod}.ll")
        hpath = os.path.join(rhn_dir, f"{mod}.h")

        for req_p in (cpath, opath, llpath, hpath):
            if not os.path.exists(req_p):
                errors.append(f"Missing required artifact for {mod}: {req_p}")

        if os.path.exists(cpath):
            try:
                out, _ = run_cmd([verify_cert, cpath])
                status_lines = [ln.strip() for ln in out.splitlines() if ln.strip().startswith("status:")]
                ob_lines = [ln.strip() for ln in out.splitlines() if ln.strip().startswith("obligations:")]
                status_ok = status_lines == ["status: VERIFIED (kernel-only, 0 prover-trusted steps)"]
                mv = re.search(r"^certificate:\s+\S+\s+\(v(\d+),", out, re.M)
                cert_ver = int(mv.group(1)) if mv else 0
                m = (
                    re.fullmatch(
                        r"obligations:\s*(\d+)\s*\(elementary=(\d+)\s*\[[^\]]*\],\s*domain_step=(\d+)\)",
                        ob_lines[0],
                    )
                    if len(ob_lines) == 1
                    else None
                )
                if not m:
                    errors.append(f"Could not parse unique certificate summary for {mod}: {out}")
                else:
                    ob, elem, dstep = int(m.group(1)), int(m.group(2)), int(m.group(3))
                    ok = (status_ok and dstep == 0 and ob == elem)
                    total_obligations += ob
                    total_domain_steps += dstep
                    if ok:
                        verified_modules += 1
                    report["certificates"][f"{mod}.rhcert"] = {
                        "format_version": cert_ver,
                        "obligations": ob,
                        "elementary": elem,
                        "domain_step": dstep,
                        "kernel_only_pass": ok,
                    }
                    if not ok:
                        errors.append(f"Kernel-only certificate verification failed for {mod}: {out}")
            except RuntimeError as e:
                errors.append(str(e))

        if os.path.exists(opath):
            nm_out, _ = run_cmd(["nm", "-u", opath])
            undefs = sorted(line.strip().split()[-1] for line in nm_out.splitlines() if line.strip())
            report["nm_u"][f"{mod}.o"] = undefs
            bad_syms = [s for s in undefs if s in forbidden_syms or s.startswith("__rhn_rt_") or "alloc" in s]
            if bad_syms:
                errors.append(f"Forbidden undefined runtime/alloc symbols in {mod}.o: {bad_syms}")

            dis, _ = run_cmd([objdump, "-d", opath])
            bad_lines = [ln.strip() for ln in dis.splitlines() if forbidden_insns.search(ln)]
            if bad_lines:
                errors.append(f"Forbidden trap instructions in {mod}.o: {bad_lines[:5]}")

        if os.path.exists(llpath):
            with open(llpath, "r", encoding="utf-8", errors="ignore") as f:
                ll = f.read()
            if "llvm.trap" in ll or "llvm.ubsantrap" in ll:
                errors.append(f"IR {llpath} contains llvm.trap / llvm.ubsantrap")

    report["checks"]["kernel_only_certs"] = {
        "modules": verified_modules,
        "expected_modules": len(expected_mods),
        "total_obligations": total_obligations,
        "total_domain_steps": total_domain_steps,
    }

    # 3. Rival build provenance check (enforces exact TU command inventory & complete declared flags)
    if rivals_manifest_path and os.path.exists(rivals_manifest_path):
        report["provenance"]["rivals_manifest"] = os.path.realpath(rivals_manifest_path)
        report["provenance"]["rivals_manifest_sha256"] = sha256_file(rivals_manifest_path)
        with open(rivals_manifest_path, "r", encoding="utf-8") as f:
            rm = json.load(f)
        if rm.get("cpu") != cpu:
            errors.append(f"Rivals manifest CPU mismatch: {rm.get('cpu')} vs {cpu}")
        if "libllvm" in report["checks"]:
            exp_ll = report["checks"]["libllvm"]["clang_sha256"]
            if rm.get("clang_libllvm_sha256") != exp_ll or rm.get("clangxx_libllvm_sha256") != exp_ll:
                errors.append("Rivals built against different libLLVM than benchmark driver!")

        pinned_rivals = manifest_in.get("rivals", {})
        expected_tu_counts = manifest_in.get("expected_rival_tu_counts", {"libdeflate": 11, "lz4": 4, "simdjson": 1})
        rival_status = {}
        for rname in ("fast_float", "libdeflate", "lz4", "simdjson"):
            rent = rm.get("rivals", {}).get(rname)
            if not isinstance(rent, dict):
                errors.append(f"Missing rival {rname} in {rivals_manifest_path}")
                continue
            exp_commit = pinned_rivals.get(rname, {}).get("commit", "")
            if exp_commit and rent.get("commit") != exp_commit:
                errors.append(f"Rival {rname} commit mismatch: {rent.get('commit')} vs pinned {exp_commit}")

            cmds_ok = True
            if rname == "fast_float":
                hsha = rent.get("header_sha256", "")
                if not isinstance(hsha, str) or not HEX64_RE.fullmatch(hsha):
                    errors.append(f"Missing or invalid header_sha256 for header-only rival fast_float: {hsha!r}")
                    cmds_ok = False
                rival_status[rname] = {
                    "commit": rent.get("commit", ""),
                    "tu_count": 0,
                    "archive_sha256": hsha,
                    "verified_o3": cmds_ok,
                }
                continue

            # Compiled static rivals MUST unconditionally supply archive + archive_sha256 + exact TU compile_commands
            ap = rent.get("archive")
            asha = rent.get("archive_sha256", "")
            if not isinstance(ap, str) or not ap:
                errors.append(f"Missing required 'archive' path for compiled rival {rname}")
                cmds_ok = False
            elif not os.path.exists(ap):
                errors.append(f"Missing rival archive {ap}")
                cmds_ok = False
            elif not isinstance(asha, str) or not HEX64_RE.fullmatch(asha):
                errors.append(f"Missing or invalid archive_sha256 for compiled rival {rname}: {asha!r}")
                cmds_ok = False
            else:
                ah = sha256_file(ap)
                if ah != asha:
                    errors.append(f"Rival archive SHA-256 mismatch for {rname}: {ah} vs manifest")
                    cmds_ok = False

            cmds = rent.get("compile_commands")
            exp_tus = int(expected_tu_counts.get(rname, 1))
            if not isinstance(cmds, list) or len(cmds) != exp_tus or rent.get("tu_count") != exp_tus:
                got_len = len(cmds) if isinstance(cmds, list) else -1
                errors.append(
                    f"Rival {rname} compile_commands count mismatch: got {got_len} (tu_count={rent.get('tu_count')}), expected {exp_tus}"
                )
                cmds_ok = False
            else:
                seen_sources: set[str] = set()
                exp_cc = clangxx_path if rname == "simdjson" else clang_path
                for cmd in cmds:
                    cmd_errs, src_path = validate_rival_compile_cmd(rname, cmd, cpu, exp_cc)
                    if cmd_errs:
                        errors.extend(cmd_errs)
                        cmds_ok = False
                    if src_path:
                        seen_sources.add(src_path)
                if len(seen_sources) != exp_tus:
                    errors.append(
                        f"Rival {rname} distinct source TU count mismatch: got {len(seen_sources)}, expected {exp_tus}"
                    )
                    cmds_ok = False

            rival_status[rname] = {
                "commit": rent.get("commit", ""),
                "tu_count": len(cmds) if isinstance(cmds, list) else 0,
                "archive_sha256": asha if isinstance(asha, str) else "",
                "verified_o3": cmds_ok,
            }
        report["checks"]["rivals_provenance"] = rival_status
    elif strict:
        errors.append("Strict mode requires --rivals-manifest (build_manifest.json from build_rivals.sh)")

    # 4. Clang A/A .text byte-exact identity
    aa_a = os.path.join(bdir, "aa", "aa_a.o")
    aa_b = os.path.join(bdir, "aa", "aa_b.o")
    if os.path.exists(aa_a) and os.path.exists(aa_b):
        def text_bytes(obj: str) -> bytes:
            return subprocess.check_output(["objcopy", "-O", "binary", "--only-section=.text", obj, "/dev/stdout"])
        ta, tb = text_bytes(aa_a), text_bytes(aa_b)
        report["checks"]["clang_aa_text_identical"] = (ta == tb and len(ta) > 0)
        report["checks"]["clang_aa_text_bytes"] = len(ta)
        if ta != tb or len(ta) == 0:
            errors.append(f"Clang A/A .text mismatch: len(a)={len(ta)} len(b)={len(tb)}")
    else:
        errors.append("Missing Clang A/A control objects")

    return report


def paired_block_bootstrap_ratio_ci(
    var_blocks: dict[int, tuple[float, float]],
    base_blocks: dict[int, tuple[float, float]],
    n_boot: int = 4000,
    seed: int = 20261231,
) -> tuple[float, float, float, float]:
    """True paired whole-block bootstrap 95% CI.
    Each block b combines its ABBA forward+reverse halves:
      T_var[b]  = var_fwd[b]  + var_rev[b]
      T_base[b] = base_fwd[b] + base_rev[b]
    Resamples whole blocks jointly with replacement to preserve ABBA drift cancellation.
    """
    common = sorted(set(var_blocks.keys()) & set(base_blocks.keys()))
    n = len(common)
    if n == 0:
        return (0.0, 0.0, 0.0, 0.0)

    v_tot = [var_blocks[b][0] + var_blocks[b][1] for b in common]
    b_tot = [base_blocks[b][0] + base_blocks[b][1] for b in common]
    block_ratios = [b_tot[i] / v_tot[i] for i in range(n) if v_tot[i] > 0]

    med_v = statistics.median(v_tot)
    med_b = statistics.median(b_tot)
    pt = med_b / med_v if med_v > 0 else 0.0
    med_br = statistics.median(block_ratios) if block_ratios else 0.0

    if n == 1:
        return (pt, pt, pt, med_br)

    rng = random.Random(seed)
    boot_ratios = []
    for _ in range(n_boot):
        idxs = [rng.randrange(n) for _ in range(n)]
        sv = statistics.median(v_tot[i] for i in idxs)
        sb = statistics.median(b_tot[i] for i in idxs)
        if sv > 0:
            boot_ratios.append(sb / sv)
    boot_ratios.sort()
    lo = boot_ratios[int(0.025 * len(boot_ratios))]
    hi = boot_ratios[int(0.975 * len(boot_ratios))]
    return (pt, lo, hi, med_br)


def summarize_and_validate_csv(
    csv_path: str,
    manifest_in: dict,
    report: dict,
    strict: bool,
    expected_blocks: int,
) -> str:
    errors: list[str] = report["errors"]
    report["provenance"]["samples_csv_sha256"] = sha256_file(csv_path)

    rows = []
    with open(csv_path, "r", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for r in reader:
            rows.append(r)

    if not rows:
        errors.append(f"Empty samples CSV: {csv_path}")
        return ""

    gates = manifest_in.get("gates", {})
    min_blocks = max(expected_blocks, int(gates.get("min_blocks", 8))) if strict else max(1, expected_blocks)
    aa_pt_tol = float(gates.get("aa_point_tolerance", 0.05))
    aa_ci_tol = float(gates.get("aa_ci_tolerance", 0.10))
    max_spread_limit = float(gates.get("max_variant_block_spread", 1.25))

    by_sv: dict[tuple[str, str, str], dict[int, dict[int, float]]] = defaultdict(lambda: defaultdict(dict))
    meta: dict[tuple[str, str, str], dict] = {}
    wl_order: list[tuple[str, str]] = []
    wl_vars: dict[tuple[str, str], list[str]] = defaultdict(list)
    wl_row_span: dict[tuple[str, str], list[int]] = {}
    prev_wl: tuple[str, str] | None = None
    completed_wls: set[tuple[str, str]] = set()

    for idx, r in enumerate(rows):
        suite, wl, var = r["suite"], r["workload"], r["variant"]
        blk, half = int(r["block"]), int(r["half"])
        elapsed = float(r["elapsed_ns"])
        units = float(r["units"])
        unit_name = r["unit_name"]
        out_bytes = int(r["out_bytes"])
        sha = r["sha256"]
        pok = int(r["parity_ok"])

        cur_wl = (suite, wl)
        if cur_wl != prev_wl:
            if prev_wl is not None:
                completed_wls.add(prev_wl)
            if strict and cur_wl in completed_wls:
                errors.append(f"Strict mode: workload {suite}/{wl} re-entered out of chronological order at row {idx}")
            prev_wl = cur_wl
        if cur_wl not in wl_row_span:
            wl_row_span[cur_wl] = [idx, idx]
        else:
            wl_row_span[cur_wl][1] = idx

        if half not in (0, 1):
            errors.append(f"Row {idx}: invalid half={half}")
            continue
        if not math.isfinite(elapsed) or elapsed <= 0.0:
            errors.append(f"Row {idx} ({suite}/{wl}/{var}): non-positive or non-finite elapsed_ns={elapsed}")
        if not math.isfinite(units) or units <= 0.0:
            errors.append(f"Row {idx} ({suite}/{wl}/{var}): invalid units={units}")
        if pok != 1:
            errors.append(f"Row {idx} ({suite}/{wl}/{var}): parity_ok={pok} != 1")
        if not sha or not HEX64_RE.fullmatch(sha):
            errors.append(f"Row {idx} ({suite}/{wl}/{var}): invalid hex sha256={sha!r}")

        key = (suite, wl, var)
        if half in by_sv[key][blk]:
            errors.append(f"Duplicate observation for {key} block={blk} half={half}")
        by_sv[key][blk][half] = elapsed

        if key not in meta:
            meta[key] = {
                "units": units,
                "unit_name": unit_name,
                "out_bytes": out_bytes,
                "sha256": sha,
                "parity_ok": pok,
            }
        else:
            m = meta[key]
            if m["units"] != units or m["unit_name"] != unit_name or m["out_bytes"] != out_bytes or m["sha256"] != sha:
                errors.append(f"Inconsistent metadata in CSV for {key} at row {idx}")

        if (suite, wl) not in wl_vars:
            wl_order.append((suite, wl))
        if var not in wl_vars[(suite, wl)]:
            wl_vars[(suite, wl)].append(var)

    # Strict workload x variant x A/A checkpoint inventory enforcement!
    expected_workloads = manifest_in.get("expected_workloads", {})
    expected_aa = manifest_in.get("expected_aa_checkpoints", [])
    if strict:
        observed_wl_keys = {f"{s}/{w}" for (s, w) in wl_order}
        exp_wl_keys = set(expected_workloads.keys())
        missing_wls = sorted(exp_wl_keys - observed_wl_keys)
        extra_wls = sorted(observed_wl_keys - exp_wl_keys)
        if missing_wls:
            errors.append(f"Strict mode: missing expected workloads in CSV: {missing_wls}")
        if extra_wls:
            errors.append(f"Strict mode: unexpected workloads in CSV: {extra_wls}")
        for wl_key, exp_vars in expected_workloads.items():
            s, w = wl_key.split("/", 1)
            obs_vars = wl_vars.get((s, w), [])
            if set(obs_vars) != set(exp_vars):
                errors.append(f"Strict mode: variant mismatch for {wl_key}: got {obs_vars}, expected {exp_vars}")
        for ck in expected_aa:
            if f"aa_control/{ck}" not in observed_wl_keys:
                errors.append(f"Strict mode: missing mandatory A/A checkpoint 'aa_control/{ck}'")

        # Enforce chronological distribution of EVERY row against the 4 A/A checkpoint spans
        if expected_aa == ["checksum_1m_start", "checksum_1m_mid_lz4", "checksum_1m_mid_zlib", "checksum_1m_end"]:
            aa_tuples = [("aa_control", ck) for ck in expected_aa]
            if all(t in wl_row_span for t in aa_tuples):
                s_start, e_start = wl_row_span[aa_tuples[0]]
                s_lz4, e_lz4 = wl_row_span[aa_tuples[1]]
                s_zlib, e_zlib = wl_row_span[aa_tuples[2]]
                s_end, e_end = wl_row_span[aa_tuples[3]]
                if s_start != 0:
                    errors.append(f"Strict mode: A/A start checkpoint must begin at row 0 (got {s_start})")
                if e_end != len(rows) - 1:
                    errors.append(f"Strict mode: A/A end checkpoint must finish at final row {len(rows) - 1} (got {e_end})")
                if not (e_start < s_lz4 and e_lz4 < s_zlib and e_zlib < s_end):
                    errors.append(
                        f"Strict mode: A/A checkpoint spans out of chronological order: "
                        f"start=[{s_start},{e_start}] mid_lz4=[{s_lz4},{e_lz4}] mid_zlib=[{s_zlib},{e_zlib}] end=[{s_end},{e_end}]"
                    )
                for (s, w), (r_lo, r_hi) in wl_row_span.items():
                    if s in ("decimal", "lz4") and not (e_start < r_lo and r_hi < s_lz4):
                        errors.append(
                            f"Strict mode: {s}/{w} rows [{r_lo},{r_hi}] not strictly bracketed between start ({e_start}) and mid_lz4 ({s_lz4})"
                        )
                    elif s == "zlib" and not (e_lz4 < r_lo and r_hi < s_zlib):
                        errors.append(
                            f"Strict mode: {s}/{w} rows [{r_lo},{r_hi}] not strictly bracketed between mid_lz4 ({e_lz4}) and mid_zlib ({s_zlib})"
                        )
                    elif s == "json_pull" and not (e_zlib < r_lo and r_hi < s_end):
                        errors.append(
                            f"Strict mode: {s}/{w} rows [{r_lo},{r_hi}] not strictly bracketed between mid_zlib ({e_zlib}) and end ({s_end})"
                        )

    # Validate complete ABBA block pairs, uniform block counts >= min_blocks, AND cross-variant SHA-256 identity
    block_pairs: dict[tuple[str, str, str], dict[int, tuple[float, float]]] = {}
    exp_blk_set = set(range(min_blocks)) if strict else None
    for (suite, wl) in wl_order:
        vars_here = wl_vars[(suite, wl)]
        ref_sha = meta[(suite, wl, vars_here[0])]["sha256"]
        ref_blks = None
        for var in vars_here:
            key = (suite, wl, var)
            if meta[key]["sha256"] != ref_sha:
                errors.append(f"Cross-variant SHA-256 mismatch in {suite}/{wl}: {var} vs {vars_here[0]}")
            bp: dict[int, tuple[float, float]] = {}
            for blk, hmap in sorted(by_sv[key].items()):
                if 0 not in hmap or 1 not in hmap:
                    errors.append(f"Incomplete ABBA pair for {key} block={blk}")
                else:
                    bp[blk] = (hmap[0], hmap[1])
            block_pairs[key] = bp
            blks_set = set(bp.keys())
            if strict and len(blks_set) < min_blocks:
                errors.append(f"Strict mode: {key} has only {len(blks_set)} blocks (expected >= {min_blocks})")
            if strict and expected_blocks > 0 and blks_set != set(range(expected_blocks)):
                errors.append(f"Strict mode: {key} blocks {sorted(blks_set)} != expected 0..{expected_blocks - 1}")
            if ref_blks is None:
                ref_blks = blks_set
            elif blks_set != ref_blks:
                errors.append(f"Mismatched block sets in {suite}/{wl}: {var} has {sorted(blks_set)} vs {sorted(ref_blks)}")

    baselines = manifest_in.get("baselines", {})
    aa_checks = {}
    spread_stats = {"max_spread": 0.0, "worst_variant": "", "variants_over_limit": []}
    summary_rows = []

    lines = []
    lines.append("| Suite | Workload | Variant | Blocks | Median Metric | vs Baseline (95% Whole-Block CI) | Block Spread | Compressed Size / Delta | Parity |")
    lines.append("| --- | --- | --- | ---: | ---: | :---: | ---: | ---: | :---: |")

    for (suite, wl) in wl_order:
        vars_here = wl_vars[(suite, wl)]
        wl_key = f"{suite}/{wl}"
        base_var = baselines.get(wl_key)
        if not base_var or base_var not in vars_here:
            if strict:
                errors.append(f"Strict mode: declared baseline '{base_var}' missing for {wl_key} (observed: {vars_here})")
                continue
            base_var = next((v for v in vars_here if not v.startswith("rhenium")), vars_here[0])

        base_bp = block_pairs[(suite, wl, base_var)]
        base_out = meta[(suite, wl, base_var)]["out_bytes"]
        is_compress_wl = (
            suite in ("lz4", "zlib")
            and ("compress" in wl or "deflate" in wl)
            and "decompress" not in wl
            and "inflate" not in wl
        )

        for var in vars_here:
            bp = block_pairs[(suite, wl, var)]
            m = meta[(suite, wl, var)]
            n_blks = len(bp)
            per_blk_ns = [(t0 + t1) * 0.5 for (t0, t1) in bp.values()]
            med_ns = statistics.median(per_blk_ns) if per_blk_ns else 0.0
            min_ns = min(per_blk_ns) if per_blk_ns else 0.0
            max_ns = max(per_blk_ns) if per_blk_ns else 0.0
            spread = (max_ns / min_ns) if min_ns > 0.0 else 999.0

            if spread > spread_stats["max_spread"]:
                spread_stats["max_spread"] = round(spread, 4)
                spread_stats["worst_variant"] = f"{wl_key}/{var}"
            if strict and spread > max_spread_limit:
                spread_stats["variants_over_limit"].append({"variant": f"{wl_key}/{var}", "spread": round(spread, 4)})
                errors.append(
                    f"Stability gate FAILED on {wl_key}/{var}: whole-block max/min spread={spread:.3f}x > {max_spread_limit:.2f}x"
                )

            if m["unit_name"] == "floats":
                metric = f"{med_ns / m['units']:.2f} ns/float"
            else:
                mib = m["units"] / (1024.0 * 1024.0)
                metric = f"{mib / (med_ns * 1e-9):.1f} MiB/s" if med_ns > 0 else "0.0 MiB/s"

            if var == base_var:
                ratio_str = "1.00× (base)"
                pt, lo, hi, med_br = 1.0, 1.0, 1.0, 1.0
            else:
                pt, lo, hi, med_br = paired_block_bootstrap_ratio_ci(bp, base_bp)
                ratio_str = f"**{pt:.2f}×** [{lo:.2f}–{hi:.2f}]"

            # Enforce BOTH point ratio (<= 5%) AND 95% CI bounds (<= 10%) on ALL A/A checkpoints!
            if suite == "aa_control" and var != base_var:
                pt_ok = (1.0 - aa_pt_tol <= pt <= 1.0 + aa_pt_tol)
                ci_ok = (1.0 - aa_ci_tol <= lo and hi <= 1.0 + aa_ci_tol)
                aa_checks[wl] = {
                    "ratio": round(pt, 4),
                    "ci_lo": round(lo, 4),
                    "ci_hi": round(hi, 4),
                    "median_block_ratio": round(med_br, 4),
                    "within_point_5pct": pt_ok,
                    "within_ci_10pct": ci_ok,
                }
                if not pt_ok or not ci_ok:
                    errors.append(
                        f"A/A noise gate FAILED on {wl}: ratio={pt:.4f} [{lo:.4f}, {hi:.4f}] "
                        f"(require point within ±{aa_pt_tol*100:.0f}% and CI within ±{aa_ci_tol*100:.0f}%)"
                    )

            if is_compress_wl and base_out > 0 and m["out_bytes"] > 0:
                if var == base_var:
                    sz_str = f"{m['out_bytes']:,} B (base)"
                else:
                    pct = 100.0 * (m["out_bytes"] - base_out) / base_out
                    sz_str = f"{m['out_bytes']:,} B ({pct:+.2f}%)"
            else:
                sz_str = "—"

            sha_short = m["sha256"][:12]
            lines.append(
                f"| `{suite}` | `{wl}` | `{var}` | {n_blks} | {metric} | {ratio_str} | {spread:.2f}× | {sz_str} | `SHA256:{sha_short}` |"
            )
            summary_rows.append({
                "suite": suite,
                "workload": wl,
                "variant": var,
                "blocks": n_blks,
                "median_ns": round(med_ns, 2),
                "block_spread": round(spread, 4),
                "ratio_vs_base": round(pt, 4),
                "ci_lo": round(lo, 4),
                "ci_hi": round(hi, 4),
                "out_bytes": m["out_bytes"],
                "sha256": m["sha256"],
            })

    if strict and expected_aa:
        missing_aa_eval = [ck for ck in expected_aa if ck not in aa_checks]
        if missing_aa_eval:
            errors.append(f"Strict mode: unverified A/A checkpoints: {missing_aa_eval}")

    report["checks"]["aa_noise_floor"] = aa_checks
    report["checks"]["block_spread_gate"] = {
        "limit": max_spread_limit,
        **spread_stats,
        "passed": len(spread_stats["variants_over_limit"]) == 0,
    }
    report["summary"] = summary_rows
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("bdir", help="Build directory (e.g. build/x86-64-v3)")
    ap.add_argument("--cpu", default="x86-64-v3")
    ap.add_argument("--blocks", type=int, default=8, help="Expected ABBA block count in --strict mode")
    ap.add_argument("--rheniumc", default=os.environ.get("RHENIUMC", "rheniumc"))
    ap.add_argument("--clang", default=os.environ.get("CLANG", "clang"))
    ap.add_argument("--clangxx", default=os.environ.get("CLANGXX", "clang++"))
    ap.add_argument("--verify-cert", default=os.environ.get("RHENIUM_VERIFY_CERT", "rhenium-verify-cert"))
    ap.add_argument("--objdump", default=os.environ.get("LLVM_OBJDUMP", "llvm-objdump"))
    ap.add_argument("--manifest-in", default="manifest.json")
    ap.add_argument("--rivals-manifest", default="")
    ap.add_argument("--strict", action="store_true")
    ap.add_argument("--summarize", default="", help="Optional samples.csv path to validate and summarize")
    ap.add_argument("--json-out", default="", help="Optional path to write final audit JSON")
    args = ap.parse_args()

    manifest_in = {}
    if args.manifest_in and os.path.exists(args.manifest_in):
        with open(args.manifest_in, "r", encoding="utf-8") as f:
            manifest_in = json.load(f)

    rep = audit_build(
        args.bdir,
        args.cpu,
        args.rheniumc,
        args.clang,
        args.clangxx,
        args.verify_cert,
        args.objdump,
        manifest_in,
        args.rivals_manifest,
        args.strict,
    )

    table_md = ""
    if args.summarize:
        table_md = summarize_and_validate_csv(args.summarize, manifest_in, rep, args.strict, args.blocks)

    rep["passed"] = len(rep["errors"]) == 0
    if args.json_out:
        with open(args.json_out, "w", encoding="utf-8") as f:
            json.dump(rep, f, indent=2)

    print(f"=== Codec Benchmark Audit ({args.bdir}, cpu={args.cpu}, strict={args.strict}) ===")
    if "libllvm" in rep["checks"]:
        ll = rep["checks"]["libllvm"]
        print(
            f"  libLLVM identical (runtime LD_DEBUG x3): {ll['identical']} "
            f"({ll['rhenium_libllvm_runtime']}, sha256={ll['clang_sha256'][:16]}...)"
        )
    tot = rep["checks"].get("kernel_only_certs", {})
    print(
        f"  Kernel-only .rhcert certs: {tot.get('modules', 0)}/7 modules, "
        f"{tot.get('total_obligations', 0)} elementary obligations, "
        f"domain_step={tot.get('total_domain_steps', 0)}"
    )
    print(f"  Clang A/A .text identical: {rep['checks'].get('clang_aa_text_identical', False)}")
    if "rivals_provenance" in rep["checks"]:
        rp = rep["checks"]["rivals_provenance"]
        print(f"  Rivals verified -O3 ({len(rp)}/4): {', '.join(sorted(rp.keys()))}")
    if "linked_function_alignment" in rep["checks"]:
        al = rep["checks"]["linked_function_alignment"]
        print(
            f"  Linked alignment (16B/64B): rhn={al['rhn_*']['aligned_16']}/{al['rhn_*']['aligned_64']}/{al['rhn_*']['count']} "
            f"libdeflate={al['libdeflate_*']['aligned_16']}/{al['libdeflate_*']['aligned_64']}/{al['libdeflate_*']['count']} "
            f"LZ4={al['LZ4*']['aligned_16']}/{al['LZ4*']['aligned_64']}/{al['LZ4*']['count']}"
        )
    if "aa_noise_floor" in rep["checks"] and rep["checks"]["aa_noise_floor"]:
        parts = [f"{k}={v['ratio']:.3f}x[{v['ci_lo']:.3f}-{v['ci_hi']:.3f}]" for k, v in rep["checks"]["aa_noise_floor"].items()]
        print(f"  A/A checkpoints (±5% pt, ±10% CI): {', '.join(parts)}")
    if "block_spread_gate" in rep["checks"]:
        sp = rep["checks"]["block_spread_gate"]
        print(f"  Block spread gate (<={sp['limit']:.2f}x): max={sp['max_spread']:.3f}x ({sp['worst_variant']})")

    if not rep["passed"]:
        print("AUDIT FAILED:")
        for e in rep["errors"]:
            print(f"  - {e}")
        return 1

    print("AUDIT PASSED 100%!")
    if table_md:
        print("\n" + table_md)
    return 0


if __name__ == "__main__":
    sys.exit(main())
