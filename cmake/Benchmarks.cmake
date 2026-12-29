# Included from the top-level CMakeLists.txt.

# =============================================================================
# Benchmarks
# =============================================================================

option(SPRING_BUILD_BENCHMARKS "Build the spring-bench benchmark runner" OFF)
if(NOT SPRING_BUILD_BENCHMARKS)
    return()
endif()

add_executable(
    spring-bench
    tests/bench/main.cpp
    tests/bench/common.cpp
    tests/bench/json.cpp
    tests/bench/process.cpp
    tests/bench/regression.cpp
    tests/bench/suite.cpp
    tests/bench/thread_crc.cpp
    ${source_dir}/archive/sha256.cpp
)
target_include_directories(spring-bench PRIVATE ${spring_app_include_dirs})
target_compile_definitions(
    spring-bench
    PRIVATE SPRING_BENCH_ROOT_DIR="${CMAKE_SOURCE_DIR}"
)
spring_apply_common_target_settings(spring-bench)
target_link_libraries(spring-bench PRIVATE ZLIB::ZLIB Threads::Threads)
spring_link_windows_system_libraries(spring-bench)
