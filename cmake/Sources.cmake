# Included from the top-level CMakeLists.txt.

# =============================================================================
# Reference data generation and source lists
# =============================================================================

# Reference embedding and shared source lists.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/generated)
set(REFERENCE_GENERATED ${CMAKE_BINARY_DIR}/generated/reference_data.cpp)

add_custom_command(
    OUTPUT ${REFERENCE_GENERATED}
    COMMAND
        ${Python3_EXECUTABLE}
        ${CMAKE_SOURCE_DIR}/tools/codegen/embed_reference.py
        ${CMAKE_SOURCE_DIR}/data/assay-reference/ref_hg38_gencode49.fa
        ${REFERENCE_GENERATED}
    DEPENDS
        ${CMAKE_SOURCE_DIR}/tools/codegen/embed_reference.py
        ${CMAKE_SOURCE_DIR}/data/assay-reference/ref_hg38_gencode49.fa
    COMMENT "Embedding reference data into binary"
)

set(core_source_files
    # Common
    ${source_dir}/common/io_utils.cpp
    ${source_dir}/common/params.cpp
    ${source_dir}/common/parse_utils.cpp
    ${source_dir}/common/progress.cpp
    # Assays
    ${source_dir}/assays/assay_atac.cpp
    ${source_dir}/assays/assay_detector.cpp
    ${source_dir}/assays/assay_bisulfite.cpp
    ${source_dir}/assays/assay_rna.cpp
    ${source_dir}/assays/rna_tail_sparse.cpp
    ${source_dir}/assays/rna_segment_dictionary.cpp
    ${source_dir}/assays/rna_stream_codecs.cpp
    ${source_dir}/assays/rna_split_reference.cpp
    ${source_dir}/assays/assay_sc_atac.cpp
    ${source_dir}/assays/assay_sc_bisulfite.cpp
    ${source_dir}/assays/assay_sc_rna.cpp
    # Preprocess / reorder / encode
    ${source_dir}/preprocess/preprocess_artifacts.cpp
    ${source_dir}/preprocess/input_preparation.cpp
    ${source_dir}/encode/encoder.cpp
    ${source_dir}/encode/compression_dispatch_encoder.cpp
    ${source_dir}/reorder/compression_dispatch_reorder.cpp
    ${source_dir}/reorder/paired_end_mate_ordering.cpp
    ${source_dir}/reorder/quality_id_reordering.cpp
    ${source_dir}/reorder/stream_reordering.cpp
    # Decompression engine
    ${source_dir}/decompression/archive_stream_reader.cpp
    ${source_dir}/decompression/archive_record_reconstruction.cpp
    ${source_dir}/decompression/decompress_archive_io.cpp
    # Domain workflows and application support
    ${source_dir}/archive/inspection/archive_preview.cpp
    ${source_dir}/archive/inspection/archive_audit.cpp
    ${source_dir}/compression/workflow/compression_dispatch.cpp
    ${source_dir}/compression/workflow/storage/compression_storage_estimator.cpp
    ${source_dir}/compression/workflow/storage/compression_storage_plan.cpp
    ${source_dir}/compression/workflow/storage/compression_storage_disk_space.cpp
    ${source_dir}/compression/workflow/compression_workflow.cpp
    ${source_dir}/compression/workflow/compression_archive_staging.cpp
    ${source_dir}/compression/workflow/grouped_lanes/grouped_lane_order.cpp
    ${source_dir}/decompression/workflow/decompression_workflow.cpp
    ${source_dir}/decompression/workflow/archive_decompression_plan.cpp
    ${source_dir}/decompression/workflow/grouped_lane_recovery.cpp
    ${source_dir}/app/command_support.cpp
    ${source_dir}/app/compression_io.cpp
    ${source_dir}/app/decompression_io.cpp
    # Generated
    ${REFERENCE_GENERATED}
)

# Archive, compression, concurrency, and resource management
list(
    APPEND core_source_files
    ${source_dir}/archive/archive_integrity.cpp
    ${source_dir}/archive/fs_utils.cpp
    ${source_dir}/archive/sha256.cpp
    ${source_dir}/archive/tar_utils.cpp
    ${source_dir}/archive/inspection/archive_audit_report.cpp
    ${source_dir}/compression/bgzf.cpp
    ${source_dir}/compression/bitset_dictionary.cpp
    ${source_dir}/compression/dna_utils.cpp
    ${source_dir}/compression/legacy_id_codec.cpp
    ${source_dir}/compression/text_format.cpp
    ${source_dir}/concurrency/interrupt.cpp
    ${source_dir}/concurrency/interrupt_watchdog.cpp
    ${source_dir}/concurrency/thread_pool.cpp
    ${source_dir}/resource/disk_budget.cpp
    ${source_dir}/resource/disk_manager.cpp
    ${source_dir}/resource/memory_manager.cpp
)

set(spring_src_include_dirs
    ${source_dir}
    ${source_dir}/app
    ${source_dir}/assays
    ${source_dir}/archive
    ${source_dir}/archive/inspection
    ${source_dir}/common
    ${source_dir}/compression
    ${source_dir}/compression/workflow
    ${source_dir}/compression/workflow/storage
    ${source_dir}/compression/workflow/grouped_lanes
    ${source_dir}/concurrency
    ${source_dir}/decompression
    ${source_dir}/decompression/workflow
    ${source_dir}/encode
    ${source_dir}/preprocess
    ${source_dir}/reorder
    ${source_dir}/resource
)

set(spring_app_include_dirs ${include_dir} ${spring_src_include_dirs})
set(spring_test_include_dirs
    ${include_dir}
    ${vendor_dir}/scripts
    ${CMAKE_SOURCE_DIR}/tests/support
    ${spring_src_include_dirs}
)
