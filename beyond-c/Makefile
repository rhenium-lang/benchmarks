# SPDX-License-Identifier: Apache-2.0 OR MIT
# Reproducible Paired Beyond-C Benchmark Suite (Rhenium vs. Clang -O2 on identical libLLVM)
.DELETE_ON_ERROR:
.PHONY: all check test check-san certificates audit aarch64-audit bench run clean help

RHENIUM_ROOT ?=
ifneq ($(strip $(RHENIUM_ROOT)),)
  _RHN_ROOT_ABS := $(abspath $(RHENIUM_ROOT))
  _RHN_BIN_DIR  := $(if $(wildcard $(_RHN_ROOT_ABS)/build/bin/rheniumc),$(_RHN_ROOT_ABS)/build/bin,$(_RHN_ROOT_ABS)/bin)
  RHENIUMC            ?= $(_RHN_BIN_DIR)/rheniumc
  RHENIUM_VERIFY_CERT ?= $(_RHN_BIN_DIR)/rhenium-verify-cert
else
  RHENIUMC            ?= rheniumc
  RHENIUM_VERIFY_CERT ?= rhenium-verify-cert
endif

CLANG        ?= clang
CLANGXX      ?= $(if $(findstring /,$(CLANG)),$(dir $(CLANG))$(subst clang,clang++,$(notdir $(CLANG))),$(subst clang,clang++,$(CLANG)))
GCC          ?= gcc
OBJCOPY      ?= objcopy
LLVM_LINK    ?= llvm-link
LLVM_OPT     ?= opt
LLVM_LLC     ?= llc
LLVM_OBJDUMP ?= llvm-objdump

# Pin Rhenium to the exact libLLVM shared library linked by $(CLANG) when available.
LLVM_LIB ?= $(shell ldd $$(command -v $(CLANG) 2>/dev/null) 2>/dev/null | awk '/libLLVM/{print $$3; exit}')
ifneq ($(strip $(LLVM_LIB)),)
  export RHENIUM_LLVM_LIBRARY := $(LLVM_LIB)
endif
export RHENIUMC
export CLANG
export LLVM_OBJDUMP

TRIPLE := $(shell $(CLANG) -print-effective-triple)
CPU    ?= x86-64

ifeq ($(CPU),x86-64)
  C_TARGET := -march=x86-64 -mtune=generic
  R_TARGET := --mcpu=x86-64
else ifeq ($(CPU),skylake-avx512)
  C_TARGET := -march=skylake-avx512 -mtune=skylake-avx512
  R_TARGET := --mcpu=skylake-avx512
else ifeq ($(CPU),x86-64-v3)
  C_TARGET := -march=x86-64-v3 -mtune=generic
  R_TARGET := --mcpu=x86-64-v3
else
  $(error Unsupported CPU=$(CPU); expected x86-64, x86-64-v3, or skylake-avx512)
endif

BDIR      := build/$(CPU)
IFACE_DIR := $(BDIR)/ifaces

CFLAGS_COMMON    := -std=c11 -O2 -fPIC -fno-lto -falign-functions=64 -Wall -Wextra -Werror $(C_TARGET)
RFLAGS_COMMON    := -O2 --no-abort-alloc --verify-translation --target $(TRIPLE) $(R_TARGET)

SINGLE_C_MODS    := vertex_div12 hdr10_gain weekly_hist down4_u32 rgb24_gray norm24_avg12
SINGLE_R_MODS    := vertex_div12 hdr10_gain weekly_hist down4_u32 norm24_f32 avg12_u16 validate_raw rgb24_gray

RHN_OBJS  := $(BDIR)/rhenium/x8_block_ops.o $(BDIR)/rhenium/x8_block_driver.o \
             $(patsubst %,$(BDIR)/rhenium/%.o,$(SINGLE_R_MODS))
RHN_CERTS := $(BDIR)/rhenium/x8_block_ops.rhcert $(BDIR)/rhenium/x8_block_driver.rhcert \
             $(patsubst %,$(BDIR)/rhenium/%.rhcert,$(SINGLE_R_MODS))
RHN_IRS   := $(BDIR)/rhenium/x8_block_ops.ll $(BDIR)/rhenium/x8_block_driver.ll \
             $(patsubst %,$(BDIR)/rhenium/%.ll,$(SINGLE_R_MODS))
RHN_HDRS  := $(BDIR)/rhenium/x8_block_driver.h \
             $(patsubst %,$(BDIR)/rhenium/%.h,$(SINGLE_R_MODS))

