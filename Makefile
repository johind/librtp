# Developer commands for librtp. Every target wraps the CMake presets in CMakePresets.json,
# which remain the canonical interface on every platform.

CMAKE ?= cmake
CTEST ?= ctest
# Homebrew LLVM provides clang-tidy and a clang with libFuzzer on macOS. Elsewhere, the tools
# are taken from PATH unless CLANG_TIDY or FUZZ_CC is set.
LLVM_PREFIX ?= $(shell brew --prefix --installed llvm 2>/dev/null)
LLVM_BIN := $(if $(LLVM_PREFIX),$(LLVM_PREFIX)/bin/,)
CLANG_TIDY ?= $(LLVM_BIN)clang-tidy
FUZZ_CC ?= $(LLVM_BIN)clang
# Seconds the libFuzzer target runs in `make fuzz`. It must be positive: libFuzzer treats 0 as
# no limit.
FUZZ_SECONDS ?= 30

DEV_OPTIONS := -DRTP_CLANG_TIDY="$(CLANG_TIDY)"

.PHONY: check configure build test test-sanitizers test-shared format format-check \
	static-analysis fuzz clean

check: test test-shared format-check static-analysis

configure:
	$(CMAKE) --preset dev $(DEV_OPTIONS)

build: configure
	$(CMAKE) --build --preset dev

test: build
	$(CTEST) --preset dev

test-sanitizers:
	$(CMAKE) --preset sanitizer $(DEV_OPTIONS)
	$(CMAKE) --build --preset sanitizer
	$(CTEST) --preset sanitizer

test-shared:
	$(CMAKE) --preset shared
	$(CMAKE) --build --preset shared
	$(CTEST) --preset shared

format: configure
	$(CMAKE) --build build/dev --target format

format-check: configure
	$(CMAKE) --build build/dev --target format-check

static-analysis: build
	$(CMAKE) --build build/dev --target static-analysis

fuzz:
	$(CMAKE) --preset fuzz -DCMAKE_C_COMPILER="$(FUZZ_CC)"
	$(CMAKE) --build --preset fuzz
	build/fuzz/rtp_fuzz -max_total_time=$(FUZZ_SECONDS)

clean:
	$(CMAKE) -E rm -rf build
