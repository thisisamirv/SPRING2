// pipeline TUs enable-all remainder DNA/archive I/O / pipeline TUs Implements
// filesystem and tar-archive helpers used for archive assembly, extraction, and
// in-memory member loading.

#include "fs_utils.h"
#include "archive_index.h"
#include "archive_integrity.h"
#include "bounded_access.h"
#include "io_utils.h"
#include "progress.h"
#include "resource/disk_manager.h"
#include "tar_utils.h"
#include "test_failure_injection.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace spring {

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

  if (std::ranges::any_of(entry_path,
                          [](const auto &part) { return part == ".."; })) {
    throw std::runtime_error("Archive entry path escapes root: " +
                             entry_path.generic_string());
  }
}

auto normalize_archive_entry_name(std::string entry_name) -> std::string {
  while (entry_name.starts_with("./")) {
    entry_name.erase(0, 2);
  }
  return entry_name;
}

namespace {

auto create_tar_archive_from_sources_impl(
    const std::vector<tar_archive_source> &sources, const bool to_memory,
    const std::string *archive_path, const bool indexed) -> std::string {
  uint64_t archived_file_count = 0;
  uint64_t archived_total_bytes = 0;
  std::string archive_bytes;

  auto const write_all = [&](tar::Writer &writer) -> void {
    std::vector<tar::Entry> index_entries;
    bool wrote_manifest = false;
    for (const tar_archive_source &source : sources) {
      validate_archive_entry_name(source.archive_path);
      if (indexed && source.archive_path == kArchiveIndexName) {
        throw std::runtime_error(
            "Archive sources already contain a range index.");
      }
      if (indexed && wrote_manifest) {
        throw std::runtime_error("Archive integrity manifest must be last.");
      }
      if (indexed && source.archive_path == kIntegrityManifestName) {
        if (!source.from_memory || index_entries.empty() ||
            index_entries.front().path != "cp.bin") {
          throw std::runtime_error(
              "Indexed archive requires an integrity manifest.");
        }
        const auto index = serialize_archive_index(index_entries);
        writer.add_file_bytes(kArchiveIndexName, index);
        auto manifest = parse_integrity_manifest(source.contents);
        manifest.members.push_back({.path = std::string(kArchiveIndexName),
                                    .digest = sha256_bytes(index)});
        std::ranges::sort(manifest.members, {}, &archive_member_digest::path);
        manifest.root = compute_integrity_root(manifest.members);
        const auto manifest_contents = serialize_integrity_manifest(manifest);
        writer.add_file_bytes(kIntegrityManifestName, manifest_contents);
        archived_file_count += 2;
        archived_total_bytes += index.size() + manifest_contents.size();
        wrote_manifest = true;
        continue;
      }
      if (source.from_memory) {
        const auto offset =
            writer.add_file_bytes(source.archive_path, source.contents);
        if (indexed) {
          index_entries.push_back({.path = source.archive_path,
                                   .type = tar::EntryType::Regular,
                                   .size = source.contents.size(),
                                   .payload_offset = offset});
        }
        archived_file_count++;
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
      const auto offset =
          writer.add_file_path(source.archive_path, source.disk_path);
      archived_file_count++;
      if (indexed) {
        const uint64_t final_size =
            std::filesystem::file_size(source.disk_path, file_ec);
        if (file_ec || final_size != file_size) {
          throw std::runtime_error(
              "Archive input size changed while writing: " + source.disk_path);
        }
        index_entries.push_back({.path = source.archive_path,
                                 .type = tar::EntryType::Regular,
                                 .size = file_size,
                                 .payload_offset = offset});
      }
      archived_total_bytes += file_size;
    }
    if (indexed && !wrote_manifest) {
      throw std::runtime_error("Indexed archive is missing integrity.meta.");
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
    // Write beside the target and rename on success, so a failure part way
    // through never truncates an existing archive or leaves a partial one at
    // the final path.
    const std::string partial_path = *archive_path + ".spring2-partial";
    try {
      {
        tar::Writer writer{tar::FromFile{partial_path}};
        write_all(writer);
      }
      std::error_code rename_error;
      std::filesystem::rename(partial_path, *archive_path, rename_error);
      if (rename_error) {
        throw std::runtime_error(
            "Failed to move finished archive into place '" + *archive_path +
            "': " + rename_error.message());
      }
    } catch (...) {
      std::error_code ignored;
      std::filesystem::remove(partial_path, ignored);
      throw;
    }
  }

  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return (std::string(to_memory ? "create_tar_archive_from_sources_bytes"
                                  : "create_tar_archive_from_sources") +
            " complete: files=" + std::to_string(archived_file_count) +
            ", total_input_bytes=" + std::to_string(archived_total_bytes));
  });

  if (!to_memory) {
    return {};
  }
  return archive_bytes;
}

auto path_is_within_directory(const std::filesystem::path &root,
                              const std::filesystem::path &candidate) -> bool {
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

auto validated_archive_entry_destination(
    const std::filesystem::path &target_root, const char *entry_name)
    -> std::filesystem::path {
  if (entry_name == nullptr || std::string_view(entry_name).empty()) {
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

constexpr unsigned char kGzipId1 = 0x1F;
constexpr unsigned char kGzipId2 = 0x8B;
constexpr std::string_view kUnsupportedFrameMagic = "\x28\xb5\x2f\xfd";
constexpr unsigned char kXzMagic0 = 0xFD;
constexpr unsigned char kXzMagic1 = 0x37;
constexpr unsigned char kXzMagic2 = 0x7A;
constexpr unsigned char kXzMagic3 = 0x58;
constexpr unsigned char kXzMagic4 = 0x5A;
constexpr std::size_t kGzipMagicBytes = 2;
constexpr std::size_t kXzMagicBytes = 6;

void reject_compressed_outer_tar(std::string_view probe) {
  if (probe.size() >= kGzipMagicBytes &&
      static_cast<unsigned char>(spring::at(probe, 0)) == kGzipId1 &&
      static_cast<unsigned char>(spring::at(probe, 1)) == kGzipId2) {
    throw std::runtime_error(
        "Gzip-wrapped tar archives are not supported; expected plain ustar.");
  }
  if (probe.starts_with(kUnsupportedFrameMagic)) {
    throw std::runtime_error(
        "Compressed tar archives are not supported; expected plain ustar.");
  }
  // xz: FD 37 7A 58 5A 00
  if (probe.size() >= kXzMagicBytes &&
      static_cast<unsigned char>(spring::at(probe, 0)) == kXzMagic0 &&
      static_cast<unsigned char>(spring::at(probe, 1)) == kXzMagic1 &&
      static_cast<unsigned char>(spring::at(probe, 2)) == kXzMagic2 &&
      static_cast<unsigned char>(spring::at(probe, 3)) == kXzMagic3 &&
      static_cast<unsigned char>(spring::at(probe, 4)) == kXzMagic4 &&
      static_cast<unsigned char>(spring::at(probe, kXzMagicBytes - 1)) ==
          0x00) {
    throw std::runtime_error(
        "XZ-wrapped tar archives are not supported; expected plain ustar.");
  }
}

auto read_files_from_tar_reader(
    tar::Reader &reader, const std::vector<std::string> *target_filenames)
    -> std::unordered_map<std::string, std::string> {
  std::unordered_map<std::string, std::string> results;
  std::unordered_set<std::string> targets;
  const bool read_all = target_filenames == nullptr;
  std::vector<tar::Entry> index_entries;
  bool duplicate_member = false;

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
    if (read_all && entry_name == kArchiveIndexName &&
        entry.size > max_archive_index_size(index_entries)) {
      throw std::runtime_error("Range index is too large for archive members.");
    }
    if (read_all && entry_name != kArchiveIndexName &&
        entry_name != kIntegrityManifestName) {
      auto indexed_entry = entry;
      indexed_entry.path = entry_name;
      index_entries.push_back(std::move(indexed_entry));
    }
    if (!read_all && !targets.contains(entry_name)) {
      reader.skip_payload();
      continue;
    }
    const auto [member, inserted] =
        results.emplace(entry_name, reader.read_payload());
    static_cast<void>(member);
    duplicate_member |= !inserted;
    if (!read_all && results.size() == targets.size()) {
      break;
    }
  }
  if (read_all) {
    const auto index = results.find(std::string(kArchiveIndexName));
    if (index != results.end()) {
      if (duplicate_member) {
        throw std::runtime_error("Indexed archive has duplicate members.");
      }
      validate_archive_index(index->second, index_entries);
    }
  }
  return results;
}

} // namespace

auto path_has_gzip_suffix(const std::string &path) -> bool {
  if (path.size() < 3) {
    return false;
  }
  const auto dot = static_cast<unsigned char>(path.at(path.size() - 3));
  const auto gzip_g = static_cast<unsigned char>(path.at(path.size() - 2));
  const auto gzip_z = static_cast<unsigned char>(path.at(path.size() - 1));
  return dot == '.' && std::tolower(gzip_g) == 'g' &&
         std::tolower(gzip_z) == 'z';
}

auto estimate_input_file_size_bytes(const std::string &input_path) -> uint64_t {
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

auto estimate_total_input_size_bytes(
    const std::vector<std::string> &input_paths) -> uint64_t {
  // Gzip inputs may need a full inflate pass each; run them side by side.
  std::vector<uint64_t> sizes(input_paths.size(), 0);
  parallel_for(
      0, static_cast<int64_t>(input_paths.size()),
      ScopedParallelThreadBudget::current(),
      [&](int64_t index) {
        const auto slot = static_cast<size_t>(index);
        sizes.at(slot) = estimate_input_file_size_bytes(input_paths.at(slot));
      },
      1);
  uint64_t total_size = 0;
  for (const uint64_t size : sizes) {
    if (size > std::numeric_limits<uint64_t>::max() - total_size) {
      return std::numeric_limits<uint64_t>::max();
    }
    total_size += size;
  }
  return total_size;
}

auto resolve_archive_entry_disk_path(const std::filesystem::path &root_dir,
                                     const std::string &entry_name)
    -> std::string {
  std::error_code create_ec;
  std::filesystem::create_directories(root_dir, create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create archive work directory '" +
                             root_dir.generic_string() +
                             "': " + create_ec.message());
  }

  const std::filesystem::path canonical_root =
      std::filesystem::weakly_canonical(root_dir);
  return validated_archive_entry_destination(canonical_root, entry_name.c_str())
      .string();
}

void write_archive_member_file(const std::filesystem::path &root_dir,
                               const std::string &entry_name,
                               std::string_view contents) {
  const std::filesystem::path output_path =
      resolve_archive_entry_disk_path(root_dir, entry_name);
  std::error_code create_ec;
  std::filesystem::create_directories(output_path.parent_path(), create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create archive member directory for '" +
                             output_path.string() +
                             "': " + create_ec.message());
  }

  const auto binary_trunc = static_cast<std::ios_base::openmode>(
      static_cast<unsigned>(std::ios_base::binary) |
      static_cast<unsigned>(std::ios_base::trunc));
  std::ofstream output(output_path, binary_trunc);
  if (!output.is_open()) {
    throw std::runtime_error("Failed to open archive work file '" +
                             output_path.string() + "'.");
  }

  if (!contents.empty()) {
    if (spring::test_hooks::failure_requested("compression-stage-write")) {
      const auto partial_size = contents.size() / 2;
      if (partial_size > 0) {
        const std::string partial_contents(contents.substr(0, partial_size));
        write_disk_bytes(output, output_path, partial_contents);
        output.flush();
      }
      throw std::runtime_error("Injected compression workspace write failure.");
    }
    write_disk_bytes(output, output_path, contents);
  }
}

void create_tar_archive_from_sources(
    const std::string &archive_path,
    const std::vector<tar_archive_source> &sources, bool indexed) {
  create_tar_archive_from_sources_impl(sources, false, &archive_path, indexed);
}

auto create_tar_archive_from_sources_bytes(
    const std::vector<tar_archive_source> &sources, bool indexed)
    -> std::string {
  return create_tar_archive_from_sources_impl(sources, true, nullptr, indexed);
}

void extract_tar_archive(const std::string &archive_path,
                         const std::string &target_dir) {
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("extract_tar_archive start: archive_path=" + archive_path +
            ", target_dir=" + target_dir);
  });

  {
    std::ifstream probe_in(archive_path, std::ios::binary);
    std::array<char, kXzMagicBytes> magic{};
    probe_in.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    reject_compressed_outer_tar(std::string_view(
        magic.data(),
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
    const auto binary_trunc = static_cast<std::ios_base::openmode>(
        static_cast<unsigned>(std::ios_base::binary) |
        static_cast<unsigned>(std::ios_base::trunc));
    std::ofstream out(dest_path, binary_trunc);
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

  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("extract_tar_archive complete: entries=" +
            std::to_string(extracted_entry_count) +
            ", extracted_bytes=" + std::to_string(extracted_data_bytes));
  });
}

