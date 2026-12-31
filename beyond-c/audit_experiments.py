#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR MIT
"""Audit LLVM backend SHA-256 identity, IR/disassembly, ZMM fairness, 64B alignment, A/A identity, and zero traps."""

from __future__ import annotations

import hashlib
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

FORBIDDEN_IR = re.compile(
    r"llvm\.trap|llvm\.ubsantrap|@abort\b|@__assert_fail\b|rhenium_abort|rhenium_panic"
)
FORBIDDEN_ASM = re.compile(
    r"\bud2\b|\babort\b|__assert_fail|rhenium_abort|rhenium_panic"
)
VEC_REGS = re.compile(r"%(xmm|ymm|zmm)[0-9]+")
COND_JUMPS = re.compile(r"\b(je|jne|jg|jge|jl|jle|ja|jae|jb|jbe|js|jns|jo|jno)\b")
LLVM_OBJDUMP = os.environ.get("LLVM_OBJDUMP", "llvm-objdump")

PAIRS = [
    ("x8_block_ops", "x8_block_callee", "*__x8_block_avg", "c_clang_x8_block_avg_checked"),
    ("x8_block_driver", "x8_block_driver", "rhn_x8_frame", "c_clang_x8_frame_checked"),
    ("vertex_div12", "vertex_div12", "rhn_vertex_div12", "c_clang_vertex_div12_idiom"),
    ("hdr10_gain", "hdr10_gain", "rhn_hdr10_gain", "c_clang_hdr10_gain_idiom"),
    ("weekly_hist", "weekly_hist", "rhn_weekly_hist", "c_clang_weekly_hist_idiom"),
    ("down4_u32", "down4_u32", "rhn_down4_u32", "c_clang_down4_u32_natural"),
    ("rgb24_gray", "rgb24_gray", "rhn_rgb24_gray", "c_clang_rgb24_gray_natural"),
    ("norm24_f32", "norm24_avg12", "rhn_norm24_f32", "c_clang_norm24_f32_idiom"),
    ("avg12_u16", "norm24_avg12", "rhn_avg12_u16", "c_clang_avg12_u16_idiom"),
]

LINKED_SYMS = [
    "rhn_x8_frame", "c_clang_x8_frame_checked", "c_clang_x8_frame_checked_unrolled",
    "c_clang_x8_frame_inline_checked", "c_clang_x8_frame_unchecked",
    "c_aa_x8_frame_checked", "c_gcc_x8_frame_checked", "c_lto_x8_frame_checked",
    "rhn_vertex_div12", "c_clang_vertex_div12_idiom",
    "c_clang_vertex_div12_assume", "c_clang_vertex_div12_magic", "c_aa_vertex_div12_idiom", "c_gcc_vertex_div12_idiom",
    "rhn_hdr10_gain", "c_clang_hdr10_gain_idiom",
    "c_clang_hdr10_gain_masked", "c_clang_hdr10_gain_assume", "c_clang_hdr10_gain_trunc16",
    "c_aa_hdr10_gain_idiom", "c_gcc_hdr10_gain_idiom",
    "rhn_weekly_hist", "c_clang_weekly_hist_idiom",
    "c_clang_weekly_hist_assume", "c_clang_weekly_hist_masked", "c_clang_weekly_hist_magic",
    "c_clang_weekly_hist_magic_full", "cxx_weekly_hist_unfixed_enum", "cxx_weekly_hist_fixed_enum",
    "c_aa_weekly_hist_idiom", "c_gcc_weekly_hist_idiom",
    "rhn_down4_u32", "c_clang_down4_u32_natural", "c_clang_down4_u32_tuned",
    "c_aa_down4_u32_natural", "c_gcc_down4_u32_natural",
    "rhn_rgb24_gray", "c_clang_rgb24_gray_natural", "c_clang_rgb24_gray_tuned",
    "c_aa_rgb24_gray_natural", "c_gcc_rgb24_gray_natural",
    "rhn_norm24_f32", "c_clang_norm24_f32_idiom", "c_clang_norm24_f32_cast",
    "cxx_norm24_f32_unfixed_enum", "c_aa_norm24_f32_idiom",
    "rhn_avg12_u16", "c_clang_avg12_u16_idiom", "c_aa_avg12_u16_idiom",
]


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def run_out(cmd: list[str]) -> str:
    return subprocess.check_output(cmd, text=True, stderr=subprocess.STDOUT)


