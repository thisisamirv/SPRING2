// Implements filesystem and tar-archive helpers used for archive assembly,
// extraction, and in-memory member loading.

#include "fs_utils.h"
#include "io_utils.h"
#include "progress.h"
#include "spring_tar.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#else
#include <sys/sysinfo.h>
#include <unistd.h>
#endif

namespace spring {

namespace {

void validate_archive_entry_name(const std::string &entry_name) {
  if (entry_name.empty()) {
    throw std::runtime_error("Archive contains an entry with an empty path.");
  }

  const std::filesystem::path entry_path(entry_name);
  if (entry_path.is_absolute() || entry_path.has_root_name() ||
      entry_path.has_root_directory()) {
    throw std::runtime_error("Archive entry path must be relative: " +
                             entry_path.generic_string());
  }

  for (const auto &part : entry_path) {
    if (part == "..") {
      throw std::runtime_error("Archive entry path escapes root: " +
                               entry_path.generic_string());
    }
  }
}

std::string create_tar_archive_from_sources_impl(
    const std::vector<tar_archive_source> &sources, const bool to_memory,
    const std::string *archive_path) {
  uint64_t archived_file_count = 0;
  uint64_t archived_total_bytes = 0;
  std::string archive_bytes;

  auto write_all = [&](tar::Writer &writer) {
    for (const tar_archive_source &source : sources) {
      validate_archive_entry_name(source.archive_path);
      if (source.from_memory) {
        writer.add_file_bytes(source.archive_path, source.contents);
        archived_file_count++;
        archived_total_bytes += static_cast<uint64_t>(source.contents.size());
        continue;
      }
      writer.add_file_path(source.archive_path, source.disk_path);
      archived_file_count++;
      std::error_code file_ec;
      const uint64_t file_size =
          std::filesystem::file_size(source.disk_path, file_ec);
      if (file_ec) {
        throw std::runtime_error("Failed to stat archive input '" +
                                 source.disk_path + "': " + file_ec.message());
      }
      archived_total_bytes += file_size;
    }
    writer.finish();
  };

  if (to_memory) {
    for (const tar_archive_source &source : sources) {
      if (source.from_memory) {
        archived_total_bytes += static_cast<uint64_t>(source.contents.size());
        continue;
      }
      std::error_code file_ec;
      const uint64_t file_size =
          std::filesystem::file_size(source.disk_path, file_ec);
      if (file_ec) {
        throw std::runtime_error("Failed to stat archive input '" +
                                 source.disk_path + "': " + file_ec.message());
      }
      archived_total_bytes += file_size;
    }
    archive_bytes.reserve(static_cast<size_t>(archived_total_bytes));
    archived_total_bytes = 0;
    tar::Writer writer(&archive_bytes);
    write_all(writer);
  } else {
    tar::Writer writer{tar::FromFile{*archive_path}};
    write_all(writer);
  }

  SPRING_LOG_DEBUG(
      std::string(to_memory ? "create_tar_archive_from_sources_bytes"
                            : "create_tar_archive_from_sources") +
      " complete: files=" + std::to_string(archived_file_count) +
      ", total_input_bytes=" + std::to_string(archived_total_bytes));

  if (!to_memory) {
    return {};
  }
  return archive_bytes;
}

bool path_is_within_directory(const std::filesystem::path &root,
                              const std::filesystem::path &candidate) {
  auto root_it = root.begin();
  auto candidate_it = candidate.begin();
  while (root_it != root.end() && candidate_it != candidate.end()) {
    if (*root_it != *candidate_it) {
      return false;
    }
    ++root_it;
    ++candidate_it;
  }
  return root_it == root.end();
}

std::filesystem::path
validated_archive_entry_destination(const std::filesystem::path &target_root,
                                    const char *entry_name) {
  if (entry_name == nullptr || entry_name[0] == '\0') {
    throw std::runtime_error("Archive contains an entry with an empty path.");
  }

  const std::filesystem::path entry_path(entry_name);
  if (entry_path.is_absolute() || entry_path.has_root_name() ||
      entry_path.has_root_directory()) {
    throw std::runtime_error("Archive contains an absolute extraction path: " +
                             entry_path.generic_string());
  }

  const std::filesystem::path destination =
      (target_root / entry_path).lexically_normal();
  if (!path_is_within_directory(target_root, destination)) {
    throw std::runtime_error(
        "Archive entry escapes the extraction directory: " +
        entry_path.generic_string());
  }

  return destination;
}

std::string normalize_archive_entry_name(std::string entry_name) {
  while (entry_name.starts_with("./")) {
    entry_name.erase(0, 2);
  }
  return entry_name;
}

void reject_compressed_outer_tar(std::string_view probe) {
  if (probe.size() >= 2 && static_cast<unsigned char>(probe[0]) == 0x1f &&
      static_cast<unsigned char>(probe[1]) == 0x8b) {
    throw std::runtime_error(
        "Gzip-wrapped tar archives are not supported; expected plain ustar.");
  }
  if (probe.size() >= 4 && static_cast<unsigned char>(probe[0]) == 0x28 &&
      static_cast<unsigned char>(probe[1]) == 0xb5 &&
      static_cast<unsigned char>(probe[2]) == 0x2f &&
      static_cast<unsigned char>(probe[3]) == 0xfd) {
    throw std::runtime_error(
        "Zstd-wrapped tar archives are not supported; expected plain ustar.");
  }
  // xz: FD 37 7A 58 5A 00
  if (probe.size() >= 6 && static_cast<unsigned char>(probe[0]) == 0xfd &&
      static_cast<unsigned char>(probe[1]) == 0x37 &&
      static_cast<unsigned char>(probe[2]) == 0x7a &&
      static_cast<unsigned char>(probe[3]) == 0x58 &&
      static_cast<unsigned char>(probe[4]) == 0x5a &&
      static_cast<unsigned char>(probe[5]) == 0x00) {
    throw std::runtime_error(
        "XZ-wrapped tar archives are not supported; expected plain ustar.");
  }
}

std::unordered_map<std::string, std::string>
read_files_from_tar_reader(tar::Reader &reader,
                           const std::vector<std::string> *target_filenames) {
  std::unordered_map<std::string, std::string> results;
  std::unordered_set<std::string> targets;
  const bool read_all = target_filenames == nullptr;

  if (!read_all) {
    targets.insert(target_filenames->begin(), target_filenames->end());
    results.reserve(targets.size());
  }

  tar::Entry entry;
  while (reader.next(entry)) {
    const std::string entry_name = normalize_archive_entry_name(entry.path);
    if (entry_name.empty() || entry.type == tar::EntryType::Directory) {
      reader.skip_payload();
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error(
          "Archive contains unsupported entry type (only regular files and "
          "directories are allowed): " +
          entry_name);
    }
    validate_archive_entry_name(entry_name);
    if (!read_all && !targets.contains(entry_name)) {
      reader.skip_payload();
      continue;
    }
    results.emplace(entry_name, reader.read_payload());
    if (!read_all && results.size() == targets.size()) {
      break;
    }
  }
  return results;
}

} // namespace

std::string shell_quote(const std::string &value) {
#ifdef _WIN32
  std::string quoted = "\"";
  for (const char character : value) {
    if (character == '"') {
      quoted += "\\\"";
    } else {
      quoted += character;
    }
  }
  quoted += '"';
  return quoted;
#else
  std::string quoted = "'";
  for (const char character : value) {
    if (character == '\'') {
      quoted += "'\"'\"'";
    } else {
      quoted += character;
    }
  }
  quoted += "'";
  return quoted;
#endif
}

std::string shell_path(const std::string &value) {
  return std::filesystem::path(value).generic_string();
}

uint64_t detect_available_memory_bytes() noexcept {
#ifdef _WIN32
  MEMORYSTATUSEX memory_status{};
  memory_status.dwLength = sizeof(memory_status);
  if (GlobalMemoryStatusEx(&memory_status)) {
    return static_cast<uint64_t>(memory_status.ullAvailPhys);
  }
  return 0;
#elif defined(__linux__)
  std::ifstream meminfo("/proc/meminfo");
  if (meminfo.is_open()) {
    std::string label;
    uint64_t value_kib = 0;
    std::string unit;
    while (meminfo >> label >> value_kib >> unit) {
      if (label == "MemAvailable:") {
        return value_kib * 1024ULL;
      }
    }
  }

  struct sysinfo info{};
  if (sysinfo(&info) == 0) {
    return static_cast<uint64_t>(info.freeram) *
           static_cast<uint64_t>(info.mem_unit);
  }
  return 0;
#elif defined(__APPLE__)
  mach_port_t host_port = mach_host_self();
  vm_size_t page_size = 0;
  if (host_page_size(host_port, &page_size) != KERN_SUCCESS) {
    return 0;
  }

  vm_statistics64_data_t vm_stats{};
  mach_msg_type_number_t host_size = HOST_VM_INFO64_COUNT;
  if (host_statistics64(host_port, HOST_VM_INFO64,
                        reinterpret_cast<host_info64_t>(&vm_stats),
                        &host_size) != KERN_SUCCESS) {
    return 0;
  }

  const uint64_t available_pages =
      static_cast<uint64_t>(vm_stats.free_count) +
      static_cast<uint64_t>(vm_stats.inactive_count);
  return available_pages * static_cast<uint64_t>(page_size);
#else
  const long available_pages = sysconf(_SC_AVPHYS_PAGES);
  const long page_size = sysconf(_SC_PAGESIZE);
  if (available_pages > 0 && page_size > 0) {
    return static_cast<uint64_t>(available_pages) *
           static_cast<uint64_t>(page_size);
  }
  return 0;
#endif
}

bool path_has_gzip_suffix(const std::string &path) {
  if (path.size() < 3) {
    return false;
  }
  const unsigned char dot = static_cast<unsigned char>(path[path.size() - 3]);
  const unsigned char g = static_cast<unsigned char>(path[path.size() - 2]);
  const unsigned char z = static_cast<unsigned char>(path[path.size() - 1]);
  return dot == '.' && std::tolower(g) == 'g' && std::tolower(z) == 'z';
}

uint64_t estimate_input_file_size_bytes(const std::string &input_path) {
  std::error_code file_ec;
  const uint64_t disk_size = std::filesystem::file_size(input_path, file_ec);
  if (file_ec) {
    throw std::runtime_error("Failed to stat input file '" + input_path +
                             "': " + file_ec.message());
  }

  if (!path_has_gzip_suffix(input_path)) {
    return disk_size;
  }

  bool is_gzipped = false;
  uint8_t flg = 0;
  uint32_t mtime = 0;
  uint8_t xfl = 0;
  uint8_t os = 0;
  std::string name;
  bool is_bgzf = false;
  uint16_t bgzf_block_size = 0;
  uint64_t uncompressed_size = 0;
  uint64_t compressed_size = 0;
  uint32_t member_count = 0;
  extract_gzip_detailed_info(input_path, is_gzipped, flg, mtime, xfl, os, name,
                             is_bgzf, bgzf_block_size, uncompressed_size,
                             compressed_size, member_count);

  if (is_gzipped) {
    return uncompressed_size;
  }

  return disk_size;
}

uint64_t
estimate_total_input_size_bytes(const std::vector<std::string> &input_paths) {
  uint64_t total_size = 0;
  for (const std::string &input_path : input_paths) {
    total_size += estimate_input_file_size_bytes(input_path);
  }
  return total_size;
}

std::string resolve_archive_entry_disk_path(const std::string &root_dir,
                                            const std::string &entry_name) {
  const std::filesystem::path root_path(root_dir);
  std::error_code create_ec;
  std::filesystem::create_directories(root_path, create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create archive work directory '" +
                             root_dir + "': " + create_ec.message());
  }

