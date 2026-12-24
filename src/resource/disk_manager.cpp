// Applies the disk budget to writes managed by Spring.

#include "resource/disk_manager.h"

#include "resource/disk_budget.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <ios>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace spring {

void write_disk_bytes(std::ostream &output,
                      const std::filesystem::path &output_path,
                      const std::string_view bytes) {
  if (bytes.empty()) {
    return;
  }

  const auto reservation = reserve_disk_write(output_path, bytes.size());
  const auto max_chunk =
      static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max());
  std::size_t offset = 0;
  while (offset < bytes.size()) {
    const std::size_t chunk_size = std::min(bytes.size() - offset, max_chunk);
    const std::string_view chunk = bytes.substr(offset, chunk_size);
    output.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    if (!output) {
      throw std::runtime_error("Failed to write disk-backed file '" +
                               output_path.string() + "'.");
    }
    offset += chunk_size;
  }
}

BufferedDiskWriter::BufferedDiskWriter(std::ostream &output,
                                       std::filesystem::path output_path)
    : output_(output), output_path_(std::move(output_path)) {
  buffer_.reserve(kBufferSize);
}

void BufferedDiskWriter::write(std::string_view bytes) {
  while (!bytes.empty()) {
    const std::size_t count =
        std::min(kBufferSize - buffer_.size(), bytes.size());
    buffer_.append(bytes.substr(0, count));
    bytes.remove_prefix(count);
    if (buffer_.size() == kBufferSize) {
      flush();
    }
  }
}

void BufferedDiskWriter::flush() {
  if (buffer_.empty()) {
    return;
  }
  write_disk_bytes(output_, output_path_, buffer_);
  buffer_.clear();
}

} // namespace spring