auto read_files_from_tar_bytes(const std::string &archive_contents,
                               const std::vector<std::string> &target_filenames)
    -> std::unordered_map<std::string, std::string> {
  reject_compressed_outer_tar(archive_contents);
  tar::Reader reader{tar::FromMemory{archive_contents}};
  return read_files_from_tar_reader(reader, &target_filenames);
}

auto read_files_from_tar_memory(
    const std::string &archive_path,
    const std::vector<std::string> &target_filenames)
    -> std::unordered_map<std::string, std::string> {
  {
    std::ifstream probe_in(archive_path, std::ios::binary);
    if (!probe_in.is_open()) {
      throw std::runtime_error("Failed to open archive: " + archive_path);
    }
    std::array<char, kXzMagicBytes> magic{};
    probe_in.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    reject_compressed_outer_tar(std::string_view(
        magic.data(),
        static_cast<size_t>(std::max<std::streamsize>(0, probe_in.gcount()))));
  }
  tar::Reader reader{tar::FromFile{archive_path}};
  return read_files_from_tar_reader(reader, &target_filenames);
}

auto read_all_files_from_tar_bytes(const std::string &archive_contents)
    -> std::unordered_map<std::string, std::string> {
  reject_compressed_outer_tar(archive_contents);
  tar::Reader reader{tar::FromMemory{archive_contents}};
  return read_files_from_tar_reader(reader, nullptr);
}