CXX_ENUM_OBJ := $(BDIR)/clang/cxx_enum_controls.o

CLANG_OBJS := $(BDIR)/clang/x8_block_callee.o $(BDIR)/clang/x8_block_driver.o \
              $(patsubst %,$(BDIR)/clang/%.o,$(SINGLE_C_MODS))
CLANG_IRS  := $(BDIR)/clang/x8_block_callee.ll $(BDIR)/clang/x8_block_driver.ll \
              $(patsubst %,$(BDIR)/clang/%.ll,$(SINGLE_C_MODS))
AA_OBJS    := $(BDIR)/aa/x8_block_callee.o $(BDIR)/aa/x8_block_driver.o \
              $(patsubst %,$(BDIR)/aa/%.o,$(SINGLE_C_MODS))
GCC_OBJS   := $(BDIR)/gcc/x8_block_callee.o $(BDIR)/gcc/x8_block_driver.o \
              $(patsubst %,$(BDIR)/gcc/%.o,$(SINGLE_C_MODS))

# Cross-TU LTO comparison bar (C with -flto inlining checked callee into driver).
LTO_OBJ    := $(BDIR)/lto/x8_block_lto.o

BENCH_BIN  := $(BDIR)/bench_beyond_c

all: $(BENCH_BIN)

$(BDIR)/rhenium $(BDIR)/clang $(BDIR)/aa $(BDIR)/gcc $(BDIR)/lto $(IFACE_DIR):
	@mkdir -p $@

# Separate-TU Rhenium module 1: x8_block_ops (emits .rhi and kernel-only .rhcert)
$(BDIR)/rhenium/x8_block_ops.stamp: rhenium/x8_block_ops.rhn | $(BDIR)/rhenium $(IFACE_DIR)
	"$(RHENIUMC)" $(RFLAGS_COMMON) \
		--emit-interface="$(IFACE_DIR)/bench.x8_block_ops.rhi" \
		--emit-obj="$(BDIR)/rhenium/x8_block_ops.o" \
		--emit-ir="$(BDIR)/rhenium/x8_block_ops.ll" \
		--emit-certificate="$(BDIR)/rhenium/x8_block_ops.rhcert" \
		"$<"
	"$(OBJCOPY)" --set-section-alignment .text=64 "$(BDIR)/rhenium/x8_block_ops.o"
	@touch "$@"

$(BDIR)/rhenium/x8_block_ops.o $(BDIR)/rhenium/x8_block_ops.ll $(BDIR)/rhenium/x8_block_ops.rhcert $(IFACE_DIR)/bench.x8_block_ops.rhi: $(BDIR)/rhenium/x8_block_ops.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

# Separate-TU Rhenium module 2: x8_block_driver (imports .rhi, no LTO; kernel-only .rhcert)
$(BDIR)/rhenium/x8_block_driver.stamp: rhenium/x8_block_driver.rhn $(IFACE_DIR)/bench.x8_block_ops.rhi | $(BDIR)/rhenium
	"$(RHENIUMC)" $(RFLAGS_COMMON) -I "$(IFACE_DIR)" \
		--emit-obj="$(BDIR)/rhenium/x8_block_driver.o" \
		--emit-ir="$(BDIR)/rhenium/x8_block_driver.ll" \
		--emit-header="$(BDIR)/rhenium/x8_block_driver.h" \
		--emit-certificate="$(BDIR)/rhenium/x8_block_driver.rhcert" \
		"$<"
	"$(OBJCOPY)" --set-section-alignment .text=64 "$(BDIR)/rhenium/x8_block_driver.o"
	@touch "$@"

$(BDIR)/rhenium/x8_block_driver.o $(BDIR)/rhenium/x8_block_driver.ll $(BDIR)/rhenium/x8_block_driver.h $(BDIR)/rhenium/x8_block_driver.rhcert: $(BDIR)/rhenium/x8_block_driver.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

# Single-module Rhenium kernels (all emit kernel-only .rhcert certificates by default)
$(BDIR)/rhenium/%.o $(BDIR)/rhenium/%.ll $(BDIR)/rhenium/%.h $(BDIR)/rhenium/%.rhcert: rhenium/%.rhn | $(BDIR)/rhenium
	"$(RHENIUMC)" $(RFLAGS_COMMON) \
		--emit-obj="$(BDIR)/rhenium/$*.o" \
		--emit-ir="$(BDIR)/rhenium/$*.ll" \
		--emit-header="$(BDIR)/rhenium/$*.h" \
		--emit-certificate="$(BDIR)/rhenium/$*.rhcert" \
		"$<"
	"$(OBJCOPY)" --set-section-alignment .text=64 "$(BDIR)/rhenium/$*.o"

