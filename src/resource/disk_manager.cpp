// Applies the disk budget to writes managed by Spring.

#include "resource/disk_manager.h"

#include "resource/disk_budget.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace spring {

void write_disk_bytes(std::ostream &output,
                      const std::filesystem::path &output_path,
                      const std::string_view bytes) {
  if (bytes.empty()) {
    return;
  }

  const auto reservation = reserve_disk_write(output_path, bytes.size());
  const std::size_t max_chunk =
      static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max());
  std::size_t offset = 0;
  while (offset < bytes.size()) {
    const std::size_t chunk_size = std::min(bytes.size() - offset, max_chunk);
    output.write(bytes.data() + offset,
                 static_cast<std::streamsize>(chunk_size));
    if (!output) {
      throw std::runtime_error("Failed to write disk-backed file '" +
                               output_path.string() + "'.");
    }
    offset += chunk_size;
  }
}

} // namespace spring