auto read_all_files_from_tar_memory(const std::string &archive_path)
    -> std::unordered_map<std::string, std::string> {
  std::ifstream const archive_input(archive_path, std::ios::binary);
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

auto read_files_from_nested_tars(
    const std::string &archive_path,
    const std::vector<std::string> &outer_direct_targets,
    const std::unordered_map<std::string, std::vector<std::string>>
        &nested_targets) -> std::unordered_map<std::string, std::string> {
  {
    std::ifstream probe_in(archive_path, std::ios::binary);
    std::array<char, kXzMagicBytes> magic{};
    probe_in.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    reject_compressed_outer_tar(std::string_view(
        magic.data(),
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

    if (direct_set.contains(entry_name)) {
      results.emplace(entry_name, outer.read_payload());
      if (++found == total_needed) {
        break;
      }
      continue;
    }

    auto const nested_it = nested_targets.find(entry_name);
    if (nested_it == nested_targets.end()) {
      outer.skip_payload();
      continue;
    }

    // Keep nested reads and seeks bounded by the outer member.
    tar::Reader nested_reader(
        [&](char *dst, size_t byte_count) -> size_t {
          return outer.read_payload_chunk(dst, byte_count);
        },
        [&](uint64_t byte_count) { outer.skip_payload_chunk(byte_count); });
    auto inner_results =
        read_files_from_tar_reader(nested_reader, &nested_it->second);
    for (auto &[inner_name, inner_content] : inner_results) {
      std::string result_key = entry_name;
      result_key.push_back('/');
      result_key.append(inner_name);
      results.emplace(std::move(result_key), std::move(inner_content));
    }
    // Inner reader may stop before outer entry EOF; drain remainder + padding.
    outer.skip_payload();

    if (++found == total_needed) {
      break;
    }
  }

  return results;
}

} // namespace spring
