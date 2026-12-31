.PHONY: help build dev test test-unit test-integration test-capi test-smoke test-fuzz fmt clang-tidy cppcheck mint valgrind configure-tests build-bench bench bench-quick bench-regression bench-thread-crc bench-memory bench-disk bench-legacy bench-vendor bench-prepare-inputs bench-report

CMAKE ?= cmake
CTEST ?= ctest
CLANG_FORMAT ?= clang-format
VENDOR_ARGS ?=
MINT_ARGS ?=

ifeq ($(OS),Windows_NT)
CMAKE_DEV = $(CMAKE) -DSPRING_MAKE_BUILD_DIR=out\build\make-dev -P cmake\MakeMSVC.cmake --
CMAKE_RELEASE = $(CMAKE) -DSPRING_MAKE_BUILD_DIR=out\build\release -P cmake\MakeMSVC.cmake --
CMAKE_BENCH = $(CMAKE) -DSPRING_MAKE_BUILD_DIR=out\build\make-bench -P cmake\MakeMSVC.cmake --
TIDY = out\build\make-dev\spring-clang-tidy.exe
CPPCHECK_DRIVER = out\build\make-dev\spring-cppcheck.exe
BENCH = out\build\make-bench\spring-bench.exe
MINT = out\build\make-dev\spring-mint-fixtures.exe
VALGRIND = out\build\make-dev\spring-valgrind-smoke.exe
SPRING_BIN ?= out\build\make-bench\spring2.exe
else
CMAKE_DEV = $(CMAKE)
CMAKE_RELEASE = $(CMAKE)
CMAKE_BENCH = $(CMAKE)
TIDY = ./out/build/make-dev/spring-clang-tidy
CPPCHECK_DRIVER = ./out/build/make-dev/spring-cppcheck
BENCH = ./out/build/make-bench/spring-bench
MINT = ./out/build/make-dev/spring-mint-fixtures
VALGRIND = ./out/build/make-dev/spring-valgrind-smoke
SPRING_BIN ?= ./out/build/make-bench/spring2
endif

build:
	$(CMAKE_RELEASE) --preset release
	$(CMAKE_RELEASE) --build --preset release

help:
	@$(CMAKE) -E echo "SPRING2 Make targets:"
	@$(CMAKE) -E echo "  build              Build the Release executable"
	@$(CMAKE) -E echo "  dev                Build the Debug executable, library, and tests"
	@$(CMAKE) -E echo "  test               Build and run all CTest tests"
	@$(CMAKE) -E echo "  test-unit          Run unit tests"
	@$(CMAKE) -E echo "  test-integration   Run integration and archive-spec tests"
	@$(CMAKE) -E echo "  test-capi          Run C API tests"
	@$(CMAKE) -E echo "  test-smoke         Run smoke tests"
	@$(CMAKE) -E echo "  test-fuzz          Run bounded fuzzing campaigns on Linux"
	@$(CMAKE) -E echo "  bench              Run quick, regression, and vendor benchmarks"
	@$(CMAKE) -E echo "  bench-quick, bench-regression, bench-vendor"
	@$(CMAKE) -E echo "  bench-thread-crc, bench-memory, bench-disk, bench-legacy"
	@$(CMAKE) -E echo "  bench-prepare-inputs, bench-report"
	@$(CMAKE) -E echo "  bench-vendor-<library>  Run one vendor benchmark"
	@$(CMAKE) -E echo "  fmt                Format C and C++ source files"
	@$(CMAKE) -E echo "  clang-tidy         Run clang-tidy on the project"
	@$(CMAKE) -E echo "  cppcheck           Run extended cppcheck configurations and style checks"
	@$(CMAKE) -E echo "  mint               Mint fixtures with MINT_ARGS=..."
	@$(CMAKE) -E echo "  valgrind           Run smoke tests under Valgrind"
	@$(CMAKE) -E echo "  help               Show this message"

configure-tests:
	$(CMAKE_DEV) --preset make-dev

dev: configure-tests
	$(CMAKE_DEV) --build --preset make-dev
	$(CMAKE_DEV) --build --preset make-dev --target capi-tests

