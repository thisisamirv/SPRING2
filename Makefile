.PHONY: help build dev test test-unit test-support test-integration test-capi test-smoke test-fuzz clang-tidy cppcheck mint valgrind configure-tests build-bench bench bench-quick bench-regression bench-thread-crc bench-memory bench-disk bench-legacy bench-vendor bench-prepare-inputs bench-report

CMAKE ?= cmake
CTEST ?= ctest
VENDOR_ARGS ?=
MINT_ARGS ?=

ifeq ($(OS),Windows_NT)
TIDY = out\build\make-dev\spring-clang-tidy.exe
CPPCHECK = out\build\make-dev\spring-cppcheck.exe
BENCH = out\build\make-bench\spring-bench.exe
MINT = out\build\make-dev\spring-mint-fixtures.exe
VALGRIND = out\build\make-dev\spring-valgrind-smoke.exe
SPRING_BIN ?= out\build\make-bench\spring2.exe
else
TIDY = ./out/build/make-dev/spring-clang-tidy
CPPCHECK = ./out/build/make-dev/spring-cppcheck
BENCH = ./out/build/make-bench/spring-bench
MINT = ./out/build/make-dev/spring-mint-fixtures
VALGRIND = ./out/build/make-dev/spring-valgrind-smoke
SPRING_BIN ?= ./out/build/make-bench/spring2
endif

build:
	$(CMAKE) --preset release
	$(CMAKE) --build --preset release

help:
	@$(CMAKE) -E echo "SPRING2 Make targets:"
	@$(CMAKE) -E echo "  build              Build the Release executable"
	@$(CMAKE) -E echo "  dev                Build the Debug executable, library, and tests"
	@$(CMAKE) -E echo "  test               Build and run all CTest tests"
	@$(CMAKE) -E echo "  test-unit          Run unit tests"
	@$(CMAKE) -E echo "  test-support       Run developer-tool tests"
	@$(CMAKE) -E echo "  test-integration   Run integration and archive-spec tests"
	@$(CMAKE) -E echo "  test-capi          Run C API tests"
	@$(CMAKE) -E echo "  test-smoke         Run smoke tests"
	@$(CMAKE) -E echo "  test-fuzz          Run bounded fuzzing campaigns on Linux"
	@$(CMAKE) -E echo "  bench              Run quick, regression, and vendor benchmarks"
	@$(CMAKE) -E echo "  bench-quick, bench-regression, bench-vendor"
	@$(CMAKE) -E echo "  bench-thread-crc, bench-memory, bench-disk, bench-legacy"
	@$(CMAKE) -E echo "  bench-prepare-inputs, bench-report"
	@$(CMAKE) -E echo "  bench-vendor-<library>  Run one vendor benchmark"
	@$(CMAKE) -E echo "  clang-tidy         Run clang-tidy on the project"
	@$(CMAKE) -E echo "  cppcheck           Run cppcheck on the project"
	@$(CMAKE) -E echo "  mint               Mint fixtures with MINT_ARGS=..."
	@$(CMAKE) -E echo "  valgrind           Run smoke tests under Valgrind"
	@$(CMAKE) -E echo "  help               Show this message"

configure-tests:
	$(CMAKE) --preset make-dev

dev: configure-tests
	$(CMAKE) --build --preset make-dev
	$(CMAKE) --build --preset make-dev --target capi-tests

test: dev
	$(CTEST) --preset make-dev --no-tests=error

test-unit: configure-tests
	$(CMAKE) --build --preset make-dev --target unit-tests
	$(CTEST) --preset make-dev --no-tests=error -R "^unit_"

test-support: configure-tests
	$(CMAKE) --build --preset make-dev --target cppcheck-driver-tests mint-fixtures-tests sbom-generator-tests assay-reference-tests archive-spec-core-tests compile-database-tests lint-cache-tests clang-tidy-driver-tests
	$(CTEST) --preset make-dev --no-tests=error -R "^(cppcheck_driver|mint_fixtures|sbom_generator|assay_reference|archive_spec_core|compile_database|lint_cache|clang_tidy_driver)$$"

test-integration: configure-tests
	$(CMAKE) --build --preset make-dev --target integration-tests spring-check-archive-spec
	$(CTEST) --preset make-dev --no-tests=error -R "^(integration_|spec_reader$$)"

test-capi: configure-tests
	$(CMAKE) --build --preset make-dev --target capi-tests
	$(CTEST) --preset make-dev --no-tests=error -R "^capi_"

test-smoke: configure-tests
	$(CMAKE) --build --preset make-dev --target smoke-tests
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
	$(CMAKE) --preset make-bench
	$(CMAKE) --build --preset make-bench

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

clang-tidy: configure-tests
	$(CMAKE) --build --preset make-dev --target spring-clang-tidy
	"$(TIDY)" --build-dir out/build/make-dev src vendor tests tools/dev
	"$(TIDY)" --build-dir out/build/make-dev --include-headers include

cppcheck: configure-tests
	$(CMAKE) --build --preset make-dev --target spring-cppcheck
	"$(CPPCHECK)" src vendor tests tools/dev include

mint: configure-tests
	$(CMAKE) --build --preset make-dev --target spring-mint-fixtures
	"$(MINT)" $(MINT_ARGS)

valgrind: configure-tests
	$(CMAKE) --build --preset make-dev --target spring-valgrind-smoke
	"$(VALGRIND)" --build-dir out/build/make-dev
