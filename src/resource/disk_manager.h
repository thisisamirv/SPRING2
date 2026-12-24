// Declares guarded writes to Spring-managed disk workspaces.

#ifndef SPRING_DISK_MANAGER_H_
#define SPRING_DISK_MANAGER_H_

#include <cstddef>
#include <filesystem>
#include <ostream>
#include <string>
#include <string_view>

namespace spring {

// Checks live free space and reserves the filesystem safety margin before
// writing. Throws if the write would consume that margin.
void write_disk_bytes(std::ostream &output,
                      const std::filesystem::path &output_path,
                      std::string_view bytes);

class BufferedDiskWriter {
public:
  BufferedDiskWriter(std::ostream &output, std::filesystem::path output_path);
  void write(std::string_view bytes);
  void flush();

private:
  static constexpr std::size_t kBufferSize = 1U << 16U;
  std::ostream &output_;
  std::filesystem::path output_path_;
  std::string buffer_;
};

} // namespace spring

#endif // SPRING_DISK_MANAGER_H_
