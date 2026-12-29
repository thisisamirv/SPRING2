cmake_minimum_required(VERSION 3.31)
project(spring_cloudflare_zlib C)
# Pruned for SPRING2: gzip input, inflate, uncompress, and checksums.
add_library(spring_cloudflare_zlib STATIC scripts/zlib.c)
# OpenSSL may also link a full zlib. Keep this reduced implementation's
# exported symbols separate so both libraries can coexist.
target_compile_definitions(
    spring_cloudflare_zlib
    PUBLIC
        crc32=spring_zlib_crc32
        gzbuffer=spring_zlib_gzbuffer
        gzclose=spring_zlib_gzclose
        gzerror=spring_zlib_gzerror
        gzoffset=spring_zlib_gzoffset
        gzopen=spring_zlib_gzopen
        gzread=spring_zlib_gzread
        inflate=spring_zlib_inflate
        inflateEnd=spring_zlib_inflateEnd
        inflateInit2_=spring_zlib_inflateInit2_
        uncompress=spring_zlib_uncompress
)
target_include_directories(
    spring_cloudflare_zlib
    PUBLIC scripts
    PRIVATE ${CMAKE_SOURCE_DIR}/src/common
)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(
        spring_cloudflare_zlib
        PRIVATE -fno-lto -fno-strict-aliasing
    )
endif()
if(
    WIN32
    AND CMAKE_C_COMPILER_ID STREQUAL "Clang"
    AND (
        MSVC
        OR CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
        OR CMAKE_C_SIMULATE_ID STREQUAL "MSVC"
    )
)
    target_compile_options(spring_cloudflare_zlib PRIVATE -Wno-unused-variable)
endif()

# Use full optimization for Windows zlib builds.
if(WIN32)
    set(needs_zlib_optimization FALSE)
    set(use_msvc_flag_syntax FALSE)

    # Determine if we should use MSVC or GCC-style optimization syntax.
    # Only use MSVC syntax for actual MSVC or clang-cl.exe
    if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
        set(use_msvc_flag_syntax TRUE)
        set(needs_zlib_optimization TRUE)
        set(compiler_label "MSVC")
    elseif(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        # Check if the compiler executable is clang-cl (not just any Clang)
        get_filename_component(compiler_name "${CMAKE_C_COMPILER}" NAME_WE)
        if(compiler_name STREQUAL "clang-cl")
            set(use_msvc_flag_syntax TRUE)
            set(needs_zlib_optimization TRUE)
            set(compiler_label "ClangCL")
        else()
            # Regular Clang on Windows (not ClangCL)
            set(needs_zlib_optimization TRUE)
            set(compiler_label "Windows Clang")
        endif()
    endif()

    if(needs_zlib_optimization)
        if(use_msvc_flag_syntax)
            target_compile_options(spring_cloudflare_zlib PRIVATE /O2)
            # cl rejects the default Debug /RTC1 together with /O2.
            string(
                REGEX REPLACE "[/-](RTC[1csu]+|Od|Ob0)"
                ""
                CMAKE_C_FLAGS_DEBUG
                "${CMAKE_C_FLAGS_DEBUG}"
            )
            message(NOTICE "Using /O2 for zlib on Windows (${compiler_label})")
        else()
            target_compile_options(spring_cloudflare_zlib PRIVATE -O2)
            message(NOTICE "Using -O2 for zlib on Windows (${compiler_label})")
        endif()
    endif()
endif()

set_target_properties(
    spring_cloudflare_zlib
    PROPERTIES POSITION_INDEPENDENT_CODE ON
)

# The gzip trailer CRC uses libdeflate_crc32 (libdeflate is added first).
target_link_libraries(
    spring_cloudflare_zlib
    PRIVATE libdeflate::libdeflate_static spring_memory_budget
)

# MSVC ARM64 defines __aarch64__ (since VS 2019), which activates ARM64-specific
# CRC code in zlib.c that uses <arm_acle.h> intrinsics. Undefine __aarch64__
# to retain the generic C fallback for this toolchain.
if(
    CMAKE_C_COMPILER_ID STREQUAL "MSVC"
    AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$"
)
    target_compile_options(spring_cloudflare_zlib PRIVATE /U__aarch64__)
    message(
        NOTICE
        "Disabling __aarch64__ in cloudflare_zlib for MSVC ARM64 to avoid access violations"
    )
endif()

add_library(ZLIB::ZLIB ALIAS spring_cloudflare_zlib)