# C++20 -fstrict-enums -fshort-enums controls on the exact same Clang backend
$(CXX_ENUM_OBJ): c/cxx_enum_controls.cpp | $(BDIR)/clang
	"$(CLANGXX)" -std=c++20 -O2 -fPIC -fno-lto -falign-functions=64 -fstrict-enums -fshort-enums -Wall -Wextra -Werror $(C_TARGET) -c "$<" -o "$@"
	"$(CLANGXX)" -std=c++20 -O2 -fPIC -fno-lto -falign-functions=64 -fstrict-enums -fshort-enums -Wall -Wextra -Werror $(C_TARGET) -S -emit-llvm "$<" -o "$(BDIR)/clang/cxx_enum_controls.ll"
	"$(OBJCOPY)" --set-section-alignment .text=64 "$@"

# Clang primary C objects & IR
$(BDIR)/clang/%.o $(BDIR)/clang/%.ll: c/%.c | $(BDIR)/clang
	"$(CLANG)" $(CFLAGS_COMMON) -DKERNEL_SYM_PREFIX=c_clang_ -c "$<" -o "$(BDIR)/clang/$*.o"
	"$(CLANG)" $(CFLAGS_COMMON) -DKERNEL_SYM_PREFIX=c_clang_ -S -emit-llvm "$<" -o "$(BDIR)/clang/$*.ll"
	"$(OBJCOPY)" --set-section-alignment .text=64 "$(BDIR)/clang/$*.o"

# Clang A/A identical duplicate control
$(BDIR)/aa/%.o: c/%.c | $(BDIR)/aa
	"$(CLANG)" $(CFLAGS_COMMON) -DKERNEL_SYM_PREFIX=c_aa_ -c "$<" -o "$@"
	"$(OBJCOPY)" --set-section-alignment .text=64 "$@"

# GCC independent third compiler control
$(BDIR)/gcc/%.o: c/%.c | $(BDIR)/gcc
	"$(GCC)" $(CFLAGS_COMMON) -DKERNEL_SYM_PREFIX=c_gcc_ -c "$<" -o "$@"
	"$(OBJCOPY)" --set-section-alignment .text=64 "$@"

# C LTO cross-TU control (whole-program LTO inlining checked callee into driver)
$(LTO_OBJ): c/x8_block_callee.c c/x8_block_driver.c | $(BDIR)/lto
	"$(CLANG)" -std=c11 -O2 -fPIC -flto $(C_TARGET) -DKERNEL_SYM_PREFIX=c_lto_ -c c/x8_block_callee.c -o "$(BDIR)/lto/callee.bc"
	"$(CLANG)" -std=c11 -O2 -fPIC -flto $(C_TARGET) -DKERNEL_SYM_PREFIX=c_lto_ -c c/x8_block_driver.c -o "$(BDIR)/lto/driver.bc"
	"$(LLVM_LINK)" "$(BDIR)/lto/callee.bc" "$(BDIR)/lto/driver.bc" -o "$(BDIR)/lto/merged.bc"
	"$(LLVM_OPT)" -passes='internalize,default<O2>' -internalize-public-api-list=c_lto_x8_frame_checked "$(BDIR)/lto/merged.bc" -o "$(BDIR)/lto/opt.bc"
	"$(LLVM_LLC)" -O2 -align-all-functions=6 -relocation-model=pic -filetype=obj "$(BDIR)/lto/opt.bc" -o "$@"
	"$(OBJCOPY)" --set-section-alignment .text=64 "$@"

$(BENCH_BIN): bench_beyond_c.c $(RHN_OBJS) $(CLANG_OBJS) $(CXX_ENUM_OBJ) $(AA_OBJS) $(GCC_OBJS) $(LTO_OBJ) $(RHN_HDRS)
	"$(CLANG)" $(CFLAGS_COMMON) -I"$(BDIR)/rhenium" -DBENCH_CPU_NAME='"$(CPU)"' \
		bench_beyond_c.c $(RHN_OBJS) $(CLANG_OBJS) $(CXX_ENUM_OBJ) $(AA_OBJS) $(GCC_OBJS) $(LTO_OBJ) -o "$@" -lm

