# Included from the top-level CMakeLists.txt.

option(SPRING_BUILD_FUZZERS "Build Clang libFuzzer parser targets" OFF)
if(NOT SPRING_BUILD_FUZZERS)
    return()
endif()

if(
    NOT CMAKE_SYSTEM_NAME STREQUAL "Linux"
    OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
    OR SPRING_MSVC_FRONTEND
)
    message(FATAL_ERROR "SPRING_BUILD_FUZZERS requires Clang on Linux")
endif()

function(spring_add_parser_fuzzer target_name)
    add_executable(${target_name} ${ARGN})
    target_include_directories(
        ${target_name}
        PRIVATE ${spring_app_include_dirs}
    )
    spring_apply_common_target_settings(${target_name})
    target_compile_options(
        ${target_name}
        PRIVATE
            -fsanitize=fuzzer-no-link,address,undefined
            -fno-omit-frame-pointer
    )
    target_link_options(
        ${target_name}
        PRIVATE -fsanitize=fuzzer,address,undefined
    )
    spring_link_project_libraries(${target_name} PRIVATE)
endfunction()

spring_add_parser_fuzzer(
    fuzz-fastq
    tests/fuzz/fastq_fuzz.cpp
    ${source_dir}/common/bgzf.cpp
    ${source_dir}/common/io_utils.cpp
    ${source_dir}/common/parse_utils.cpp
    ${source_dir}/common/progress.cpp
    ${source_dir}/common/thread_pool.cpp
)
spring_add_parser_fuzzer(
    fuzz-tar
    tests/fuzz/tar_fuzz.cpp
    ${source_dir}/common/tar_utils.cpp
)
