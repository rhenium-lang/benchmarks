# SPDX-License-Identifier: Apache-2.0 OR MIT
# Reproducible SHA-256-Gated Macro Codec Benchmark Harness
# Compares statically verified, zero-unsafe Rhenium codecs against C/C++ rivals
# compiled on the exact same Clang/LLVM backend (`-O3 -march=$(CPU) -mtune=generic`).
.DELETE_ON_ERROR:
.PHONY: all compile certificates audit check test bench rivals clean help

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

LIBS_DIR        ?= $(abspath ../../libs)
RIVALS_DIR      ?=
CORPORA_DIR     ?=
PROOF_CACHE_DIR ?=

CLANG        ?= clang
CLANGXX      ?= $(if $(findstring /,$(CLANG)),$(dir $(CLANG))$(subst clang,clang++,$(notdir $(CLANG))),$(subst clang,clang++,$(CLANG)))
LLVM_OBJDUMP ?= llvm-objdump
TASKSET      ?= taskset -c 10

# Pin Rhenium to the exact libLLVM shared library linked by $(CLANG).
LLVM_LIB ?= $(shell ldd $$(command -v $(CLANG) 2>/dev/null) 2>/dev/null | awk '/libLLVM/{print $$3; exit}')
ifneq ($(strip $(LLVM_LIB)),)
  export RHENIUM_LLVM_LIBRARY := $(LLVM_LIB)
endif
export RHENIUMC
export RHENIUM_VERIFY_CERT
export CLANG
export CLANGXX
export LLVM_OBJDUMP

TRIPLE := $(shell $(CLANG) -print-effective-triple)
CPU    ?= x86-64-v3
BLOCKS ?= 8
STRICT ?= $(if $(and $(strip $(CORPORA_DIR)),$(strip $(RIVALS_DIR))),1,0)

ifeq ($(CPU),x86-64)
  C_TARGET := -march=x86-64 -mtune=generic
  R_TARGET := --mcpu=x86-64
else ifeq ($(CPU),x86-64-v3)
  C_TARGET := -march=x86-64-v3 -mtune=generic
  R_TARGET := --mcpu=x86-64-v3
else ifeq ($(CPU),skylake-avx512)
  C_TARGET := -march=skylake-avx512 -mtune=skylake-avx512
  R_TARGET := --mcpu=skylake-avx512
else
  $(error Unsupported CPU=$(CPU); expected x86-64, x86-64-v3, or skylake-avx512)
endif

BDIR      := build/$(CPU)
IFACE_DIR := $(BDIR)/ifaces

PROOF_CACHE_FLAG := $(if $(strip $(PROOF_CACHE_DIR)),--proof-cache-dir=$(PROOF_CACHE_DIR),)
RFLAGS   := -O3 --no-abort-alloc --verify-translation --target $(TRIPLE) $(R_TARGET) $(PROOF_CACHE_FLAG)
CXXFLAGS := -std=c++17 -O3 -fPIC -fno-lto -DNDEBUG -Wall -Wextra $(C_TARGET)

RHN_OBJS := \
	$(BDIR)/rhenium/decimal_f64.o \
	$(BDIR)/rhenium/lz4_block.o \
	$(BDIR)/rhenium/lz4_frame.o \
	$(BDIR)/rhenium/zlib_checksum.o \
	$(BDIR)/rhenium/zlib_inflate_v2.o \
	$(BDIR)/rhenium/zlib_deflate_v2.o \
	$(BDIR)/rhenium/json_pull.o

RHN_CERTS := $(patsubst %.o,%.rhcert,$(RHN_OBJS))
RHN_HDRS  := $(patsubst %.o,%.h,$(RHN_OBJS))
AA_OBJS   := $(BDIR)/aa/aa_a.o $(BDIR)/aa/aa_b.o
BENCH_BIN := $(BDIR)/bench_codecs
CFG_FILE  := $(BDIR)/.build-config