def find_ldd_libllvm(binary: str) -> Path | None:
    resolved = shutil.which(binary) or binary
    if not Path(resolved).exists():
        return None
    for ln in run_out(["ldd", resolved]).splitlines():
        if "libLLVM" in ln and "=>" in ln:
            cand = ln.split("=>")[1].strip().split()[0]
            p = Path(cand).resolve()
            if p.exists():
                return p
    return None


def parse_func_disasm(obj: Path, sym: str) -> tuple[bool, int, list[str]]:
    nm_out = run_out(["nm", "-S", "--defined-only", str(obj)])
    found = False
    size_bytes = 0
    exact_sym = sym
    for line in nm_out.splitlines():
        parts = line.split()
        if len(parts) >= 4 and (
            parts[3] == sym or (sym.startswith("*") and parts[3].endswith(sym[1:]))
        ):
            found = True
            size_bytes = int(parts[1], 16)
            exact_sym = parts[3]
            break
    if not found:
        return False, 0, []
    asm = run_out([LLVM_OBJDUMP, "-d", "--no-show-raw-insn", f"--disassemble-symbols={exact_sym}", str(obj)])
    insns = [ln.strip() for ln in asm.splitlines() if re.match(r"^\s*[0-9a-f]+:", ln)]
    return True, size_bytes, insns


def extract_text_bytes(obj: Path) -> bytes:
    out = run_out([LLVM_OBJDUMP, "-s", "-j", ".text", str(obj)])
    raw = bytearray()
    for ln in out.splitlines():
        m = re.match(r"^\s*[0-9a-f]+\s+((?:[0-9a-f]{2,8}\s+){1,4})", ln)
        if m:
            raw.extend(bytes.fromhex(m.group(1).replace(" ", "")))
    return bytes(raw)


def aarch64_audit(bdir: Path) -> int:
    print("=== AArch64 Cross-Compiled Disassembly Audit ===")
    print(f"{'Kernel':<22} {'Rhn B/ins':>12} {'Clg B/ins':>12}  Rhn key ops | Clg key ops")
    print("-" * 96)
    key_re = re.compile(r"\b(ld3|st3|ld4|st4|mul|umull|umull2|umlal|umlal2|ushr|rshrn|rshrn2|urhadd|uaddl|ucvtf|scvtf|udiv)\b")
    for rmod, cmod, rsym, csym in PAIRS:
        rf, rsz, rins = parse_func_disasm(bdir / "rhenium" / f"{rmod}.o", rsym)
        cf, csz, cins = parse_func_disasm(bdir / "clang" / f"{cmod}.o", csym)
        rops = sorted(set(key_re.findall("\n".join(rins))))
        cops = sorted(set(key_re.findall("\n".join(cins))))
        label = "x8_block_avg" if rsym.startswith("*") else rsym
        print(f"{label:<22} {rsz:>5}/{len(rins):>4}   {csz:>5}/{len(cins):>4}   {','.join(rops) or 'scalar'} | {','.join(cops) or 'scalar'}")
        if not rf or not cf:
            return 1
    return 0


