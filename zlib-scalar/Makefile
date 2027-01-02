# SPDX-License-Identifier: Apache-2.0 OR MIT
.DELETE_ON_ERROR:
.PHONY: all compile verify check test bench disasm-check clean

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
ifeq ($(origin CC),default)
  CC := clang
endif
AR                  ?= ar

# Optional: point ZLIB_SRC=/path/to/zlib-1.2.11 to compile upstream C zlib 1.2.11
# from source using $(CC) and $(CFLAGS) instead of linking against system -lz.
# Set NO_VECTORIZE=1 to additionally pass -fno-vectorize -fno-slp-vectorize to C builds.
ZLIB_SRC            ?=
NO_VECTORIZE        ?= 0

BUILD_DIR ?= build
IFACE_DIR ?= ifaces

HOST_ARCH := $(shell uname -m)
ifeq ($(HOST_ARCH),x86_64)
  C_ARCH_FLAGS ?= -march=x86-64 -mtune=generic
else
  C_ARCH_FLAGS ?=
endif

C_VEC_FLAGS := $(if $(filter 1,$(NO_VECTORIZE)),-fno-vectorize -fno-slp-vectorize,)

RHN_FLAGS       ?= -O2 -g --mcpu=generic --no-abort-alloc --verify-translation
CFLAGS          ?= -O2 $(C_ARCH_FLAGS) -Wall -Wextra
C_COMPILE_FLAGS := $(strip $(CFLAGS) $(C_VEC_FLAGS))

RUN_DIR := $(if $(filter /%,$(BUILD_DIR)),$(BUILD_DIR),./$(BUILD_DIR))

ZLIB_SRC_ABS := $(if $(strip $(ZLIB_SRC)),$(abspath $(ZLIB_SRC)),)
CONFIG_STAMP := $(BUILD_DIR)/.build-config
CONFIG_SIG   := RHENIUMC=$(RHENIUMC)|RHN_FLAGS=$(RHN_FLAGS)|CC=$(CC)|CFLAGS=$(C_COMPILE_FLAGS)|ZLIB_SRC=$(ZLIB_SRC_ABS)|NO_VECTORIZE=$(NO_VECTORIZE)

RHN_OBJS    := $(BUILD_DIR)/zlib_checksum_scalar.o $(BUILD_DIR)/zlib_inflate_scalar.o $(BUILD_DIR)/zlib_deflate_scalar.o
RHN_CERTS   := $(BUILD_DIR)/zlib_checksum_scalar.rhcert $(BUILD_DIR)/zlib_inflate_scalar.rhcert $(BUILD_DIR)/zlib_deflate_scalar.rhcert
RHN_IFACES  := $(IFACE_DIR)/zlib_scalar.checksum.rhi $(IFACE_DIR)/zlib_scalar.inflate.rhi $(IFACE_DIR)/zlib_scalar.deflate.rhi
RHN_HEADERS := $(BUILD_DIR)/zlib_checksum_scalar.h $(BUILD_DIR)/zlib_inflate_scalar.h $(BUILD_DIR)/zlib_deflate_scalar.h
RHN_LIB     := $(BUILD_DIR)/librhenium_zlib_scalar.a

ZLIB_C_SRCS := adler32.c crc32.c deflate.c trees.c inflate.c inftrees.c inffast.c zutil.c compress.c uncompr.c

