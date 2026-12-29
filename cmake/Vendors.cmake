# Included from the top-level CMakeLists.txt.

# =============================================================================
# Runtime linking options
# =============================================================================

# Option to statically link common GCC runtimes so the executable can run
# on Windows `cmd.exe` without shipping DLLs next to the binary.
set(_spring_static_runtimes_default OFF)
if(WIN32)
    set(_spring_static_runtimes_default ON)
endif()
option(
    SPRING_STATIC_RUNTIMES
    "Statically link libgcc/libstdc++ on supported toolchains"
    ${_spring_static_runtimes_default}
)
unset(_spring_static_runtimes_default)

# Optional shared library with the read-side C API (include/spring2/spring2.h).
# Off by default so release and package builds do not ship it.
option(
    SPRING_BUILD_LIBRARY
    "Build and install libspring2, the shared library exposing the C API"
    OFF
)

# =============================================================================
# Vendor subdirectory helper
# =============================================================================

macro(add_vendor_component component binary_dir)
    set(SPRING_VENDOR_COMPONENT "${component}")
    add_subdirectory("${build_vendor_dir}" "${binary_dir}" ${ARGN})
    unset(SPRING_VENDOR_COMPONENT)
endmacro()

# =============================================================================
# Vendor include directory
# =============================================================================

set(include_dir ${CMAKE_SOURCE_DIR}/src)

add_library(
    spring_memory_budget
    STATIC
    "${CMAKE_SOURCE_DIR}/src/resource/memory_budget.cpp"
)
target_include_directories(
    spring_memory_budget
    PUBLIC "${CMAKE_SOURCE_DIR}/src"
)
if(MSVC)
    target_compile_options(spring_memory_budget PRIVATE /W4 /WX)
else()
    target_compile_options(spring_memory_budget PRIVATE -Wall -Wextra -Werror)
endif()
find_package(Threads REQUIRED)
target_link_libraries(spring_memory_budget PUBLIC Threads::Threads)

# =============================================================================
# Vendor subdirectories
# =============================================================================

add_vendor_component(pthash "${CMAKE_BINARY_DIR}/pthash-build")
add_vendor_component(libbsc "${CMAKE_BINARY_DIR}/libbsc-build")
# SPRING2 uses libdeflate for gzip/deflate compress (levels 1-9) + CRC32 only.
add_vendor_component(libdeflate "${CMAKE_BINARY_DIR}/libdeflate-build")
add_vendor_component(
    cloudflare_zlib
    "${CMAKE_BINARY_DIR}/cloudflare_zlib-build"
)