  const std::filesystem::path canonical_root =
      std::filesystem::weakly_canonical(root_path);
  return validated_archive_entry_destination(canonical_root, entry_name.c_str())
      .string();
}

void write_archive_member_file(const std::string &root_dir,
                               const std::string &entry_name,
                               const std::string &contents) {
  const std::filesystem::path output_path =
      resolve_archive_entry_disk_path(root_dir, entry_name);
  std::error_code create_ec;
  std::filesystem::create_directories(output_path.parent_path(), create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create archive member directory for '" +
                             output_path.string() +
                             "': " + create_ec.message());
  }

  std::ofstream output(output_path, std::ios::binary | std::ios::trunc);
  if (!output.is_open()) {
    throw std::runtime_error("Failed to open archive work file '" +
                             output_path.string() + "'.");
  }

  if (!contents.empty()) {
    output.write(contents.data(),
                 static_cast<std::streamsize>(contents.size()));
    if (!output) {
      throw std::runtime_error("Failed to write archive work file '" +
                               output_path.string() + "'.");
    }
  }
}

void create_tar_archive_from_sources(
    const std::string &archive_path,
    const std::vector<tar_archive_source> &sources) {
  create_tar_archive_from_sources_impl(sources, false, &archive_path);
}

std::string create_tar_archive_from_sources_bytes(
    const std::vector<tar_archive_source> &sources) {
  return create_tar_archive_from_sources_impl(sources, true, nullptr);
}

