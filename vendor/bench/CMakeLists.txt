cmake_minimum_required(VERSION 3.31)
project(spring_vendor_benchmarks LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build configuration" FORCE)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/bin")
endforeach()

get_filename_component(SPRING_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
include(CheckLinkerFlag)
include(CheckIPOSupported)
include("${SPRING_ROOT}/cmake/Compiler.cmake")
set(build_vendor_dir "${SPRING_ROOT}/vendor")
include("${SPRING_ROOT}/cmake/Vendors.cmake")

add_library(vendor_benchmark_support INTERFACE)
target_include_directories(
    vendor_benchmark_support
    INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${SPRING_ROOT}/src"
        "${SPRING_ROOT}/src/common"
)
if(MINGW AND SPRING_STATIC_RUNTIMES)
    target_link_options(
        vendor_benchmark_support
        INTERFACE -static-libgcc -static-libstdc++
    )
endif()

foreach(
    library
    libbsc
    libsais
    libdeflate
    zlib
    pthash
    bits
    xxhash
)
    add_executable(bench_${library} bench_${library}.cpp)
    target_link_libraries(bench_${library} PRIVATE vendor_benchmark_support)
endforeach()
target_link_libraries(bench_libbsc PRIVATE libbsc)
target_link_libraries(bench_libsais PRIVATE libbsc)
target_link_libraries(
    bench_libdeflate
    PRIVATE libdeflate::libdeflate_static spring_cloudflare_zlib
)
target_link_libraries(
    bench_zlib
    PRIVATE spring_cloudflare_zlib libdeflate::libdeflate_static
)
foreach(library pthash bits xxhash)
    target_link_libraries(bench_${library} PRIVATE pthash)
endforeach()
