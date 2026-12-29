// Declares disk-capacity planning and non-blocking space warnings.

#ifndef SPRING_COMPRESSION_STORAGE_DISK_SPACE_H_
#define SPRING_COMPRESSION_STORAGE_DISK_SPACE_H_

#include "app/command_api.h"
#include "compression/workflow/storage/compression_storage_types.h"
#include <filesystem>
#include <string>

namespace spring {

void initialize_compression_disk_space_estimates(
    compression_storage_plan &plan, const string_list &input_paths,
    const grouped_compression_inputs *grouped);
void evaluate_compression_disk_space(
    const compression_storage_plan &plan,
    const std::filesystem::path &output_archive_path,
    const std::string &temp_dir,
    const compression_stage *candidate_disk_stage = nullptr);

} // namespace spring

#endif // SPRING_COMPRESSION_STORAGE_DISK_SPACE_H_