void extract_tar_archive(const std::string &archive_path,
                         const std::string &target_dir) {
  SPRING_LOG_DEBUG("extract_tar_archive start: archive_path=" + archive_path +
                   ", target_dir=" + target_dir);

  {
    std::ifstream probe_in(archive_path, std::ios::binary);
    char magic[6]{};
    probe_in.read(magic, 6);
    reject_compressed_outer_tar(std::string_view(
        magic,
        static_cast<size_t>(std::max<std::streamsize>(0, probe_in.gcount()))));
  }

  std::filesystem::create_directories(target_dir);
  const std::filesystem::path target_root =
      std::filesystem::weakly_canonical(std::filesystem::path(target_dir));

  tar::Reader reader{tar::FromFile{archive_path}};
  tar::Entry entry;
  uint64_t extracted_entry_count = 0;
  uint64_t extracted_data_bytes = 0;

  while (reader.next(entry)) {
    const std::string entry_name = normalize_archive_entry_name(entry.path);
    const std::filesystem::path dest_path =
        validated_archive_entry_destination(target_root, entry_name.c_str());

    if (entry.type == tar::EntryType::Directory) {
      std::filesystem::create_directories(dest_path);
      reader.skip_payload();
      extracted_entry_count++;
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error(
          "Archive contains unsupported entry type (only regular files and "
          "directories are allowed): " +
          entry_name);
    }

    std::filesystem::create_directories(dest_path.parent_path());
    const std::string payload = reader.read_payload();
    std::ofstream out(dest_path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
      throw std::runtime_error("Failed to open extraction target '" +
                               dest_path.string() + "'.");
    }
    if (!payload.empty()) {
      out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
      if (!out) {
        throw std::runtime_error("Failed writing extraction target '" +
                                 dest_path.string() + "'.");
      }
    }
    extracted_entry_count++;
    extracted_data_bytes += static_cast<uint64_t>(payload.size());
  }

  SPRING_LOG_DEBUG("extract_tar_archive complete: entries=" +
                   std::to_string(extracted_entry_count) +
                   ", extracted_bytes=" + std::to_string(extracted_data_bytes));
}