def main() -> int:
    if len(sys.argv) >= 3 and sys.argv[1] == "--aarch64":
        return aarch64_audit(Path(sys.argv[2]))
    if len(sys.argv) < 2:
        print(f"Usage: {sys.argv[0]} [--aarch64] <build_dir>", file=sys.stderr)
        return 2

    bdir = Path(sys.argv[1])
    failed = False

    print("=== Backend Identity ===")
    clang_bin = os.environ.get("CLANG", "clang")
    clang_lib = find_ldd_libllvm(clang_bin)
    env_lib = os.environ.get("RHENIUM_LLVM_LIBRARY", "").strip()
    rhn_lib = Path(env_lib).resolve() if env_lib else find_ldd_libllvm(os.environ.get("RHENIUMC", "rheniumc"))
    if rhn_lib and rhn_lib.exists() and clang_lib and clang_lib.exists():
        rhn_sha = sha256_file(rhn_lib)
        clang_sha = sha256_file(clang_lib)
        print(f"Rhenium libLLVM : {rhn_lib} (sha256={rhn_sha})")
        print(f"Clang libLLVM   : {clang_lib} (sha256={clang_sha})")
        if rhn_sha != clang_sha:
            print("ERROR: libLLVM SHA-256 mismatch!")
            failed = True
        else:
            print("Backend match   : PASS (identical SHA-256)")
    else:
        print(f"ERROR: Could not resolve shared libLLVM for both compilers (rhn={rhn_lib}, clang={clang_lib})")
        failed = True

    print("\n=== Codegen, Vector-Width Fairness & Zero-Trap Audit ===")
    print(f"{'Kernel':<22} {'Rhn B/ins/jcc':>15} {'Clg B/ins/jcc':>15} {'Rhn vec':>10} {'Clg vec':>10} {'Traps':>6}")
    print("-" * 86)
    for rmod, cmod, rsym, csym in PAIRS:
        rhn_o = bdir / "rhenium" / f"{rmod}.o"
        clg_o = bdir / "clang" / f"{cmod}.o"
        aa_o = bdir / "aa" / f"{cmod}.o"
        rhn_ll = bdir / "rhenium" / f"{rmod}.ll"
        clg_ll = bdir / "clang" / f"{cmod}.ll"

        rf, rsz, rins = parse_func_disasm(rhn_o, rsym)
        cf, csz, cins = parse_func_disasm(clg_o, csym)
        rasm = "\n".join(rins)
        casm = "\n".join(cins)
        rjcc = len(COND_JUMPS.findall(rasm))
        cjcc = len(COND_JUMPS.findall(casm))
        rvec = ",".join(sorted(set(m.group(1) for m in VEC_REGS.finditer(rasm)))) or "none"
        cvec = ",".join(sorted(set(m.group(1) for m in VEC_REGS.finditer(casm)))) or "none"

        traps = (
            len(FORBIDDEN_IR.findall(rhn_ll.read_text()))
            + len(FORBIDDEN_IR.findall(clg_ll.read_text()))
            + len(FORBIDDEN_ASM.findall(rasm))
            + len(FORBIDDEN_ASM.findall(casm))
        )
        aa_ok = extract_text_bytes(clg_o) == extract_text_bytes(aa_o)
        if not rf or not cf or traps > 0 or not aa_ok:
            failed = True
        label = "x8_block_avg" if rsym.startswith("*") else rsym
        print(f"{label:<22} {rsz:>5}/{len(rins):>4}/{rjcc:>2}   {csz:>5}/{len(cins):>4}/{cjcc:>2}   {rvec:>10} {cvec:>10} {traps:>6}")
        if not aa_ok:
            print(f"  ERROR: Clang A/A .text mismatch on {cmod}")
        if "zmm" in rvec and "zmm" not in cvec:
            print(f"  ERROR: Rhenium uses ZMM while Clang uses {cvec} on {label}!")
            failed = True

    bench_bin = bdir / "bench_beyond_c"
    sym_addrs: dict[str, int] = {}
    for ln in run_out(["nm", "--defined-only", str(bench_bin)]).splitlines():
        parts = ln.split()
        if len(parts) >= 3:
            sym_addrs[parts[2]] = int(parts[0], 16)
    missing = [s for s in LINKED_SYMS if s not in sym_addrs]
    misaligned = [(s, hex(sym_addrs[s])) for s in LINKED_SYMS if s in sym_addrs and (sym_addrs[s] % 64) != 0]
    if missing or misaligned:
        print(f"\nERROR: missing={missing} misaligned={misaligned}")
        failed = True
    else:
        print(f"\nLinked symbol check ({bench_bin}): PASS ({len(LINKED_SYMS)} symbols, all 64-byte aligned, A/A .text exact)")

    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