# Optional (or required under STRICT=1) C/C++ rival libraries built via build_rivals.sh
RIVAL_CFLAGS   :=
RIVAL_LIBS     :=
RIVAL_DEPS     :=
RIVAL_MANIFEST :=
ifneq ($(strip $(RIVALS_DIR)),)
  ifneq ($(wildcard $(RIVALS_DIR)/fast_float/include/fast_float/fast_float.h),)
    RIVAL_CFLAGS += -DHAVE_FAST_FLOAT -I"$(RIVALS_DIR)/fast_float/include"
    RIVAL_DEPS   += $(RIVALS_DIR)/fast_float/include/fast_float/fast_float.h
  endif
  ifneq ($(wildcard $(RIVALS_DIR)/build/$(CPU)/libdeflate/libdeflate.a),)
    RIVAL_CFLAGS += -DHAVE_LIBDEFLATE -I"$(RIVALS_DIR)/libdeflate"
    RIVAL_LIBS   += "$(RIVALS_DIR)/build/$(CPU)/libdeflate/libdeflate.a"
    RIVAL_DEPS   += $(RIVALS_DIR)/build/$(CPU)/libdeflate/libdeflate.a
  endif
  ifneq ($(wildcard $(RIVALS_DIR)/build/$(CPU)/lz4/liblz4.a),)
    RIVAL_CFLAGS += -DHAVE_LIBLZ4 -I"$(RIVALS_DIR)/lz4/lib"
    RIVAL_LIBS   += "$(RIVALS_DIR)/build/$(CPU)/lz4/liblz4.a"
    RIVAL_DEPS   += $(RIVALS_DIR)/build/$(CPU)/lz4/liblz4.a
  endif
  ifneq ($(wildcard $(RIVALS_DIR)/build/$(CPU)/simdjson/libsimdjson.a),)
    RIVAL_CFLAGS += -DHAVE_SIMDJSON -I"$(RIVALS_DIR)/simdjson/singleheader"
    RIVAL_LIBS   += "$(RIVALS_DIR)/build/$(CPU)/simdjson/libsimdjson.a"
    RIVAL_DEPS   += $(RIVALS_DIR)/build/$(CPU)/simdjson/libsimdjson.a
  endif
  ifneq ($(wildcard $(RIVALS_DIR)/build/$(CPU)/build_manifest.json),)
    RIVAL_MANIFEST := $(RIVALS_DIR)/build/$(CPU)/build_manifest.json
    RIVAL_DEPS     += $(RIVAL_MANIFEST)
  endif
endif

BUILD_CONFIG_STR := RHENIUMC=$(RHENIUMC)|CLANG=$(CLANG)|CLANGXX=$(CLANGXX)|CPU=$(CPU)|TASKSET=$(TASKSET)|RFLAGS=$(RFLAGS)|CXXFLAGS=$(CXXFLAGS)|RIVAL_CFLAGS=$(RIVAL_CFLAGS)

all: $(BENCH_BIN)
compile: all

rivals:
	@if [ -z "$(strip $(RIVALS_DIR))" ]; then echo "Set RIVALS_DIR=..." >&2; exit 2; fi
	./build_rivals.sh "$(RIVALS_DIR)" "$(CPU)" "$(CLANG)" "$(CLANGXX)"

$(BDIR)/rhenium $(BDIR)/aa $(IFACE_DIR):
	@mkdir -p $@

.PHONY: _force_cfg
$(CFG_FILE): _force_cfg | $(BDIR)/rhenium
	@if [ ! -f "$@" ] || [ "$$(cat "$@")" != "$(BUILD_CONFIG_STR)" ]; then \
		printf '%s\n' "$(BUILD_CONFIG_STR)" > "$@"; \
	fi