std::unordered_map<std::string, std::string>
read_files_from_tar_bytes(const std::string &archive_contents,
                          const std::vector<std::string> &target_filenames) {
  reject_compressed_outer_tar(archive_contents);
  tar::Reader reader{tar::FromMemory{archive_contents}};
  return read_files_from_tar_reader(reader, &target_filenames);
}

std::unordered_map<std::string, std::string>
read_files_from_tar_memory(const std::string &archive_path,
                           const std::vector<std::string> &target_filenames) {
  std::ifstream archive_input(archive_path, std::ios::binary);
  if (!archive_input.is_open()) {
    throw std::runtime_error("Failed to open archive: " + archive_path);
  }

  std::ostringstream contents;
  contents << archive_input.rdbuf();
  if (!archive_input.good() && !archive_input.eof()) {
    throw std::runtime_error("Failed to read archive: " + archive_path);
  }

  return read_files_from_tar_bytes(contents.str(), target_filenames);
}

std::unordered_map<std::string, std::string>
read_all_files_from_tar_bytes(const std::string &archive_contents) {
  reject_compressed_outer_tar(archive_contents);
  tar::Reader reader{tar::FromMemory{archive_contents}};
  return read_files_from_tar_reader(reader, nullptr);
}

std::unordered_map<std::string, std::string>
read_all_files_from_tar_memory(const std::string &archive_path) {
  std::ifstream archive_input(archive_path, std::ios::binary);
  if (!archive_input.is_open()) {
    throw std::runtime_error("Failed to open archive: " + archive_path);
  }

  std::ostringstream contents;
  contents << archive_input.rdbuf();
  if (!archive_input.good() && !archive_input.eof()) {
    throw std::runtime_error("Failed to read archive: " + archive_path);
  }

  return read_all_files_from_tar_bytes(contents.str());
}

