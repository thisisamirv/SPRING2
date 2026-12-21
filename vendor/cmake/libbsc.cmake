cmake_minimum_required(VERSION 3.15)
project(libbsc C CXX)
add_library(libbsc STATIC scripts/libbsc.cpp scripts/libsais.c)
target_include_directories(
    libbsc
    PUBLIC scripts ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
)
set_target_properties(libbsc PROPERTIES POSITION_INDEPENDENT_CODE ON)
set(SPRING_LIBBSC_FLAG_TEXT "${CMAKE_C_FLAGS} ${CMAKE_CXX_FLAGS}")
foreach(
    flag_var
    CMAKE_C_FLAGS_DEBUG
    CMAKE_C_FLAGS_RELEASE
    CMAKE_C_FLAGS_RELWITHDEBINFO
    CMAKE_C_FLAGS_MINSIZEREL
    CMAKE_CXX_FLAGS_DEBUG
    CMAKE_CXX_FLAGS_RELEASE
    CMAKE_CXX_FLAGS_RELWITHDEBINFO
    CMAKE_CXX_FLAGS_MINSIZEREL
)
    if(DEFINED ${flag_var})
        string(APPEND SPRING_LIBBSC_FLAG_TEXT " ${${flag_var}}")
    endif()
endforeach()

if(SPRING_LIBBSC_FLAG_TEXT MATCHES "(^|[ 	])(-|/)fsanitize=")
    target_compile_definitions(libbsc PRIVATE LIBBSC_NO_UNALIGNED_ACCESS)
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
    target_compile_options(libbsc PRIVATE -Wno-unused-variable)
endif()

# Detect ClangCL (Clang with MSVC frontend, clang-cl.exe)
set(SPRING_LIBBSC_IS_CLANGCL FALSE)
if(WIN32 AND CMAKE_C_COMPILER_ID STREQUAL "Clang")
    get_filename_component(_libbsc_compiler_name "${CMAKE_C_COMPILER}" NAME_WE)
    if(_libbsc_compiler_name STREQUAL "clang-cl")
        set(SPRING_LIBBSC_IS_CLANGCL TRUE)
    endif()
endif()

# Workaround for MSVC ARM64 internal compiler error in libsais.c.
# Retain optimization at /O1 while avoiding the compiler's /O2 failure.
if(MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$")
    target_compile_options(libbsc PRIVATE /O1)
endif()

# Workaround for MSVC-frontend miscompilation of libbsc on Windows x64.
# ClangCL and MSVC with /O2 can miscompile libsais/BSC paths: ClangCL often
# access-violates; MSVC x64 fails decompress with "libbsc decompression failed
# for in-memory data" on round-trips that pass under MinGW. Use /O1 instead of
# disabling optimization for the whole library.
if(
    WIN32
    AND (SPRING_LIBBSC_IS_CLANGCL OR CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$"
)
    target_compile_options(libbsc PRIVATE /O1)
    message(
        NOTICE
        "Using /O1 for libbsc on Windows MSVC-frontend x64 to avoid miscompilation"
    )
endif()
