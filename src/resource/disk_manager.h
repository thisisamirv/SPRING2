// Declares guarded writes to Spring-managed disk workspaces.

#ifndef SPRING_DISK_MANAGER_H_
#define SPRING_DISK_MANAGER_H_

#include <filesystem>
#include <ostream>
#include <string_view>

namespace spring {

// Checks live free space and reserves the filesystem safety margin before
// writing. Throws if the write would consume that margin.
void write_disk_bytes(std::ostream &output,
                      const std::filesystem::path &output_path,
                      std::string_view bytes);

} // namespace spring

#endif // SPRING_DISK_MANAGER_H_
