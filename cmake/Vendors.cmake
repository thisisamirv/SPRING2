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
    "Statically link libgcc/libstdc++/libgomp on supported toolchains"
    ${_spring_static_runtimes_default}
)
unset(_spring_static_runtimes_default)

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

# =============================================================================
# Toolchain miscompilation workarounds
# =============================================================================

# Workaround for ClangCL x64 miscompilation on Windows.
# ClangCL with /O2 miscompiles various code paths for complex real-world inputs
# (e.g., reads >80bp, varied quality, complex IDs), causing access violations
# (0xC0000005). The issue affects both vendor libraries and the main application.
# We override the Release-build optimization flags globally in this scope so
# that all targets -- including spring2.exe and the test executables -- compile
# with /Od. Vendor subdirectories that already apply this override locally
# (libbsc, cloudflare_zlib) will continue to work correctly.
if(
    WIN32
    AND SPRING_MSVC_FRONTEND
    AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
    AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$"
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
                "/Od"
                CMAKE_C_FLAGS_${cfg}
                "${CMAKE_C_FLAGS_${cfg}}"
            )
            string(
                REGEX REPLACE "/O[0-9dtx]"
                "/Od"
                CMAKE_CXX_FLAGS_${cfg}
                "${CMAKE_CXX_FLAGS_${cfg}}"
            )
            # Also remove /Ob[0-9] (inline expansion control) that appears in RelWithDebInfo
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
        message(
            NOTICE
            "Using /Od (no optimization) globally for ClangCL x64 to avoid access violations"
        )
    endif()
endif()

# Workaround for MSVC ARM64 miscompilation on Windows.
# MSVC ARM64 with /O2 miscompiles gzip-related code paths in the main application
# (io_utils.cpp and related), causing access violations (0xC0000005) when reading
# gzip-compressed input files. Vendor libraries (cloudflare_zlib, libbsc) already
# have their own per-directory /Od overrides; this global override extends the same
# protection to the main spring2 application code and any other targets in scope.
if(
    WIN32
    AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC"
    AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$"
)
    foreach(cfg RELEASE RELWITHDEBINFO MINSIZEREL)
        string(
            REGEX REPLACE "/O[0-9dtx]"
            "/Od"
            CMAKE_C_FLAGS_${cfg}
            "${CMAKE_C_FLAGS_${cfg}}"
        )
        string(
            REGEX REPLACE "/O[0-9dtx]"
            "/Od"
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
    message(
        NOTICE
        "Using /Od (no optimization) globally for MSVC ARM64 to avoid access violations"
    )
endif()

add_vendor_subdirectory_no_install(pthash "${CMAKE_BINARY_DIR}/pthash-build")

# =============================================================================
# Vendor subdirectories
# =============================================================================

add_vendor_subdirectory_no_install(libbsc "${CMAKE_BINARY_DIR}/libbsc-build")
if(TARGET libbsc AND SPRING_OPENMP_INCLUDE_DIRS)
    target_include_directories(
        libbsc
        SYSTEM
        PRIVATE ${SPRING_OPENMP_INCLUDE_DIRS}
    )
endif()
if(TARGET libbsc AND SPRING_LIBBSC_OPENMP_DEFINITIONS)
    target_compile_definitions(
        libbsc
        PRIVATE ${SPRING_LIBBSC_OPENMP_DEFINITIONS}
    )
endif()
# SPRING2 uses libdeflate for gzip/deflate compress (levels 1-9) + CRC32 only.
add_vendor_subdirectory_no_install(libdeflate "${CMAKE_BINARY_DIR}/libdeflate-build")

add_vendor_subdirectory_no_install(cloudflare_zlib "${CMAKE_BINARY_DIR}/cloudflare_zlib-build")
