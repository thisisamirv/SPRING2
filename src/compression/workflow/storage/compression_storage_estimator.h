// Declares automatic per-stage compression storage estimation.

#ifndef SPRING_COMPRESSION_STORAGE_ESTIMATOR_H_
#define SPRING_COMPRESSION_STORAGE_ESTIMATOR_H_

#include "app/command_api.h"
#include "compression/workflow/storage/compression_storage_types.h"
#include <cstdint>

namespace spring {

auto estimate_auto_compression_storage_plan(
    const string_list &input_paths, uint64_t available_memory_bytes,
    const grouped_compression_inputs *grouped) -> compression_storage_plan;
auto estimate_auto_compression_storage_plan_from_resources(
    const compression_storage_resources &resources) -> compression_storage_plan;
auto estimate_compression_archive_input_sizes(
    const string_list &input_paths, const grouped_compression_inputs *grouped)
    -> compression_archive_input_sizes;
auto recheck_auto_compression_stage_memory(compression_storage_plan &plan,
                                           compression_stage stage,
                                           uint64_t observed_input_bytes)
    -> bool;
auto estimate_archive_output_size_bytes(uint64_t input_bytes) -> uint64_t;
auto estimate_archive_output_size_bytes(uint64_t input_bytes,
                                        uint64_t gzip_compressed_input_bytes,
                                        uint64_t plain_input_bytes) -> uint64_t;
auto estimate_compression_stage_disk_bytes(compression_stage stage,
                                           uint64_t input_bytes,
                                           uint64_t archive_bytes) -> uint64_t;

} // namespace spring

#endif // SPRING_COMPRESSION_STORAGE_ESTIMATOR_H_
