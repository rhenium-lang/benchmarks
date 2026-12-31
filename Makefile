# SPDX-License-Identifier: Apache-2.0 OR MIT
.NOTPARALLEL:
.PHONY: all compile verify check test check-san bench bench-codecs check-codecs disasm-check aarch64-audit clean help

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
ZLIB_SRC            ?=
NO_VECTORIZE        ?= 0
CPU                 ?= x86-64
REQUIRE_MINIMAL_TCB ?= 0

ZLIB_SRC_ABS := $(if $(strip $(ZLIB_SRC)),$(abspath $(ZLIB_SRC)),)

ZLIB_MAKE_VARS := RHENIUMC="$(RHENIUMC)" RHENIUM_VERIFY_CERT="$(RHENIUM_VERIFY_CERT)" CC="$(CC)" AR="$(AR)" ZLIB_SRC="$(ZLIB_SRC_ABS)" NO_VECTORIZE="$(NO_VECTORIZE)"
ifdef RHN_FLAGS
ZLIB_MAKE_VARS += RHN_FLAGS="$(RHN_FLAGS)"
endif
ifdef CFLAGS
ZLIB_MAKE_VARS += CFLAGS="$(CFLAGS)"
endif

BEYOND_C_MAKE_VARS := RHENIUMC="$(RHENIUMC)" RHENIUM_VERIFY_CERT="$(RHENIUM_VERIFY_CERT)" CPU="$(CPU)" REQUIRE_MINIMAL_TCB="$(REQUIRE_MINIMAL_TCB)"
ifdef CLANG
BEYOND_C_MAKE_VARS += CLANG="$(CLANG)"
endif
ifdef CLANGXX
BEYOND_C_MAKE_VARS += CLANGXX="$(CLANGXX)"
endif
ifdef GCC
BEYOND_C_MAKE_VARS += GCC="$(GCC)"
endif
ifdef OBJCOPY
BEYOND_C_MAKE_VARS += OBJCOPY="$(OBJCOPY)"
endif
ifdef LLVM_LINK
BEYOND_C_MAKE_VARS += LLVM_LINK="$(LLVM_LINK)"
endif
ifdef LLVM_OPT
BEYOND_C_MAKE_VARS += LLVM_OPT="$(LLVM_OPT)"
endif
ifdef LLVM_LLC
BEYOND_C_MAKE_VARS += LLVM_LLC="$(LLVM_LLC)"
endif
ifdef LLVM_OBJDUMP
BEYOND_C_MAKE_VARS += LLVM_OBJDUMP="$(LLVM_OBJDUMP)"
endif
ifdef LLVM_LIB
BEYOND_C_MAKE_VARS += LLVM_LIB="$(LLVM_LIB)"
endif

LIBS_DIR    ?=
RIVALS_DIR  ?=
CORPORA_DIR ?=

CODECS_MAKE_VARS := RHENIUMC="$(RHENIUMC)" RHENIUM_VERIFY_CERT="$(RHENIUM_VERIFY_CERT)" CPU="$(CPU)"
ifdef CLANG
CODECS_MAKE_VARS += CLANG="$(CLANG)"
endif
ifdef LIBS_DIR
ifneq ($(strip $(LIBS_DIR)),)
CODECS_MAKE_VARS += LIBS_DIR="$(abspath $(LIBS_DIR))"
endif
endif
ifdef RIVALS_DIR
ifneq ($(strip $(RIVALS_DIR)),)
CODECS_MAKE_VARS += RIVALS_DIR="$(abspath $(RIVALS_DIR))"
endif
endif
ifdef CORPORA_DIR
ifneq ($(strip $(CORPORA_DIR)),)
CODECS_MAKE_VARS += CORPORA_DIR="$(abspath $(CORPORA_DIR))"
endif
endif

all: compile

compile:
	$(MAKE) -C zlib-scalar compile $(ZLIB_MAKE_VARS)
	$(MAKE) -C beyond-c all $(BEYOND_C_MAKE_VARS)

verify:
	$(MAKE) -C zlib-scalar verify $(ZLIB_MAKE_VARS)
	$(MAKE) -C beyond-c certificates $(BEYOND_C_MAKE_VARS)

disasm-check:
	$(MAKE) -C zlib-scalar disasm-check $(ZLIB_MAKE_VARS)

check-san:
	$(MAKE) -C beyond-c check-san $(BEYOND_C_MAKE_VARS)

aarch64-audit:
	$(MAKE) -C beyond-c aarch64-audit $(BEYOND_C_MAKE_VARS)

check:
	$(MAKE) -C zlib-scalar test $(ZLIB_MAKE_VARS)
	$(MAKE) -C beyond-c check check-san $(BEYOND_C_MAKE_VARS)

test: check

bench:
	$(MAKE) -C zlib-scalar bench $(ZLIB_MAKE_VARS)
	$(MAKE) -C beyond-c bench $(BEYOND_C_MAKE_VARS)

check-codecs:
	$(MAKE) -C codecs check $(CODECS_MAKE_VARS)

bench-codecs:
	$(MAKE) -C codecs bench $(CODECS_MAKE_VARS)

clean:
	$(MAKE) -C zlib-scalar clean
	$(MAKE) -C beyond-c clean
	$(MAKE) -C codecs clean

help:
	@echo "rhenium-lang/benchmarks targets:"
	@echo "  make compile       - Compile zlib-scalar and beyond-c suites"
	@echo "  make verify        - Verify all .rhcert v5 certificates across both suites"
	@echo "  make disasm-check  - Audit zlib-scalar objects for prohibited SIMD/CLMUL instructions"
	@echo "  make check         - Run full zlib-scalar parity + beyond-c audit, parity, and ASan/UBSan checks"
	@echo "  make test          - Alias for make check"
	@echo "  make check-san     - Run ASan+UBSan verification on beyond-c C kernels and harness"
	@echo "  make aarch64-audit - Cross-compile beyond-c to aarch64-linux-gnu and audit disassembly"
	@echo "  make bench         - Run full zlib-scalar and beyond-c benchmarks"
	@echo "  make clean         - Remove all build artifacts"
	@echo ""
	@echo "Overrides: RHENIUM_ROOT=... RHENIUMC=... RHENIUM_VERIFY_CERT=... CC=clang CPU=x86-64|x86-64-v3|skylake-avx512 ZLIB_SRC=... NO_VECTORIZE=0|1"