std::unordered_map<std::string, std::string> read_files_from_nested_tars(
    const std::string &archive_path,
    const std::vector<std::string> &outer_direct_targets,
    const std::unordered_map<std::string, std::vector<std::string>>
        &nested_targets) {
  {
    std::ifstream probe_in(archive_path, std::ios::binary);
    char magic[6]{};
    probe_in.read(magic, 6);
    reject_compressed_outer_tar(std::string_view(
        magic,
        static_cast<size_t>(std::max<std::streamsize>(0, probe_in.gcount()))));
  }

  std::unordered_map<std::string, std::string> results;
  const std::unordered_set<std::string> direct_set(outer_direct_targets.begin(),
                                                   outer_direct_targets.end());
  const size_t total_needed = direct_set.size() + nested_targets.size();

  tar::Reader outer{tar::FromFile{archive_path}};
  tar::Entry entry;
  size_t found = 0;

  while (outer.next(entry)) {
    const std::string entry_name = normalize_archive_entry_name(entry.path);
    if (entry_name.empty() || entry.type == tar::EntryType::Directory) {
      outer.skip_payload();
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error(
          "Archive contains unsupported entry type (only regular files and "
          "directories are allowed): " +
          entry_name);
    }
    validate_archive_entry_name(entry_name);

    if (direct_set.count(entry_name)) {
      results.emplace(entry_name, outer.read_payload());
      if (++found == total_needed)
        break;
      continue;
    }

    auto nested_it = nested_targets.find(entry_name);
    if (nested_it == nested_targets.end()) {
      outer.skip_payload();
      continue;
    }

    // Stream the outer entry into an inner tar reader without buffering the
    // whole member. Outer padding is consumed by finish_payload inside chunks.
    tar::Reader nested_reader([&](char *dst, size_t n) -> size_t {
      return outer.read_payload_chunk(dst, n);
    });
    auto inner_results =
        read_files_from_tar_reader(nested_reader, &nested_it->second);
    for (auto &[inner_name, inner_content] : inner_results) {
      results.emplace(entry_name + "/" + inner_name, std::move(inner_content));
    }
    // Inner reader may stop before outer entry EOF; drain remainder + padding.
    outer.skip_payload();

    if (++found == total_needed)
      break;
  }

  return results;
}

} // namespace spring
