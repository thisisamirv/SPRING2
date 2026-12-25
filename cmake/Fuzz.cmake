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
    ${source_dir}/compression/bgzf.cpp
    ${source_dir}/common/io_utils.cpp
    ${source_dir}/common/parse_utils.cpp
    ${source_dir}/common/progress.cpp
    ${source_dir}/concurrency/interrupt.cpp
    ${source_dir}/concurrency/thread_pool.cpp
    ${source_dir}/compression/text_format.cpp
)
spring_add_parser_fuzzer(
    fuzz-tar
    tests/fuzz/tar_fuzz.cpp
    ${source_dir}/archive/tar_utils.cpp
    ${source_dir}/resource/disk_budget.cpp
    ${source_dir}/resource/disk_manager.cpp
)

# Keep the decompression path instrumented without recompiling the compression
# pipeline for each fuzzer.
add_library(
    spring_fuzz_decode
    STATIC
    ${source_dir}/archive/archive_integrity.cpp
    ${source_dir}/archive/fs_utils.cpp
    ${source_dir}/archive/sha256.cpp
    ${source_dir}/archive/tar_utils.cpp
    ${source_dir}/compression/bgzf.cpp
    ${source_dir}/compression/dna_utils.cpp
    ${source_dir}/compression/legacy_id_codec.cpp
    ${source_dir}/compression/text_format.cpp
    ${source_dir}/common/io_utils.cpp
    ${source_dir}/resource/disk_budget.cpp
    ${source_dir}/resource/disk_manager.cpp
    ${source_dir}/resource/memory_manager.cpp
    ${source_dir}/concurrency/interrupt.cpp
    ${source_dir}/common/params.cpp
    ${source_dir}/common/parse_utils.cpp
    ${source_dir}/common/progress.cpp
    ${source_dir}/concurrency/thread_pool.cpp
    ${source_dir}/assays/assay_atac.cpp
    ${source_dir}/assays/assay_rna.cpp
    ${source_dir}/assays/rna_tail_sparse.cpp
    ${source_dir}/assays/rna_segment_dictionary.cpp
    ${source_dir}/assays/rna_stream_codecs.cpp
    ${source_dir}/assays/rna_split_reference.cpp
    ${source_dir}/assays/assay_sc_atac.cpp
    ${source_dir}/assays/assay_sc_rna.cpp
    ${source_dir}/decompression/archive_record_reconstruction.cpp
    ${source_dir}/decompression/archive_stream_reader.cpp
    ${source_dir}/decompression/decompress_archive_io.cpp
    ${source_dir}/compression/workflow/storage/compression_storage_estimator.cpp
    ${source_dir}/compression/workflow/storage/compression_storage_disk_space.cpp
    ${source_dir}/app/command_support.cpp
)
target_include_directories(
    spring_fuzz_decode
    PRIVATE ${spring_app_include_dirs}
)
spring_apply_common_target_settings(spring_fuzz_decode)
target_compile_options(
    spring_fuzz_decode
    PRIVATE
        -fsanitize=fuzzer-no-link,address,undefined
        -fno-omit-frame-pointer
        -ffunction-sections
        -fdata-sections
)
spring_link_project_libraries(spring_fuzz_decode PRIVATE)

foreach(name IN ITEMS metadata blocks archive)
    spring_add_parser_fuzzer(fuzz-${name} tests/fuzz/${name}_fuzz.cpp)
    target_link_libraries(fuzz-${name} PRIVATE spring_fuzz_decode)
    target_link_options(fuzz-${name} PRIVATE -Wl,--gc-sections)
endforeach()
