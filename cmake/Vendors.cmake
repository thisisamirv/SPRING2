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
# Off by default so release and package builds are unchanged. Position-
# independent code must be requested before any target is created so that the
# vendored static libraries can be linked into the shared object.
option(
    SPRING_BUILD_LIBRARY
    "Build and install libspring2, the shared library exposing the C API"
    OFF
)
if(SPRING_BUILD_LIBRARY)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

# =============================================================================
# Vendor subdirectory helper
# =============================================================================

macro(add_vendor_subdirectory_no_install component binary_dir)
    set(_spring_prev_suppress_vendor_install
        "${SPRING_SUPPRESS_VENDOR_INSTALL}"
    )
    set(SPRING_SUPPRESS_VENDOR_INSTALL TRUE)
    set(SPRING_SUPPRESS_VENDOR_INSTALL
        TRUE
        CACHE INTERNAL
        "Suppress install rules for vendored dependencies"
        FORCE
    )
    set(SPRING_VENDOR_COMPONENT "${component}")
    add_subdirectory("${build_vendor_dir}" "${binary_dir}" ${ARGN})
    unset(SPRING_VENDOR_COMPONENT)
    set(SPRING_SUPPRESS_VENDOR_INSTALL
        "${_spring_prev_suppress_vendor_install}"
    )
    set(SPRING_SUPPRESS_VENDOR_INSTALL
        "${_spring_prev_suppress_vendor_install}"
        CACHE INTERNAL
        "Suppress install rules for vendored dependencies"
        FORCE
    )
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
# Toolchain miscompilation workarounds
# =============================================================================

# Keep a reduced-optimization fallback only for 32-bit ARM ClangCL. Optimized
# x86/x64 builds are covered by CI; these are the Windows MSVC-ABI ARM IDs.
if(
    WIN32
    AND SPRING_MSVC_FRONTEND
    AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
    AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "^(ARMV4I|ARMV5I|ARMV7)$"
)
    get_filename_component(
        _spring_compiler_name_we
        "${CMAKE_CXX_COMPILER}"
        NAME_WE
    )
    if(_spring_compiler_name_we STREQUAL "clang-cl")
        foreach(cfg RELEASE RELWITHDEBINFO MINSIZEREL)
            string(
                REGEX REPLACE "/O[0-9dtx]"
                "/O1"
                CMAKE_C_FLAGS_${cfg}
                "${CMAKE_C_FLAGS_${cfg}}"
            )
            string(
                REGEX REPLACE "/O[0-9dtx]"
                "/O1"
                CMAKE_CXX_FLAGS_${cfg}
                "${CMAKE_CXX_FLAGS_${cfg}}"
            )
            string(
                REGEX REPLACE "/Ob[0-9]"
                ""
                CMAKE_C_FLAGS_${cfg}
                "${CMAKE_C_FLAGS_${cfg}}"
            )
            string(
                REGEX REPLACE "/Ob[0-9]"
                ""
                CMAKE_CXX_FLAGS_${cfg}
                "${CMAKE_CXX_FLAGS_${cfg}}"
            )
        endforeach()
        message(NOTICE "Using /O1 fallback for 32-bit ARM ClangCL")
    endif()
endif()

add_vendor_subdirectory_no_install(pthash "${CMAKE_BINARY_DIR}/pthash-build")

# =============================================================================
# Vendor subdirectories
# =============================================================================

add_vendor_subdirectory_no_install(libbsc "${CMAKE_BINARY_DIR}/libbsc-build")
# SPRING2 uses libdeflate for gzip/deflate compress (levels 1-9) + CRC32 only.
add_vendor_subdirectory_no_install(
    libdeflate
    "${CMAKE_BINARY_DIR}/libdeflate-build"
)

add_vendor_subdirectory_no_install(
    cloudflare_zlib
    "${CMAKE_BINARY_DIR}/cloudflare_zlib-build"
)
