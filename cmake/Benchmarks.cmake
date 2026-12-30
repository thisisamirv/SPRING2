# Included from the top-level CMakeLists.txt.

# =============================================================================
# Benchmarks
# =============================================================================

option(SPRING_BUILD_BENCHMARKS "Build the benchmark runners" OFF)
if(NOT SPRING_BUILD_BENCHMARKS)
	return()
endif()

add_executable(spring-bench
	tests/bench/main.cpp
	tests/support/benchmark_context.cpp
	tests/support/benchmark_inputs.cpp
	tests/support/json.cpp
	tests/support/log_timings.cpp
	tests/support/measured_process.cpp
	tests/support/sequence_files.cpp
	tests/bench/quick.cpp
	tests/bench/regression.cpp
	tests/bench/comparison.cpp
	tests/bench/thread_crc.cpp
	tests/bench/vendor_comparison.cpp
	${source_dir}/archive/sha256.cpp
)
target_include_directories(spring-bench
	PRIVATE
		${spring_app_include_dirs}
		"${CMAKE_SOURCE_DIR}/tests/support"
)
target_compile_definitions(spring-bench
	PRIVATE
		SPRING_BENCH_ROOT_DIR="${CMAKE_SOURCE_DIR}"
		SPRING_VENDOR_BENCH_BUILD_DIR="${CMAKE_BINARY_DIR}"
		SPRING_VENDOR_BENCH_EXECUTABLE="$<TARGET_FILE:vendor-bench>"
)
spring_apply_common_target_settings(spring-bench)
target_link_libraries(spring-bench
	PRIVATE
		spring_platform
		ZLIB::ZLIB
		Threads::Threads
)
spring_link_windows_system_libraries(spring-bench)

add_executable(vendor-bench tests/bench/vendor_workloads.cpp)
target_include_directories(vendor-bench
	PRIVATE
		"${CMAKE_SOURCE_DIR}/tests/bench"
		"${CMAKE_SOURCE_DIR}/tests/support"
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/src/common"
)
if(MINGW AND SPRING_STATIC_RUNTIMES)
	target_link_options(vendor-bench
		PRIVATE
			-static-libgcc
			-static-libstdc++
	)
endif()
target_link_libraries(vendor-bench
	PRIVATE
		libbsc
		libdeflate::libdeflate_static
		spring_cloudflare_zlib
		pthash
)
add_dependencies(spring-bench vendor-bench)
