#include "app/command_internal.h"
#include "common/sra_accessions.h"
#include "fs_utils.h"
#include "params.h"
#include "parse_utils.h"
#include "progress.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <ios>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {
void print_compressed_stream_sizes(
    const std::unordered_map<std::string, std::string> &archive_members) {
  uint64_t size_read = 0;
  uint64_t size_quality = 0;
  uint64_t size_id = 0;
  for (const auto &[name, contents] : archive_members) {
    if (name == "cp.bin" || name == kSraAccessionsMember) {
      continue;
    }
    if (name.starts_with("quality") || name.starts_with("qv")) {
      size_quality += contents.size();
    } else if (name.starts_with("id")) {
      size_id += contents.size();
    } else {
      size_read += contents.size();
    }
  }

  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Compressed read bytes: " + format_uint_with_commas(size_read));
  });
  if (size_quality != 0) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Compressed quality bytes: " +
              format_uint_with_commas(size_quality));
    });
  }
  if (size_id != 0) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Compressed ID bytes: " + format_uint_with_commas(size_id));
    });
  }
}

void print_compressed_stream_sizes_from_disk(
    const std::unordered_map<std::string, std::string> &archive_member_paths) {
  uint64_t size_read = 0;
  uint64_t size_quality = 0;
  uint64_t size_id = 0;
  for (const auto &[name, disk_path] : archive_member_paths) {
    if (name == "cp.bin" || name == kSraAccessionsMember) {
      continue;
    }

    std::error_code file_ec;
    const uint64_t member_size = std::filesystem::file_size(disk_path, file_ec);
    if (file_ec) {
      throw std::runtime_error("Failed to stat staged archive member '" +
                               disk_path + "': " + file_ec.message());
    }

    if (name.starts_with("quality") || name.starts_with("qv")) {
      size_quality += member_size;
    } else if (name.starts_with("id")) {
      size_id += member_size;
    } else {
      size_read += member_size;
    }
  }

  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Compressed read bytes: " + format_uint_with_commas(size_read));
  });
  if (size_quality != 0) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Compressed quality bytes: " +
              format_uint_with_commas(size_quality));
    });
  }
  if (size_id != 0) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Compressed ID bytes: " + format_uint_with_commas(size_id));
    });
  }
}

void merge_archive_members(
    std::unordered_map<std::string, std::string> &archive_members,
    std::unordered_map<std::string, std::string> new_members) {
  std::ranges::for_each(new_members, [&](auto &entry) {
    archive_members.insert_or_assign(entry.first, std::move(entry.second));
  });
}

auto serialize_compression_params(const compression_params &cp) -> std::string {
  std::ostringstream output(std::ios::binary);
  write_compression_params(output, cp);
  return output.str();
}

auto build_archive_sources(
    const std::unordered_map<std::string, std::string> &archive_members)
    -> std::vector<tar_archive_source> {
  std::vector<tar_archive_source> sources;
  sources.reserve(archive_members.size());
  for (const auto &[archive_path, contents] : archive_members) {
    sources.push_back({
        .archive_path = archive_path,
        .disk_path = std::string(),
        .contents = contents,
        .from_memory = true,
    });
  }
  // unordered_map iteration order is not part of the C++ contract; sort so
  // tar member order is bit-stable across runs and standard libraries.
  std::ranges::sort(sources,
                    [](const tar_archive_source &left,
                       const tar_archive_source &right) -> bool {
                      return left.archive_path < right.archive_path;
                    });
  return sources;
}

auto build_archive_sources_from_disk(
    const std::unordered_map<std::string, std::string> &archive_member_paths)
    -> std::vector<tar_archive_source> {
  std::vector<tar_archive_source> sources;
  sources.reserve(archive_member_paths.size());
  for (const auto &[archive_path, disk_path] : archive_member_paths) {
    sources.push_back({
        .archive_path = archive_path,
        .disk_path = disk_path,
        .contents = std::string(),
        .from_memory = false,
    });
  }
  std::ranges::sort(sources,
                    [](const tar_archive_source &left,
                       const tar_archive_source &right) -> bool {
                      return left.archive_path < right.archive_path;
                    });
  return sources;
}

} // namespace spring