test: dev
	$(CTEST) --preset make-dev --no-tests=error

test-unit: configure-tests
	$(CMAKE_DEV) --build --preset make-dev --target unit-tests
	$(CTEST) --preset make-dev --no-tests=error -R "^unit_"

test-integration: configure-tests
	$(CMAKE_DEV) --build --preset make-dev --target integration-tests spring-check-archive-spec
	$(CTEST) --preset make-dev --no-tests=error -R "^(integration_|spec_reader$$)"

test-capi: configure-tests
	$(CMAKE_DEV) --build --preset make-dev --target capi-tests
	$(CTEST) --preset make-dev --no-tests=error -R "^capi_"

test-smoke: configure-tests
	$(CMAKE_DEV) --build --preset make-dev --target smoke-tests
	$(CTEST) --preset make-dev --no-tests=error -R "^smoke_"

test-fuzz:
	$(CMAKE) --preset make-fuzz
	$(CMAKE) --build --preset make-fuzz
	$(CMAKE) -E env --unset=SPRING2_EXECUTABLE bash tests/fuzz/seed_corpus.sh out/fuzz-corpus/make
	$(CMAKE) -E make_directory out/fuzz-corpus/make/crashes
	@set -e; for target in fastq tar metadata blocks archive; do \
		./out/build/make-fuzz/fuzz-$$target -runs=10000 -max_total_time=60 -max_len=65536 \
			-timeout=10 -rss_limit_mb=2048 -artifact_prefix=out/fuzz-corpus/make/crashes/ \
			out/fuzz-corpus/make/$$target; \
	done

build-bench:
	$(CMAKE_BENCH) --preset make-bench
	$(CMAKE_BENCH) --build --preset make-bench

bench: build-bench
	$(CMAKE) -E env "SPRING_BIN=$(SPRING_BIN)" "$(BENCH)" quick
	$(CMAKE) -E env "SPRING_BIN=$(SPRING_BIN)" "$(BENCH)" regression
	$(CMAKE) -E env "SPRING_BIN=$(SPRING_BIN)" "$(BENCH)" vendor $(VENDOR_ARGS)

bench-quick bench-regression bench-thread-crc bench-memory bench-disk bench-legacy bench-prepare-inputs bench-report: bench-%: build-bench
	$(CMAKE) -E env "SPRING_BIN=$(SPRING_BIN)" "$(BENCH)" $*

bench-vendor: build-bench
	$(CMAKE) -E env "SPRING_BIN=$(SPRING_BIN)" "$(BENCH)" vendor $(VENDOR_ARGS)

VENDOR_LIBRARIES = libbsc libsais libdeflate zlib pthash bits xxhash
.PHONY: $(addprefix bench-vendor-,$(VENDOR_LIBRARIES))
$(addprefix bench-vendor-,$(VENDOR_LIBRARIES)): bench-vendor-%: build-bench
	$(CMAKE) -E env "SPRING_BIN=$(SPRING_BIN)" "$(BENCH)" vendor $* $(VENDOR_ARGS)

fmt:
	$(CMAKE) "-DCLANG_FORMAT=$(CLANG_FORMAT)" -P cmake/Format.cmake

clang-tidy: configure-tests
	$(CMAKE_DEV) --build --preset make-dev --target spring-clang-tidy
	"$(TIDY)" --build-dir out/build/make-dev src vendor tests tools/dev
	"$(TIDY)" --build-dir out/build/make-dev --include-headers include

cppcheck: configure-tests
	$(CMAKE_DEV) --build --preset make-dev --target spring-cppcheck
	"$(CPPCHECK_DRIVER)" --deep src vendor tests tools/dev include

mint: configure-tests
	$(CMAKE_DEV) --build --preset make-dev --target spring-mint-fixtures
	"$(MINT)" $(MINT_ARGS)

valgrind: configure-tests
	$(CMAKE_DEV) --build --preset make-dev --target spring-valgrind-smoke
	"$(VALGRIND)" --build-dir out/build/make-dev