certificates: $(RHN_CERTS)
	@for c in $(RHN_CERTS); do \
		echo "Verifying $$c..."; \
		out="$$("$(RHENIUM_VERIFY_CERT)" "$$c")" || exit 1; \
		printf '%s\n' "$$out"; \
		printf '%s\n' "$$out" | awk ' \
			/^status: / { st++; if ($$0 == "status: VERIFIED (kernel-only, 0 prover-trusted steps)") ok_st++ } \
			/^obligations: / { ob++; if ($$0 ~ /^obligations: [0-9]+ \(elementary=[0-9]+ \[[^]]*\], domain_step=0\)$$/) { \
				s = $$0; sub(/^obligations: /, "", s); n1 = s + 0; \
				sub(/^[0-9]+ \(elementary=/, "", s); n2 = s + 0; \
				if (n1 == n2) ok_ob++; \
			} } \
			END { exit !(st == 1 && ok_st == 1 && ob == 1 && ok_ob == 1) }' \
			|| { echo "ERROR: $$c failed strict kernel-only certificate check" >&2; exit 1; }; \
	done

audit: $(BENCH_BIN) $(RHN_IRS) $(CLANG_IRS)
	python3 audit_experiments.py "$(BDIR)"

check: $(BENCH_BIN) certificates audit
	"./$(BENCH_BIN)" --verify-only

test: check

check-san: $(RHN_HDRS)
	@mkdir -p "$(BDIR)/san"
	"$(CLANG)" -std=c11 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -I"$(BDIR)/rhenium" \
		-DKERNEL_SYM_PREFIX=c_clang_ -DBENCH_CPU_NAME='"$(CPU)-san"' -DBENCH_SAN_ONLY \
		bench_beyond_c.c c/x8_block_callee.c c/x8_block_driver.c \
		c/vertex_div12.c c/hdr10_gain.c c/weekly_hist.c c/down4_u32.c c/rgb24_gray.c c/norm24_avg12.c \
		-o "$(BDIR)/san/bench_san" -lm
	"./$(BDIR)/san/bench_san" --verify-only

AARCH64_CLANG_FLAGS ?= $(if $(wildcard /usr/aarch64-linux-gnu/include),-isystem /usr/aarch64-linux-gnu/include,)

aarch64-audit:
	@mkdir -p build/aarch64/rhenium build/aarch64/clang build/aarch64/ifaces
	"$(RHENIUMC)" -O2 --no-abort-alloc --verify-translation --target aarch64-linux-gnu \
		--emit-interface=build/aarch64/ifaces/bench.x8_block_ops.rhi \
		--emit-obj=build/aarch64/rhenium/x8_block_ops.o \
		rhenium/x8_block_ops.rhn
	"$(RHENIUMC)" -O2 --no-abort-alloc --verify-translation --target aarch64-linux-gnu -I build/aarch64/ifaces \
		--emit-obj=build/aarch64/rhenium/x8_block_driver.o \
		rhenium/x8_block_driver.rhn
	@for m in $(SINGLE_R_MODS); do \
		"$(RHENIUMC)" -O2 --no-abort-alloc --verify-translation --target aarch64-linux-gnu \
			--emit-obj="build/aarch64/rhenium/$$m.o" \
			"rhenium/$$m.rhn" || exit 1; \
	done
	@for m in x8_block_callee x8_block_driver $(SINGLE_C_MODS); do \
		"$(CLANG)" -std=c11 -O2 -fPIC -fno-lto --target=aarch64-linux-gnu $(AARCH64_CLANG_FLAGS) \
			-DKERNEL_SYM_PREFIX=c_clang_ -c "c/$$m.c" -o "build/aarch64/clang/$$m.o" || exit 1; \
	done
	python3 audit_experiments.py --aarch64 build/aarch64

bench: check
	"./$(BENCH_BIN)" --csv="$(BDIR)/samples.csv"

run: bench

clean:
	rm -rf build

help:
	@echo "beyond-c paired benchmark suite targets:"
	@echo "  make check          - Build, verify 10 .rhcert certs, audit IR/ASM/libLLVM/64B align/A-A, verify bit-exact parity"
	@echo "  make check-san      - Run ASan+UBSan differential check on C kernels and harness"
	@echo "  make bench          - Run check + 24-block randomized benchmark (writes build/<CPU>/samples.csv)"
	@echo "  make aarch64-audit  - Cross-compile all modules to aarch64-linux-gnu and audit disassembly"
	@echo "  make clean          - Remove build artifacts"
	@echo ""
	@echo "Overrides: CPU=x86-64|x86-64-v3|skylake-avx512 RHENIUM_ROOT=... RHENIUMC=... RHENIUM_VERIFY_CERT=... CLANG=..."
