cmake_minimum_required(VERSION 3.15)
project(libbsc C CXX)
add_library(
    libbsc
    STATIC
    adler32.cpp
    bsc.cpp
    bsc_str_array.cpp
    bwt.cpp
    coder.cpp
    libbsc.cpp
    ../libsais/libsais.c
    lzp.cpp
    platform.cpp
    preprocessing.cpp
    qlfc.cpp
    qlfc_model.cpp
)
target_include_directories(
    libbsc
    PUBLIC . .. ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
    PRIVATE ../libsais
)
set_target_properties(libbsc PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(TARGET OpenMP::OpenMP_CXX)
    target_link_libraries(libbsc PUBLIC OpenMP::OpenMP_CXX)
endif()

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

# Workaround for MSVC ARM64 internal compiler error in libsais.c
# Use /Od to avoid compiler bug (libbsc OpenMP defs are suppressed on this host)
if(MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$")
    foreach(
        flag_var
        CMAKE_C_FLAGS_RELEASE
        CMAKE_C_FLAGS_RELWITHDEBINFO
        CMAKE_C_FLAGS_MINSIZEREL
    )
        if(DEFINED ${flag_var})
            string(REPLACE "/O2" "" ${flag_var} "${${flag_var}}")
            string(REPLACE "/O1" "" ${flag_var} "${${flag_var}}")
            string(REPLACE "/Ox" "" ${flag_var} "${${flag_var}}")
            string(REPLACE "/Od" "" ${flag_var} "${${flag_var}}")
            string(REGEX REPLACE "[ 	]+" " " ${flag_var} "${${flag_var}}")
            string(STRIP "${${flag_var}}" ${flag_var})
        endif()
    endforeach()
    set_source_files_properties(
        ../libsais/libsais.c
        PROPERTIES COMPILE_OPTIONS "/Od"
    )
endif()

# Workaround for MSVC-frontend miscompilation of libbsc on Windows x64.
# ClangCL and MSVC with /O2 can miscompile libsais/BSC paths: ClangCL often
# access-violates; MSVC x64 fails decompress with "libbsc decompression failed
# for in-memory data" on round-trips that pass under MinGW/ClangCL+/Od.
# Override per-config flags in subdirectory scope (ARM64 already handled above).
if(
    WIN32
    AND (SPRING_LIBBSC_IS_CLANGCL OR CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$"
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
        "Using /Od (no optimization) for libbsc on Windows MSVC-frontend x64 to avoid miscompilation"
    )
endif()
