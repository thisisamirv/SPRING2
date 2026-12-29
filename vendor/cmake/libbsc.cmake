cmake_minimum_required(VERSION 3.31)
project(libbsc C CXX)
add_library(libbsc STATIC scripts/libbsc.cpp scripts/libsais.c)
target_include_directories(
    libbsc
    PUBLIC scripts ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
)
target_link_libraries(libbsc PRIVATE spring_memory_budget)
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

# Use full optimization for MSVC-frontend builds on Windows.
if(
    WIN32
    AND (SPRING_LIBBSC_IS_CLANGCL OR CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
)
    target_compile_options(libbsc PRIVATE /O2)
    # /O2 applies in every configuration, so drop the Debug flags it conflicts
    # with (cl rejects /RTC1 together with /O2).
    foreach(flag_var CMAKE_C_FLAGS_DEBUG CMAKE_CXX_FLAGS_DEBUG)
        string(
            REGEX REPLACE "[/-](RTC[1csu]+|Od|Ob0)"
            ""
            ${flag_var}
            "${${flag_var}}"
        )
    endforeach()
    message(NOTICE "Using /O2 for libbsc on Windows MSVC-frontend builds")
endif()