# Stage 1 leaf modules
$(BDIR)/rhenium/decimal_f64.stamp: $(LIBS_DIR)/decimal/decimal_f64.rhn $(CFG_FILE) | $(BDIR)/rhenium $(IFACE_DIR)
	"$(RHENIUMC)" $(RFLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/decimal.f64.rhi" \
		--emit-certificate="$(BDIR)/rhenium/decimal_f64.rhcert" \
		--emit-header="$(BDIR)/rhenium/decimal_f64.h" \
		--emit-ir="$(BDIR)/rhenium/decimal_f64.ll" \
		--emit-obj="$(BDIR)/rhenium/decimal_f64.o" "$<"
	@touch "$@"

$(BDIR)/rhenium/decimal_f64.o $(BDIR)/rhenium/decimal_f64.h $(BDIR)/rhenium/decimal_f64.rhcert $(IFACE_DIR)/decimal.f64.rhi: $(BDIR)/rhenium/decimal_f64.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

$(BDIR)/rhenium/lz4_block.stamp: $(LIBS_DIR)/lz4/lz4_block.rhn $(CFG_FILE) | $(BDIR)/rhenium $(IFACE_DIR)
	"$(RHENIUMC)" $(RFLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/lz4.block.rhi" \
		--emit-certificate="$(BDIR)/rhenium/lz4_block.rhcert" \
		--emit-header="$(BDIR)/rhenium/lz4_block.h" \
		--emit-ir="$(BDIR)/rhenium/lz4_block.ll" \
		--emit-obj="$(BDIR)/rhenium/lz4_block.o" "$<"
	@touch "$@"

$(BDIR)/rhenium/lz4_block.o $(BDIR)/rhenium/lz4_block.h $(BDIR)/rhenium/lz4_block.rhcert $(IFACE_DIR)/lz4.block.rhi: $(BDIR)/rhenium/lz4_block.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

$(BDIR)/rhenium/zlib_checksum.stamp: $(LIBS_DIR)/zlib/zlib_checksum.rhn $(CFG_FILE) | $(BDIR)/rhenium $(IFACE_DIR)
	"$(RHENIUMC)" $(RFLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/zlib.checksum.rhi" \
		--emit-certificate="$(BDIR)/rhenium/zlib_checksum.rhcert" \
		--emit-header="$(BDIR)/rhenium/zlib_checksum.h" \
		--emit-ir="$(BDIR)/rhenium/zlib_checksum.ll" \
		--emit-obj="$(BDIR)/rhenium/zlib_checksum.o" "$<"
	@touch "$@"

$(BDIR)/rhenium/zlib_checksum.o $(BDIR)/rhenium/zlib_checksum.h $(BDIR)/rhenium/zlib_checksum.rhcert $(IFACE_DIR)/zlib.checksum.rhi: $(BDIR)/rhenium/zlib_checksum.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

# Stage 2 dependent modules
$(BDIR)/rhenium/lz4_frame.stamp: $(LIBS_DIR)/lz4/lz4_frame.rhn $(IFACE_DIR)/lz4.block.rhi $(CFG_FILE) | $(BDIR)/rhenium
	"$(RHENIUMC)" $(RFLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/lz4.frame.rhi" \
		--emit-certificate="$(BDIR)/rhenium/lz4_frame.rhcert" \
		--emit-header="$(BDIR)/rhenium/lz4_frame.h" \
		--emit-ir="$(BDIR)/rhenium/lz4_frame.ll" \
		--emit-obj="$(BDIR)/rhenium/lz4_frame.o" "$<"
	@touch "$@"

$(BDIR)/rhenium/lz4_frame.o $(BDIR)/rhenium/lz4_frame.h $(BDIR)/rhenium/lz4_frame.rhcert: $(BDIR)/rhenium/lz4_frame.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

$(BDIR)/rhenium/zlib_inflate_v2.stamp: $(LIBS_DIR)/zlib/zlib_inflate_v2.rhn $(IFACE_DIR)/zlib.checksum.rhi $(CFG_FILE) | $(BDIR)/rhenium
	"$(RHENIUMC)" $(RFLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/zlib.inflate_v2.rhi" \
		--emit-certificate="$(BDIR)/rhenium/zlib_inflate_v2.rhcert" \
		--emit-header="$(BDIR)/rhenium/zlib_inflate_v2.h" \
		--emit-ir="$(BDIR)/rhenium/zlib_inflate_v2.ll" \
		--emit-obj="$(BDIR)/rhenium/zlib_inflate_v2.o" "$<"
	@touch "$@"

$(BDIR)/rhenium/zlib_inflate_v2.o $(BDIR)/rhenium/zlib_inflate_v2.h $(BDIR)/rhenium/zlib_inflate_v2.rhcert: $(BDIR)/rhenium/zlib_inflate_v2.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

$(BDIR)/rhenium/zlib_deflate_v2.stamp: $(LIBS_DIR)/zlib/zlib_deflate_v2.rhn $(IFACE_DIR)/zlib.checksum.rhi $(CFG_FILE) | $(BDIR)/rhenium
	"$(RHENIUMC)" $(RFLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/zlib.deflate_v2.rhi" \
		--emit-certificate="$(BDIR)/rhenium/zlib_deflate_v2.rhcert" \
		--emit-header="$(BDIR)/rhenium/zlib_deflate_v2.h" \
		--emit-ir="$(BDIR)/rhenium/zlib_deflate_v2.ll" \
		--emit-obj="$(BDIR)/rhenium/zlib_deflate_v2.o" "$<"
	@touch "$@"

$(BDIR)/rhenium/zlib_deflate_v2.o $(BDIR)/rhenium/zlib_deflate_v2.h $(BDIR)/rhenium/zlib_deflate_v2.rhcert: $(BDIR)/rhenium/zlib_deflate_v2.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

$(BDIR)/rhenium/json_pull.stamp: $(LIBS_DIR)/json_pull/json_pull.rhn $(IFACE_DIR)/decimal.f64.rhi $(CFG_FILE) | $(BDIR)/rhenium
	"$(RHENIUMC)" $(RFLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/json.pull.rhi" \
		--emit-certificate="$(BDIR)/rhenium/json_pull.rhcert" \
		--emit-header="$(BDIR)/rhenium/json_pull.h" \
		--emit-ir="$(BDIR)/rhenium/json_pull.ll" \
		--emit-obj="$(BDIR)/rhenium/json_pull.o" "$<"
	@touch "$@"

$(BDIR)/rhenium/json_pull.o $(BDIR)/rhenium/json_pull.h $(BDIR)/rhenium/json_pull.rhcert: $(BDIR)/rhenium/json_pull.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

# Clang A/A identical duplicate control TUs
$(BDIR)/aa/aa_a.o: aa_controls.cpp $(CFG_FILE) | $(BDIR)/aa
	"$(CLANGXX)" $(CXXFLAGS) -DAA_PREFIX=aa_a_ -c "$<" -o "$@"

$(BDIR)/aa/aa_b.o: aa_controls.cpp $(CFG_FILE) | $(BDIR)/aa
	"$(CLANGXX)" $(CXXFLAGS) -DAA_PREFIX=aa_b_ -c "$<" -o "$@"

$(BENCH_BIN): bench_codecs.cpp $(RHN_OBJS) $(AA_OBJS) $(RHN_HDRS) $(RIVAL_DEPS) $(CFG_FILE)
	"$(CLANGXX)" $(CXXFLAGS) -I"$(BDIR)/rhenium" -DBENCH_CPU_NAME='"$(CPU)"' -DBENCH_PINNING='"$(TASKSET)"' $(RIVAL_CFLAGS) \
		bench_codecs.cpp $(RHN_OBJS) $(AA_OBJS) $(RIVAL_LIBS) -lz -o "$@"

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

AUDIT_ARGS := --cpu="$(CPU)" --blocks="$(BLOCKS)" --manifest-in="manifest.json" \
	$(if $(strip $(RIVAL_MANIFEST)),--rivals-manifest="$(RIVAL_MANIFEST)",) \
	$(if $(filter 1,$(STRICT)),--strict,)

audit: $(BENCH_BIN) certificates
	python3 audit_codecs.py "$(BDIR)" $(AUDIT_ARGS) --json-out "$(BDIR)/audit.json"

BENCH_STRICT_ARGS := $(if $(filter 1,$(STRICT)),--strict,) --manifest-in="manifest.json"

check: audit
	"./$(BENCH_BIN)" --verify-only $(BENCH_STRICT_ARGS) $(if $(strip $(CORPORA_DIR)),--corpora="$(CORPORA_DIR)",)

test: check

bench: check
	$(TASKSET) "./$(BENCH_BIN)" --blocks=$(BLOCKS) $(BENCH_STRICT_ARGS) \
		$(if $(strip $(CORPORA_DIR)),--corpora="$(CORPORA_DIR)",) \
		--csv="$(BDIR)/samples.csv" --manifest="$(BDIR)/manifest.json"
	python3 audit_codecs.py "$(BDIR)" $(AUDIT_ARGS) --summarize "$(BDIR)/samples.csv" --json-out "$(BDIR)/audit.json"

clean:
	rm -rf build

help:
	@echo "benchmarks/codecs targets:"
	@echo "  make rivals - Build all static rivals with verified -O3 flags into RIVALS_DIR/build/CPU"
	@echo "  make check  - Build, verify 7 kernel-only .rhcert certs, audit IR/ASM/libLLVM/rivals/A-A, verify SHA-256 parity"
	@echo "  make bench  - Run check + pinned counterbalanced ABBA benchmark + paired whole-block bootstrap 95% CIs"
	@echo "  make clean  - Remove build artifacts"
	@echo "Overrides: CPU=x86-64-v3|x86-64 BLOCKS=8 STRICT=1 TASKSET='taskset -c 10' LIBS_DIR=... RIVALS_DIR=... CORPORA_DIR=... RHENIUM_ROOT=... PROOF_CACHE_DIR=..."