ifneq ($(strip $(ZLIB_SRC_ABS)),)
  C_ZLIB_DIR  := $(BUILD_DIR)/c_zlib
  C_ZLIB_HDRS := $(wildcard $(ZLIB_SRC_ABS)/*.h)
  C_ZLIB_OBJS := $(patsubst %.c,$(C_ZLIB_DIR)/%.o,$(ZLIB_C_SRCS))
  C_ZLIB_LIB  := $(C_ZLIB_DIR)/libz_src.a
  ZLIB_INC    := -I"$(ZLIB_SRC_ABS)"
  ZLIB_LINK   := "$(C_ZLIB_LIB)"
  ZLIB_DESC   := "upstream C zlib source (ZLIB_SRC) compiled statically with $(CC) $(C_COMPILE_FLAGS)"
else
  C_ZLIB_HDRS :=
  C_ZLIB_OBJS :=
  C_ZLIB_LIB  :=
  ZLIB_INC    :=
  ZLIB_LINK   := -lz
  ZLIB_DESC   := "system C libz (-lz; harness compiled with $(CC) $(C_COMPILE_FLAGS))"
endif

all: compile

ifeq ($(filter clean,$(MAKECMDGOALS)),)
_CONFIG_SYNC := $(shell mkdir -p "$(BUILD_DIR)" && (printf '%s\n' '$(CONFIG_SIG)' | cmp -s - "$(CONFIG_STAMP)" 2>/dev/null || printf '%s\n' '$(CONFIG_SIG)' > "$(CONFIG_STAMP)"))
endif

$(CONFIG_STAMP):
	@mkdir -p "$(BUILD_DIR)" "$(IFACE_DIR)"
	@printf '%s\n' '$(CONFIG_SIG)' > "$@"

$(BUILD_DIR)/zlib_checksum_scalar.stamp: src/zlib_checksum_scalar.rhn $(CONFIG_STAMP)
	@mkdir -p "$(BUILD_DIR)" "$(IFACE_DIR)"
	"$(RHENIUMC)" $< $(RHN_FLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/zlib_scalar.checksum.rhi" \
		--emit-certificate="$(BUILD_DIR)/zlib_checksum_scalar.rhcert" \
		--emit-header="$(BUILD_DIR)/zlib_checksum_scalar.h" \
		--emit-obj="$(BUILD_DIR)/zlib_checksum_scalar.o"
	@touch "$@"

$(BUILD_DIR)/zlib_checksum_scalar.o $(IFACE_DIR)/zlib_scalar.checksum.rhi $(BUILD_DIR)/zlib_checksum_scalar.h $(BUILD_DIR)/zlib_checksum_scalar.rhcert: $(BUILD_DIR)/zlib_checksum_scalar.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

$(BUILD_DIR)/zlib_inflate_scalar.stamp: src/zlib_inflate_scalar.rhn $(IFACE_DIR)/zlib_scalar.checksum.rhi $(CONFIG_STAMP)
	@mkdir -p "$(BUILD_DIR)" "$(IFACE_DIR)"
	"$(RHENIUMC)" $< $(RHN_FLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/zlib_scalar.inflate.rhi" \
		--emit-certificate="$(BUILD_DIR)/zlib_inflate_scalar.rhcert" \
		--emit-header="$(BUILD_DIR)/zlib_inflate_scalar.h" \
		--emit-obj="$(BUILD_DIR)/zlib_inflate_scalar.o"
	@touch "$@"

$(BUILD_DIR)/zlib_inflate_scalar.o $(IFACE_DIR)/zlib_scalar.inflate.rhi $(BUILD_DIR)/zlib_inflate_scalar.h $(BUILD_DIR)/zlib_inflate_scalar.rhcert: $(BUILD_DIR)/zlib_inflate_scalar.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

$(BUILD_DIR)/zlib_deflate_scalar.stamp: src/zlib_deflate_scalar.rhn $(IFACE_DIR)/zlib_scalar.checksum.rhi $(CONFIG_STAMP)
	@mkdir -p "$(BUILD_DIR)" "$(IFACE_DIR)"
	"$(RHENIUMC)" $< $(RHN_FLAGS) -I "$(IFACE_DIR)" \
		--emit-interface="$(IFACE_DIR)/zlib_scalar.deflate.rhi" \
		--emit-certificate="$(BUILD_DIR)/zlib_deflate_scalar.rhcert" \
		--emit-header="$(BUILD_DIR)/zlib_deflate_scalar.h" \
		--emit-obj="$(BUILD_DIR)/zlib_deflate_scalar.o"
	@touch "$@"

$(BUILD_DIR)/zlib_deflate_scalar.o $(IFACE_DIR)/zlib_scalar.deflate.rhi $(BUILD_DIR)/zlib_deflate_scalar.h $(BUILD_DIR)/zlib_deflate_scalar.rhcert: $(BUILD_DIR)/zlib_deflate_scalar.stamp
	@if [ ! -f "$@" ]; then rm -f "$<" && $(MAKE) "$<"; fi

$(RHN_LIB): $(RHN_OBJS)
	"$(AR)" rcs "$@" $(RHN_OBJS)

ifneq ($(strip $(ZLIB_SRC_ABS)),)
$(C_ZLIB_DIR)/%.o: $(ZLIB_SRC_ABS)/%.c $(C_ZLIB_HDRS) $(CONFIG_STAMP)
	@mkdir -p "$(C_ZLIB_DIR)"
	"$(CC)" $(C_COMPILE_FLAGS) -Wno-deprecated-non-prototype -Wno-unused-parameter -I"$(ZLIB_SRC_ABS)" -c "$<" -o "$@"

$(C_ZLIB_LIB): $(C_ZLIB_OBJS)
	"$(AR)" rcs "$@" $(C_ZLIB_OBJS)
endif

verify: $(RHN_CERTS)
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

$(BUILD_DIR)/bench_zlib_scalar: bench_zlib_scalar.c $(RHN_LIB) $(C_ZLIB_LIB) $(RHN_HEADERS) $(CONFIG_STAMP)
	"$(CC)" $(C_COMPILE_FLAGS) -DBENCH_C_ZLIB_DESC='$(ZLIB_DESC)' -DBENCH_RHN_FLAGS_DESC='"$(RHN_FLAGS)"' \
		$(ZLIB_INC) -I"$(BUILD_DIR)" "$<" "$(RHN_LIB)" $(ZLIB_LINK) -o "$@"

compile: $(BUILD_DIR)/bench_zlib_scalar $(RHN_IFACES) $(RHN_HEADERS) verify

disasm-check: $(RHN_OBJS) $(C_ZLIB_OBJS)
	@set -eu; \
	echo "Auditing compiled objects (fail-closed objdump check)..."; \
	audit_obj() { \
		obj="$$1"; kind="$$2"; \
		tmp=$$(mktemp); \
		trap 'rm -f "$$tmp"' EXIT; \
		objdump -d --no-show-raw-insn "$$obj" > "$$tmp"; \
		insns=$$(awk '/^[[:space:]]*[0-9a-f]+:/{c++} END{print c+0}' "$$tmp"); \
		if [ "$$insns" -eq 0 ]; then \
			echo "ERROR: $$obj produced zero disassembled instructions"; \
			rm -f "$$tmp"; exit 1; \
		fi; \
		avx_clmul=$$(awk '/^[[:space:]]*[0-9a-f]+:/{m=$$2; if (m ~ /^(v?pclmul|pmull|v[a-z])/ || $$0 ~ /%(y|z)mm[0-9]/) c++} END{print c+0}' "$$tmp"); \
		simd_arith=$$(awk '/^[[:space:]]*[0-9a-f]+:/{m=$$2; if (m ~ /^(pmadd|psad|pshufb|pmovmskb|pcmpeq|pcmpgt|padd|psub|pmul|pmin|pmax|pavg|pack|punpck|pblend|phadd|phsub|mpsadbw|ptest|pcmp[ei]str|addps|addpd|subps|subpd|mulps|mulpd|divps|divpd|sqrtps|sqrtpd|rcpps|rsqrtps|minps|minpd|maxps|maxpd|cmpps|cmppd|shufps|shufpd|unpcklps|unpckhps|unpcklpd|unpckhpd|haddp|hsubp|addsubp|dpp|blendp|roundp|movmskps|movmskpd)/) c++} END{print c+0}' "$$tmp"); \
		xmm_mem=$$(awk '/^[[:space:]]*[0-9a-f]+:/{if ($$0 ~ /%xmm[0-9]/) c++} END{print c+0}' "$$tmp"); \
		echo "  [$$kind] $$obj: insns=$$insns avx/clmul=$$avx_clmul packed_simd_arith=$$simd_arith total_xmm=$$xmm_mem"; \
		rm -f "$$tmp"; \
		if [ "$$avx_clmul" -ne 0 ]; then \
			echo "ERROR: prohibited AVX/CLMUL/YMM/ZMM instructions found in $$obj"; \
			exit 1; \
		fi; \
		if [ "$$kind" = "rhn" ] && [ "$$simd_arith" -ne 0 ]; then \
			echo "ERROR: prohibited packed SIMD arithmetic/compare instructions found in Rhenium scalar object $$obj"; \
			exit 1; \
		fi; \
		if [ "$$kind" = "c_zlib" ] && [ "$(NO_VECTORIZE)" = "1" ] && [ "$$simd_arith" -ne 0 ]; then \
			echo "ERROR: unexpected SIMD arithmetic in C baseline under NO_VECTORIZE=1 ($$obj)"; \
			exit 1; \
		fi; \
	}; \
	for o in $(RHN_OBJS); do audit_obj "$$o" rhn; done; \
	for o in $(C_ZLIB_OBJS); do audit_obj "$$o" c_zlib; done

test: compile disasm-check
	BENCH_ITERS=1 "$(RUN_DIR)/bench_zlib_scalar"

check: test

bench: compile disasm-check
	"$(RUN_DIR)/bench_zlib_scalar"

clean:
	rm -rf "$(BUILD_DIR)" "$(IFACE_DIR)"
