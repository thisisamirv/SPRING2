#!/bin/bash
set -ex

: "${SRC_DIR:?SRC_DIR must be set}"
: "${PREFIX:?PREFIX must be set}"
: "${BUILD_PREFIX:?BUILD_PREFIX must be set}"

if [[ -z "${CPU_COUNT:-}" ]]; then
	if command -v nproc >/dev/null 2>&1; then
		CPU_COUNT="$(nproc)"
	elif command -v sysctl >/dev/null 2>&1; then
		CPU_COUNT="$(sysctl -n hw.ncpu 2>/dev/null || true)"
	fi
	CPU_COUNT="${CPU_COUNT:-2}"
fi

NASM="${BUILD_PREFIX}/bin/nasm"
if [[ ! -x "${NASM}" ]]; then
	echo "Expected conda-forge nasm at ${NASM}" >&2
	exit 1
fi

rm -rf build
mkdir -p build
cd build

# SPRING_NASM_EXECUTABLE: upstream otherwise prefers the prebuilt nasm binaries
# vendored in tools/host over the one on PATH.
# OpenMP_ROOT: keep FindOpenMP on the conda prefix instead of Homebrew's libomp.
# SPRING_BUNDLE_RUNTIME_LIBS=OFF: rely on libgomp/llvm-openmp run_exports.
cmake ${CMAKE_ARGS} \
	-DCMAKE_BUILD_TYPE=Release \
	-DSPRING_ENABLE_COMPILER_CACHE=OFF \
	-DSPRING_BUNDLE_RUNTIME_LIBS=OFF \
	-DSPRING_NASM_EXECUTABLE="${NASM}" \
	-DOpenMP_ROOT="${PREFIX}" \
	"${SRC_DIR}" || (cat CMakeFiles/CMakeConfigureLog.yaml && exit 1)

cmake --build . --parallel "${CPU_COUNT}"
cmake --install .
