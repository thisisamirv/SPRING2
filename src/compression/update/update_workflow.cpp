// Converts an archive through verified reconstructed records.

#include "archive_audit_internal.h"
#include "archive_decompression_plan.h"
#include "archive_index.h"
#include "archive_integrity.h"
#include "archive_record_reconstruction.h"
#include "archive_stream_reader.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "command_api.h"
#include "command_internal.h"
#include "common/sra_accessions.h"
#include "compression/text_format.h"
#include "compression/update/update_verification.h"
#include "fs_utils.h"
#include "integrity_utils.h"
#include "interrupt.h"
#include "io_utils.h"
#include "params.h"
#include "progress.h"
#include "sha256.h"
#include "tar_utils.h"
#include "test_failure_injection.h"
#include "thread_pool.h"
#include "version.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace spring {
namespace {

namespace fs = std::filesystem;
constexpr std::size_t kMaxSelectiveQualityBytes =
    std::size_t{64} * 1024U * 1024U;
constexpr std::uintmax_t kStreamingArchiveLimit =
    std::uintmax_t{32} * 1024U * 1024U;
constexpr std::size_t kRewriteBufferBytes = std::size_t{64} * 1024U;

class UpgradeWorkspace {
public:
  explicit UpgradeWorkspace(const fs::path &parent) {
    constexpr unsigned int kMaxWorkspaceAttempts = 128;
    std::random_device random;
    for (unsigned int attempt = 0; attempt < kMaxWorkspaceAttempts; ++attempt) {
      const auto name = ".spring2-upgrade-" + std::to_string(random()) + "-" +
                        std::to_string(random());
      const fs::path candidate = parent / name;
      std::error_code ec;
      if (fs::create_directory(candidate, ec)) {
        fs::permissions(candidate, fs::perms::owner_all,
                        fs::perm_options::replace, ec);
        if (ec) {
          std::error_code cleanup_ec;
          fs::remove(candidate, cleanup_ec);
          if (cleanup_ec) {
            std::cerr << "Warning: cannot remove upgrade workspace '"
                      << candidate.string() << "': " << cleanup_ec.message()
                      << '\n';
          }
          throw std::runtime_error("Cannot restrict upgrade workspace '" +
                                   candidate.string() + "': " + ec.message());
        }
        path_ = candidate;
        return;
      }
      if (ec && ec != std::errc::file_exists) {
        throw std::runtime_error("Cannot create upgrade workspace '" +
                                 candidate.string() + "': " + ec.message());
      }
    }
    throw std::runtime_error("Cannot reserve a unique upgrade workspace.");
  }
  UpgradeWorkspace(const UpgradeWorkspace &) = delete;
  auto operator=(const UpgradeWorkspace &) -> UpgradeWorkspace & = delete;
  UpgradeWorkspace(UpgradeWorkspace &&) = delete;
  auto operator=(UpgradeWorkspace &&) -> UpgradeWorkspace & = delete;
  ~UpgradeWorkspace() noexcept {
    try {
      if (!path_.empty() && !retain_) {
        std::error_code ec;
        fs::remove_all(path_, ec);
        if (ec) {
          std::cerr << "Warning: cannot remove upgrade workspace '"
                    << path_.string() << "': " << ec.message() << '\n';
        }
      }
    } catch (...) {
      // Path conversion and stream errors must not escape a destructor.
      static_cast<void>(
          std::fputs("Warning: cannot remove upgrade workspace.\n", stderr));
    }
  }
  [[nodiscard]] auto path() const -> const fs::path & { return path_; }
  void retain() noexcept { retain_ = true; }

private:
  fs::path path_;
  bool retain_ = false;
};

struct UpgradeLane {
  compression_params params{};
  std::string source_name;
  std::size_t stream_index = 0;
};

struct UpgradeLayout {
  std::optional<bundle_manifest> manifest;
  compression_params reads{};
  std::optional<compression_params> read3;
  std::optional<compression_params> index;
  std::deque<UpgradeLane> lanes;
};

void append_upgrade_lane(UpgradeLayout &layout,
                         const compression_params &params,
                         const std::string &name,
                         std::size_t stream_index = 0) {
  layout.lanes.emplace_back();
  auto &lane = layout.lanes.back();
  lane.params = params;
  lane.source_name = name;
  lane.stream_index = stream_index;
}

auto params_from_bytes(const std::string &bytes) -> compression_params {
  decompression_archive_artifact artifact;
  artifact.files.emplace("cp.bin", bytes);
  compression_params cp{};
  read_archive_compression_params(artifact, cp);
  ensure_archive_decompression_plan_supported(
      build_archive_decompression_plan(cp));
  return cp;
}

auto metadata_from_params(const compression_params &cp)
    -> CompressionSourceMetadata {
  return {
      .quality = cp.quality,
      .gzip = cp.gzip,
      .preserve_id = cp.encoding.preserve_id,
      .preserve_quality = cp.encoding.preserve_quality,
      .minimum_archive_format = cp.read_info.archive_format_version,
      .input_filename_1 = cp.read_info.input_filename_1,
      .input_filename_2 = cp.read_info.input_filename_2,
      .note = cp.read_info.note,
      .sra_accessions = cp.read_info.sra_accessions,
      .collect_sra_accessions = false,
  };
}

struct ArchiveRewrite {
  std::string input;
  std::string output;
  fs::path directory;
};

auto read_buffered_member(const tar::Entry &entry,
                          const tar::ByteSource &read_chunk, bool metadata,
                          bool quality) -> std::string {
  constexpr std::uintmax_t kMaxMetadataBytes =
      std::uintmax_t{16} * 1024U * 1024U;
  if (metadata && entry.size > kMaxMetadataBytes) {
    throw std::runtime_error("Archive metadata is too large: " + entry.path);
  }
  if (quality && entry.size > 2 * kMaxSelectiveQualityBytes) {
    throw std::runtime_error("Compressed quality member is too large: " +
                             entry.path);
  }
  if (entry.size > std::string{}.max_size()) {
    throw std::runtime_error("Archive member is too large: " + entry.path);
  }
  std::string contents(static_cast<std::size_t>(entry.size), '\0');
  std::size_t offset = 0;
  while (offset < contents.size()) {
    const auto remaining = std::span(contents).subspan(offset);
    const auto count = read_chunk(remaining.data(), remaining.size());
    if (count == 0) {
      throw std::runtime_error("Truncated archive member: " + entry.path);
    }
    offset += count;
  }
  return contents;
}

auto requantize_member(const std::string &contents, const std::string &path,
                       const compression_params::QualityConfig &quality,
                       bool long_quality) -> std::string {
  std::string values;
  if (long_quality) {
    const auto decoded = bsc_decompress_bytes(
        std::vector<char>(contents.begin(), contents.end()),
        kMaxSelectiveQualityBytes);
    values.assign(decoded.begin(), decoded.end());
  } else {
    values = bsc_str_array_decompress_flat_bytes(
        contents, path, static_cast<uint32_t>(kMaxSelectiveQualityBytes));
  }
  quality_byte_mapping mapping{};
  if (quality.ill_bin_flag) {
    generate_illumina_binning_table(mapping.data());
  } else {
    generate_binary_binning_table(mapping.data(), quality.bin_thr_thr,
                                  quality.bin_thr_high, quality.bin_thr_low);
  }
  quantize_quality(&values, 1, mapping.data());
  std::vector<char> compressed;
  if (long_quality) {
    compressed =
        bsc_compress_bytes(std::vector<char>(values.begin(), values.end()));
  } else {
    const auto length = static_cast<uint32_t>(values.size());
    compressed = bsc_str_array_compress_bytes(&values, 1, &length);
  }
  return {compressed.begin(), compressed.end()};
}

auto rewrite_member_metadata(std::string contents,
                             const std::optional<std::string> &note,
                             bool strip_ids, bool strip_quality,
                             const compression_params::QualityConfig *quality)
    -> std::string {
  auto cp = params_from_bytes(contents);
  if (note && cp.read_info.legacy_spring) {
    throw std::runtime_error(
        "Original SPRING archives require --format to store a note.");
  }
  if (strip_ids || strip_quality || quality != nullptr) {
    cp.encoding.preserve_id &= !strip_ids;
    cp.encoding.preserve_quality &= !strip_quality;
    if (!cp.encoding.preserve_quality) {
      cp.quality = {};
    }
    if (quality != nullptr) {
      cp.quality = *quality;
    }
    cp.read_info.assay.clear();
    cp.read_info.assay_confidence.clear();
    std::ostringstream bytes(std::ios::binary);
    write_compression_params(bytes, cp);
    if (!bytes) {
      throw std::runtime_error("Cannot write updated archive metadata.");
    }
    contents = bytes.str();
  }
  if (note) {
    contents = replace_compression_params_note(contents, *note);
  }
  return contents;
}

auto write_replacement_member(tar::Writer &writer, const tar::Entry &entry,
                              const std::string &replacement,
                              std::vector<tar::Entry> &index_entries)
    -> sha256_digest {
  std::ifstream input(replacement, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot read replacement member: " + entry.path);
  }
  Sha256 replacement_hash;
  const auto size = fs::file_size(replacement);
  const auto offset = writer.add_file_source(
      entry.path, size, [&](char *dst, std::size_t count) {
        input.read(dst, static_cast<std::streamsize>(count));
        const auto read = static_cast<std::size_t>(input.gcount());
        if (input.bad()) {
          throw std::runtime_error("Cannot read replacement member: " +
                                   entry.path);
        }
        replacement_hash.update(dst, read);
        return read;
      });
  index_entries.push_back({
      .path = entry.path,
      .type = tar::EntryType::Regular,
      .size = size,
      .payload_offset = offset,
  });
  return replacement_hash.final();
}

struct MemberActions {
  bool is_manifest;
  bool is_metadata;
  bool is_accessions;
  bool remove;
  bool replace_metadata;
  bool replace_accessions;
  bool replace_format;
  bool replace_quality;
};

auto rewrite_buffered_contents(std::string contents, const tar::Entry &entry,
                               const MemberActions &actions,
                               const std::optional<std::string> &note,
                               bool strip_ids, bool strip_quality,
                               const compression_params::QualityConfig *quality,
                               bool long_quality) -> std::string {
  if (actions.replace_quality) {
    return requantize_member(contents, entry.path, *quality, long_quality);
  }
  if (actions.replace_format) {
    const auto decoded = bsc_decompress_bytes(
        std::vector<char>(contents.begin(), contents.end()));
    const auto adjusted = text_format_without_checksum(
        std::string(decoded.begin(), decoded.end()));
    const auto compressed =
        bsc_compress_bytes(std::vector<char>(adjusted.begin(), adjusted.end()));
    return {compressed.begin(), compressed.end()};
  }
  return rewrite_member_metadata(std::move(contents), note, strip_ids,
                                 strip_quality, quality);
}

auto member_actions(const std::string &path,
                    const std::optional<std::string> &note,
                    const sra_accession_set *accessions, bool strip_ids,
                    bool strip_quality, bool adjust_text_format,
                    const compression_params::QualityConfig *quality)
    -> MemberActions {
  const bool is_manifest = path == kIntegrityManifestName;
  const bool is_metadata = path == "cp.bin";
  const bool is_accessions = path == kSraAccessionsMember;
  const bool quality_member =
      path.starts_with("quality_1.") || path.starts_with("quality_2.");
  return {
      .is_manifest = is_manifest,
      .is_metadata = is_metadata,
      .is_accessions = is_accessions,
      .remove = (strip_ids &&
                 (path.starts_with("id_1.") || path.starts_with("id_2."))) ||
                (strip_quality && quality_member),
      .replace_metadata = is_metadata && (note || strip_ids || strip_quality ||
                                          quality != nullptr),
      .replace_accessions = is_accessions && accessions != nullptr,
      .replace_format = adjust_text_format &&
                        (path == "format_1.bsc" || path == "format_2.bsc"),
      .replace_quality = quality != nullptr && quality_member,
  };
}

auto find_replacement(
    const std::unordered_map<std::string, std::string> *replacements,
    const std::string &path) -> const std::string * {
  if (replacements == nullptr) {
    return nullptr;
  }
  const auto found = replacements->find(path);
  return found == replacements->end() ? nullptr : &found->second;
}

void validate_replacements(
    const std::unordered_map<std::string, std::string> *replacements,
    const std::unordered_set<std::string> &names) {
  if (replacements == nullptr) {
    return;
  }
  for (const auto &[name, path] : *replacements) {
    static_cast<void>(path);
    if (!names.contains(name)) {
      throw std::runtime_error("Archive is missing member: " + name);
    }
  }
}

void stream_rewrite_single(
    const ArchiveRewrite &paths, const std::optional<std::string> &note,
    const sra_accession_set *accessions, bool strip_ids, bool strip_quality,
    bool adjust_text_format = false,
    const compression_params::QualityConfig *quality = nullptr,
    bool long_quality = false,
    const std::unordered_map<std::string, std::string> *replacements = nullptr,
    bool require_metadata = true) {
  tar::Reader reader{tar::FromFile{paths.input}};
  std::unique_ptr<tar::Writer> writer;
  if (!paths.output.empty()) {
    writer = std::make_unique<tar::Writer>(tar::FromFile{paths.output});
  }
  std::unordered_set<std::string> names;
  std::unordered_map<std::string, sha256_digest> original_digests;
  std::vector<archive_member_digest> updated_digests;
  std::vector<tar::Entry> original_index_entries;
  std::vector<tar::Entry> updated_index_entries;
  std::optional<std::string> manifest;
  std::optional<std::string> original_index;
  bool found_metadata = false;
  bool found_accessions = false;
  std::array<char, kRewriteBufferBytes> buffer{};
  tar::Entry entry;
  while (reader.next(entry)) {
    throw_if_interrupted();
    if (entry.type == tar::EntryType::Directory) {
      reader.skip_payload();
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error("Unsupported archive member type: " +
                               entry.path);
    }
    static_cast<void>(
        resolve_archive_entry_disk_path(paths.directory, entry.path));
    if (!names.insert(entry.path).second) {
      throw std::runtime_error("Duplicate archive member: " + entry.path);
    }
    if (entry.path != kArchiveIndexName &&
        entry.path != kIntegrityManifestName) {
      original_index_entries.push_back(entry);
    }
    const auto actions =
        member_actions(entry.path, note, accessions, strip_ids, strip_quality,
                       adjust_text_format, quality);
    const auto [is_manifest, is_metadata, is_accessions, remove,
                replace_metadata, replace_accessions, replace_format,
                replace_quality] = actions;
    found_metadata |= is_metadata;
    found_accessions |= is_accessions;
    const std::string *replacement = find_replacement(replacements, entry.path);
    Sha256 hash;
    const auto read_chunk = [&](char *dst, std::size_t count) -> std::size_t {
      throw_if_interrupted();
      const auto read = reader.read_payload_chunk(dst, count);
      hash.update(dst, read);
      return read;
    };
    if (entry.path == kArchiveIndexName) {
      if (entry.size > max_archive_index_size(original_index_entries)) {
        throw std::runtime_error(
            "Range index is too large for archive members.");
      }
      original_index = read_buffered_member(entry, read_chunk, false, false);
      original_digests.emplace(entry.path, hash.final());
      continue;
    }
    if (is_manifest || replace_metadata || replace_format || replace_quality) {
      auto contents = read_buffered_member(
          entry, read_chunk, is_manifest || replace_metadata, replace_quality);
      if (is_manifest) {
        manifest = std::move(contents);
        continue;
      }
      contents = rewrite_buffered_contents(std::move(contents), entry, actions,
                                           note, strip_ids, strip_quality,
                                           quality, long_quality);
      if (writer) {
        const auto offset = writer->add_file_bytes(entry.path, contents);
        updated_index_entries.push_back({
            .path = entry.path,
            .type = tar::EntryType::Regular,
            .size = contents.size(),
            .payload_offset = offset,
        });
        updated_digests.push_back(
            {.path = entry.path, .digest = sha256_bytes(contents)});
      }
    } else if (writer && !remove && !replace_accessions &&
               replacement == nullptr) {
      const auto offset =
          writer->add_file_source(entry.path, entry.size, read_chunk);
      updated_index_entries.push_back({
          .path = entry.path,
          .type = tar::EntryType::Regular,
          .size = entry.size,
          .payload_offset = offset,
      });
    } else {
      while (read_chunk(buffer.data(), buffer.size()) != 0) {
        throw_if_interrupted();
      }
      if (writer && replace_accessions) {
        const auto contents = serialize_sra_accessions(*accessions);
        const auto offset = writer->add_file_bytes(entry.path, contents);
        updated_index_entries.push_back({
            .path = entry.path,
            .type = tar::EntryType::Regular,
            .size = contents.size(),
            .payload_offset = offset,
        });
        updated_digests.push_back(
            {.path = entry.path, .digest = sha256_bytes(contents)});
      } else if (writer && replacement != nullptr) {
        updated_digests.push_back({
            .path = entry.path,
            .digest = write_replacement_member(*writer, entry, *replacement,
                                               updated_index_entries),
        });
      }
    }
    const auto digest = hash.final();
    original_digests.emplace(entry.path, digest);
    if (writer && !remove && !replace_metadata && !replace_accessions &&
        !replace_format && !replace_quality && replacement == nullptr) {
      updated_digests.push_back({.path = entry.path, .digest = digest});
    }
  }
  if (require_metadata && !found_metadata) {
    throw std::runtime_error("Archive is missing member: cp.bin");
  }
  validate_replacements(replacements, names);
  if (manifest) {
    require_archive_integrity_digests(original_digests, &*manifest,
                                      paths.input);
  }
  if (original_index) {
    validate_archive_index(*original_index, original_index_entries);
  }
  if (!writer) {
    return;
  }
  if (accessions != nullptr && !found_accessions) {
    const auto contents = serialize_sra_accessions(*accessions);
    const auto offset = writer->add_file_bytes(kSraAccessionsMember, contents);
    updated_index_entries.push_back({
        .path = std::string(kSraAccessionsMember),
        .type = tar::EntryType::Regular,
        .size = contents.size(),
        .payload_offset = offset,
    });
    updated_digests.push_back({
        .path = std::string(kSraAccessionsMember),
        .digest = sha256_bytes(contents),
    });
  }
  if (original_index) {
    const auto index = serialize_archive_index(updated_index_entries);
    writer->add_file_bytes(kArchiveIndexName, index);
    updated_digests.push_back({
        .path = std::string(kArchiveIndexName),
        .digest = sha256_bytes(index),
    });
  }
  if (manifest) {
    archive_integrity_manifest updated;
    updated.members = std::move(updated_digests);
    std::ranges::sort(updated.members, {}, &archive_member_digest::path);
    updated.root = compute_integrity_root(updated.members);
    writer->add_file_bytes(kIntegrityManifestName,
                           serialize_integrity_manifest(updated));
  }
  writer->finish();
}

auto extract_grouped_members(const ArchiveRewrite &paths,
                             const std::vector<std::string> &members)
    -> std::unordered_map<std::string, std::string> {
  fs::create_directories(paths.directory);
  const std::unordered_set<std::string> wanted(members.begin(), members.end());
  if (wanted.size() != members.size()) {
    throw std::runtime_error("Grouped archive members must be distinct.");
  }
  std::unordered_set<std::string> seen;
  std::unordered_map<std::string, std::string> extracted;
  tar::Reader reader{tar::FromFile{paths.input}};
  tar::Entry entry;
  std::array<char, kRewriteBufferBytes> buffer{};
  while (reader.next(entry)) {
    throw_if_interrupted();
    if (entry.type == tar::EntryType::Directory) {
      reader.skip_payload();
      continue;
    }
    if (entry.type != tar::EntryType::Regular) {
      throw std::runtime_error("Unsupported archive member type: " +
                               entry.path);
    }
    static_cast<void>(
        resolve_archive_entry_disk_path(paths.directory, entry.path));
    if (!seen.insert(entry.path).second) {
      throw std::runtime_error("Duplicate archive member: " + entry.path);
    }
    if (!wanted.contains(entry.path)) {
      reader.skip_payload();
      continue;
    }
    const auto path =
        (paths.directory / ("group-input-" + std::to_string(extracted.size())))
            .string();
    std::ofstream output(path, std::ios::binary);
    if (!output) {
      throw std::runtime_error("Cannot stage grouped member: " + entry.path);
    }
    for (;;) {
      const auto count =
          reader.read_payload_chunk(buffer.data(), buffer.size());
      if (count == 0) {
        break;
      }
      output.write(buffer.data(), static_cast<std::streamsize>(count));
      if (!output) {
        throw std::runtime_error("Cannot write grouped member: " + entry.path);
      }
    }
    output.close();
    if (!output) {
      throw std::runtime_error("Cannot close grouped member: " + entry.path);
    }
    extracted.emplace(entry.path, path);
  }
  if (extracted.size() != wanted.size()) {
    throw std::runtime_error("Grouped archive is missing a required member.");
  }
  return extracted;
}

template <typename Rewrite>
void rewrite_grouped_members(const ArchiveRewrite &paths,
                             const std::vector<std::string> &members,
                             const Rewrite &rewrite) {
  const auto extracted = extract_grouped_members(paths, members);
  std::unordered_map<std::string, std::string> replacements;
  for (std::size_t index = 0; index < members.size(); ++index) {
    const auto &name = members.at(index);
    const ArchiveRewrite nested{
        .input = extracted.at(name),
        .output = (paths.directory / ("group-output-" + std::to_string(index)))
                      .string(),
        .directory = paths.directory / ("nested-" + std::to_string(index)),
    };
    rewrite(name, nested);
    replacements.emplace(name, nested.output);
  }
  stream_rewrite_single(paths, std::nullopt, nullptr, false, false, false,
                        nullptr, false, &replacements, false);
}

using AccessionChanges = std::unordered_map<std::string, sra_accession_set>;

auto stored_group_members(const bundle_manifest &manifest)
    -> std::vector<std::string> {
  std::vector<std::string> members{manifest.read_archive_name};
  if (manifest.has_r3 && manifest.read3_alias_source.empty()) {
    members.push_back(manifest.read3_archive_name);
  }
  if (manifest.has_index) {
    members.push_back(manifest.index_archive_name);
  }
  return members;
}

void rewrite_metadata_archive(const ArchiveRewrite &paths,
                              const std::optional<std::string> &note,
                              const AccessionChanges &accessions,
                              const UpgradeLayout &source) {
  if (!source.manifest) {
    const auto found = accessions.find("");
    stream_rewrite_single(paths, note,
                          found == accessions.end() ? nullptr : &found->second,
                          false, false);
    return;
  }
  auto members = stored_group_members(*source.manifest);
  if (!note) {
    std::erase_if(members,
                  [&](const auto &name) { return !accessions.contains(name); });
  }
  rewrite_grouped_members(
      paths, members,
      [&](const std::string &name, const ArchiveRewrite &nested) {
        const auto found = accessions.find(name);
        stream_rewrite_single(
            nested, note, found == accessions.end() ? nullptr : &found->second,
            false, false);
      });
}

void verify_unchanged_note_archive(const std::string &archive,
                                   const fs::path &directory,
                                   const UpgradeLayout &source) {
  if (!source.manifest) {
    stream_rewrite_single(
        {.input = archive, .output = {}, .directory = directory}, std::nullopt,
        nullptr, false, false);
    return;
  }
  const ArchiveRewrite outer{
      .input = archive,
      .output = {},
      .directory = directory,
  };
  const auto members = stored_group_members(*source.manifest);
  const auto extracted = extract_grouped_members(outer, members);
  stream_rewrite_single(outer, std::nullopt, nullptr, false, false, false,
                        nullptr, false, nullptr, false);
  for (std::size_t index = 0; index < members.size(); ++index) {
    stream_rewrite_single(
        {
            .input = extracted.at(members.at(index)),
            .output = {},
            .directory = directory / ("nested-" + std::to_string(index)),
        },
        std::nullopt, nullptr, false, false);
  }
}

void rewrite_stripped_archive(const ArchiveRewrite &paths,
                              const UpdateOptions &options,
                              const AccessionChanges &accessions,
                              const UpgradeLayout &source) {
  if (!source.manifest) {
    const auto found = accessions.find("");
    stream_rewrite_single(paths, options.note,
                          found == accessions.end() ? nullptr : &found->second,
                          options.strip_ids, options.strip_quality,
                          options.strip_quality &&
                              source.reads.read_info.archive_format_version ==
                                  ARCHIVE_FORMAT_VERSION_V3);
    return;
  }
  const auto &manifest = *source.manifest;
  const auto members = stored_group_members(manifest);
  rewrite_grouped_members(
      paths, members,
      [&](const std::string &name, const ArchiveRewrite &nested) {
        const auto found = accessions.find(name);
        const compression_params *cp = &source.reads;
        if (source.read3 && name == manifest.read3_archive_name) {
          cp = &*source.read3;
        } else if (source.index && name == manifest.index_archive_name) {
          cp = &*source.index;
        }
        stream_rewrite_single(
            nested, options.note,
            found == accessions.end() ? nullptr : &found->second,
            options.strip_ids, options.strip_quality,
            options.strip_quality && cp->read_info.archive_format_version ==
                                         ARCHIVE_FORMAT_VERSION_V3);
      });
}

void rewrite_quality_archive(const ArchiveRewrite &paths,
                             const UpdateOptions &options,
                             const AccessionChanges &accessions,
                             const UpgradeLayout &source,
                             const compression_params::QualityConfig &quality) {
  const auto rewrite_member = [&](const std::string &name,
                                  const ArchiveRewrite &nested,
                                  const compression_params &cp) {
    const auto found = accessions.find(name);
    stream_rewrite_single(
        nested, options.note,
        found == accessions.end() ? nullptr : &found->second, false, false,
        cp.read_info.archive_format_version == ARCHIVE_FORMAT_VERSION_V3,
        &quality, cp.encoding.long_flag);
  };
  if (!source.manifest) {
    rewrite_member("", paths, source.reads);
    return;
  }
  const auto &manifest = *source.manifest;
  rewrite_grouped_members(
      paths, stored_group_members(manifest),
      [&](const std::string &name, const ArchiveRewrite &nested) {
        const compression_params *cp = &source.reads;
        if (source.read3 && name == manifest.read3_archive_name) {
          cp = &*source.read3;
        } else if (source.index && name == manifest.index_archive_name) {
          cp = &*source.index;
        }
        rewrite_member(name, nested, *cp);
      });
}

void inspect_upgrade_layout(const std::string &path, UpgradeLayout &layout,
                            const bool require_alignment = true) {
  const auto top = read_files_from_tar_memory(
      path, {"cp.bin", kBundleManifestName, std::string(kSraAccessionsMember)});
  const auto bundle = top.find(kBundleManifestName);
  if (bundle == top.end()) {
    const auto cp = top.find("cp.bin");
    if (cp == top.end()) {
      throw std::runtime_error("Source archive has no compression metadata.");
    }
    layout.reads = params_from_bytes(cp->second);
    if (const auto sra = top.find(std::string(kSraAccessionsMember));
        sra != top.end()) {
      layout.reads.read_info.sra_accessions = parse_sra_accessions(sra->second);
    }
    append_upgrade_lane(layout, layout.reads,
                        layout.reads.read_info.input_filename_1);
    if (layout.reads.encoding.paired_end) {
      append_upgrade_lane(layout, layout.reads,
                          layout.reads.read_info.input_filename_2, 1);
    }
    return;
  }

  layout.manifest = read_bundle_manifest_from_string(bundle->second);
  const bundle_manifest &manifest = *layout.manifest;
  std::unordered_map<std::string, std::vector<std::string>> targets;
  targets.emplace(
      manifest.read_archive_name,
      std::vector<std::string>{"cp.bin", std::string(kSraAccessionsMember)});
  if (manifest.has_r3 && manifest.read3_alias_source.empty()) {
    targets.emplace(
        manifest.read3_archive_name,
        std::vector<std::string>{"cp.bin", std::string(kSraAccessionsMember)});
  }
  if (manifest.has_index) {
    targets.emplace(
        manifest.index_archive_name,
        std::vector<std::string>{"cp.bin", std::string(kSraAccessionsMember)});
  }
  const auto members = read_files_from_nested_tars(path, {}, targets);
  const auto read_member = [&](const std::string &name) -> compression_params {
    const auto found = members.find(name + "/cp.bin");
    if (found == members.end()) {
      throw std::runtime_error("Grouped archive is missing metadata for " +
                               name);
    }
    auto params = params_from_bytes(found->second);
    if (const auto sra =
            members.find(name + "/" + std::string(kSraAccessionsMember));
        sra != members.end()) {
      params.read_info.sra_accessions = parse_sra_accessions(sra->second);
    }
    return params;
  };
  layout.reads = read_member(manifest.read_archive_name);
  if (!layout.reads.encoding.paired_end) {
    throw std::runtime_error("Grouped archive requires paired primary reads.");
  }
  append_upgrade_lane(layout, layout.reads, manifest.r1_name);
  append_upgrade_lane(layout, layout.reads, manifest.r2_name, 1);
  if (manifest.has_r3) {
    if (manifest.read3_alias_source.empty()) {
      layout.read3 = read_member(manifest.read3_archive_name);
    } else {
      layout.read3 = layout.reads;
      const std::size_t stream = manifest.read3_alias_source == "R2" ? 1U : 0U;
      layout.read3->gzip.streams.at(0) =
          spring::at(layout.reads.gzip.streams, stream);
      layout.read3->encoding.paired_end = false;
      layout.read3->read_info.input_filename_1 = manifest.r3_name;
      layout.read3->read_info.input_filename_2.clear();
    }
    if (layout.read3->encoding.paired_end) {
      throw std::runtime_error("Grouped read3 member must be single-ended.");
    }
    append_upgrade_lane(layout, *layout.read3, manifest.r3_name);
  }
  if (manifest.has_index) {
    layout.index = read_member(manifest.index_archive_name);
    if (layout.index->encoding.paired_end != manifest.has_i2) {
      throw std::runtime_error(
          "Grouped index metadata does not match its layout.");
    }
    append_upgrade_lane(layout, *layout.index, manifest.i1_name);
    if (manifest.has_i2) {
      append_upgrade_lane(layout, *layout.index, manifest.i2_name, 1);
    }
  }

  const auto version =
      build_archive_decompression_plan(layout.reads).archive_version;
  const bool legacy_grouped =
      version.valid &&
      (version.major < 1 ||
       (version.major == 1 &&
        (version.minor < 4 || (version.minor == 4 && version.patch == 0))));
  const auto different_creator =
      [&](const std::optional<compression_params> &cp) {
        return cp && cp->read_info.compressor_version !=
                         layout.reads.read_info.compressor_version;
      };
  const bool independently_ordered = legacy_grouped || !version.valid ||
                                     different_creator(layout.read3) ||
                                     different_creator(layout.index);
  if (require_alignment && independently_ordered &&
      !layout.reads.encoding.preserve_order &&
      ((layout.read3 && manifest.read3_alias_source.empty() &&
        layout.read3->encoding.preserve_order) ||
       (layout.index && layout.index->encoding.preserve_order))) {
    throw std::runtime_error(
        "Cannot upgrade grouped archive without losing independently "
        "preserved secondary lane order.");
  }
  if (require_alignment && !version.valid &&
      (!layout.reads.encoding.preserve_order ||
       (layout.read3 && !layout.read3->encoding.preserve_order) ||
       (layout.index && !layout.index->encoding.preserve_order))) {
    throw std::runtime_error("Cannot establish grouped lane alignment for an "
                             "unknown creator version.");
  }
}

auto scan_accessions(const std::string &archive, const UpgradeLayout &source,
                     int num_threads) -> AccessionChanges {
  constexpr std::size_t kSampleFragments = 1000;
  AccessionChanges changes;
  sra_accession_set newly_detected;
  const auto scan_member = [&](const std::string &member_name,
                               SpringReaderLane lane,
                               const compression_params &cp) {
    if (!cp.encoding.preserve_id) {
      std::cout << "SRA accession scan skipped for "
                << (member_name.empty() ? "reads" : member_name)
                << ": read IDs were not preserved.\n";
      return;
    }
    SpringReader reader(archive, lane, num_threads,
                        SpringReaderScope::FirstBlock);
    sra_accession_set accessions = cp.read_info.sra_accessions;
    ReadRecord first;
    ReadRecord second;
    for (std::size_t count = 0; count < kSampleFragments; ++count) {
      throw_if_interrupted();
      const bool read =
          reader.paired_end() ? reader.next(first, second) : reader.next(first);
      if (!read) {
        break;
      }
      note_sra_accession(accessions, first.id);
      if (reader.paired_end()) {
        note_sra_accession(accessions, second.id);
      }
    }
    if (accessions != cp.read_info.sra_accessions) {
      for (const auto &accession : accessions) {
        if (!cp.read_info.sra_accessions.contains(accession)) {
          newly_detected.insert(accession);
        }
      }
      changes.emplace(member_name, std::move(accessions));
    }
  };
  const auto &manifest = source.manifest;
  scan_member(manifest ? manifest->read_archive_name : "",
              SpringReaderLane::Reads, source.reads);
  if (manifest && manifest->has_r3 && manifest->read3_alias_source.empty()) {
    if (!source.read3) {
      throw std::runtime_error("Grouped read3 metadata is missing.");
    }
    scan_member(manifest->read3_archive_name, SpringReaderLane::Read3,
                *source.read3);
  }
  if (manifest && manifest->has_index) {
    if (!source.index) {
      throw std::runtime_error("Grouped index metadata is missing.");
    }
    scan_member(manifest->index_archive_name, SpringReaderLane::Index,
                *source.index);
  }
  for (const auto &accession : newly_detected) {
    std::cout << "Detected SRA accession: " << accession << '\n';
  }
  if (changes.empty()) {
    std::cout << "No new SRA accessions found in sampled read IDs.\n";
  }
  return changes;
}

void apply_accession_changes(UpgradeLayout &layout,
                             const AccessionChanges &changes) {
  const auto apply = [&](const std::string &name, compression_params &cp) {
    if (const auto found = changes.find(name); found != changes.end()) {
      cp.read_info.sra_accessions = found->second;
    }
  };
  if (!layout.manifest) {
    apply("", layout.reads);
    return;
  }
  const auto &manifest = *layout.manifest;
  apply(manifest.read_archive_name, layout.reads);
  if (layout.read3) {
    if (manifest.read3_alias_source.empty()) {
      apply(manifest.read3_archive_name, *layout.read3);
    } else {
      layout.read3->read_info.sra_accessions =
          layout.reads.read_info.sra_accessions;
    }
  }
  if (layout.index) {
    apply(manifest.index_archive_name, *layout.index);
  }
}

void audit_for_upgrade(const std::string &path, const int num_threads,
                       const char *label) {
  bool skipped = false;
  bool saw_member = false;
  audit_events events;
  events.on_container = [&](const archive_integrity_result &result, bool) {
    if (result.status == archive_integrity_status::mismatch) {
      throw std::runtime_error(std::string(label) +
                               " audit failed: " + result.detail);
    }
    if (result.status == archive_integrity_status::skipped_absent) {
      skipped = true;
      std::cout << label
                << " container check: SKIPPED (no integrity manifest).\n";
    }
  };
  events.on_member = [&](const audit_member_report &member) {
    saw_member = true;
    if (member.container.status == archive_integrity_status::mismatch ||
        (!member.decoded && !member.is_alias_binding) ||
        member.text_format_mismatch ||
        member.verification.status == digest_check_status::mismatch) {
      throw std::runtime_error(std::string(label) + " audit failed for " +
                               member.label);
    }
    if (member.is_alias_binding) {
      if (!member.alias_binding_verified) {
        skipped = true;
        std::cout << label << " alias binding " << member.label
                  << ": SKIPPED (no stored binding digests).\n";
      }
      return;
    }
    const auto report_skip = [&](const char *reason) {
      skipped = true;
      std::cout << label << " member " << member.label << ": SKIPPED ("
                << reason << ").\n";
    };
    if (member.container.status == archive_integrity_status::skipped_absent) {
      report_skip("no member integrity manifest");
    }
    if (member.verification.status == digest_check_status::skipped_no_digests) {
      report_skip("no stored record digests");
    }
    if (!member.cp.encoding.preserve_order) {
      report_skip("original order was not stored");
    }
    if (!member.cp.encoding.preserve_id) {
      report_skip("identifiers were not stored");
    }
    if (!member.cp.encoding.preserve_quality &&
        !member.cp.encoding.fasta_mode) {
      report_skip("qualities were not stored");
    }
    if (member.cp.quality.ill_bin_flag || member.cp.quality.bin_thr_flag) {
      report_skip("original quality values were binned");
    }
  };
  const ScopedParallelThreadBudget budget(num_threads);
  audit_archive(path,
                {
                    .warn_if_absent = true,
                    .throw_on_container_mismatch = true,
                    .require_alias_digests = false,
                    .num_threads = num_threads,
                },
                events);
  if (!saw_member) {
    throw std::runtime_error(std::string(label) + " audit found no members.");
  }
  std::cout << label << " audit: "
            << (skipped ? "some checks skipped or unavailable" : "verified")
            << ".\n";
}

auto stage_paths(const UpgradeLayout &layout, const fs::path &root,
                 const std::string &prefix) -> string_list {
  string_list paths;
  for (std::size_t index = 0; index < layout.lanes.size(); ++index) {
    const auto &lane = layout.lanes.at(index);
    const std::string suffix =
        lane.params.encoding.fasta_mode ? ".fasta" : ".fastq";
    std::string name = prefix;
    name += std::to_string(index);
    name += suffix;
    paths.push_back((root / name).string());
  }
  return paths;
}

void validate_output_metadata(
    const UpgradeLayout &source, const UpgradeLayout &output,
    const UpdateOptions &options,
    const compression_params::QualityConfig *quality) {
  if (source.lanes.size() != output.lanes.size() ||
      source.manifest.has_value() != output.manifest.has_value() ||
      (source.reads.encoding.preserve_order && !options.strip_order) !=
          output.reads.encoding.preserve_order) {
    throw std::runtime_error(
        "Upgraded archive layout or order metadata differs.");
  }
  for (std::size_t i = 0; i < source.lanes.size(); ++i) {
    const auto &before = source.lanes.at(i);
    const auto &after = output.lanes.at(i);
    const auto &before_gzip =
        spring::at(before.params.gzip.streams, before.stream_index);
    const auto &after_gzip =
        spring::at(after.params.gzip.streams, after.stream_index);
    const bool preserve_quality =
        before.params.encoding.preserve_quality && !options.strip_quality;
    compression_params::QualityConfig expected_quality{};
    if (preserve_quality) {
      expected_quality = quality != nullptr ? *quality : before.params.quality;
    }
    if ((before.params.encoding.preserve_id && !options.strip_ids) !=
            after.params.encoding.preserve_id ||
        preserve_quality != after.params.encoding.preserve_quality ||
        before.params.encoding.fasta_mode != after.params.encoding.fasta_mode ||
        expected_quality.ill_bin_flag != after.params.quality.ill_bin_flag ||
        expected_quality.bin_thr_flag != after.params.quality.bin_thr_flag ||
        expected_quality.bin_thr_thr != after.params.quality.bin_thr_thr ||
        expected_quality.bin_thr_high != after.params.quality.bin_thr_high ||
        expected_quality.bin_thr_low != after.params.quality.bin_thr_low ||
        before.source_name != after.source_name ||
        before.params.read_info.input_filename_1 !=
            after.params.read_info.input_filename_1 ||
        before.params.read_info.input_filename_2 !=
            after.params.read_info.input_filename_2 ||
        options.note.value_or(before.params.read_info.note) !=
            after.params.read_info.note ||
        before_gzip.was_gzipped != after_gzip.was_gzipped ||
        before_gzip.flg != after_gzip.flg ||
        before_gzip.mtime != after_gzip.mtime ||
        before_gzip.xfl != after_gzip.xfl || before_gzip.os != after_gzip.os ||
        before_gzip.name != after_gzip.name ||
        before_gzip.is_bgzf != after_gzip.is_bgzf ||
        before_gzip.bgzf_block_size != after_gzip.bgzf_block_size ||
        before_gzip.uncompressed_size != after_gzip.uncompressed_size ||
        before_gzip.compressed_size != after_gzip.compressed_size ||
        before_gzip.member_count != after_gzip.member_count ||
        !after.params.read_info.assay.empty() ||
        !after.params.read_info.assay_confidence.empty()) {
      throw std::runtime_error("Upgraded archive provenance differs for lane " +
                               std::to_string(i + 1));
    }
  }
}

void publish_update(const std::string &candidate, const std::string &target,
                    const bool in_place, UpgradeWorkspace &workspace) {
  std::error_code error;
  if (!in_place) {
    fs::create_hard_link(candidate, target, error);
    if (error) {
      throw std::runtime_error("Cannot publish update without replacing an "
                               "existing file: " +
                               error.message());
    }
    return;
  }
  const fs::path backup = workspace.path() / "original.sp";
  fs::permissions(candidate, fs::status(target).permissions());
  fs::rename(target, backup, error);
  if (error) {
    throw std::runtime_error("Cannot back up original archive: " +
                             error.message());
  }
  if (spring::test_hooks::failure_requested("update-install")) {
    error = std::make_error_code(std::errc::permission_denied);
  } else {
    fs::create_hard_link(candidate, target, error);
  }
  if (!error) {
    return;
  }
  const std::string failure = error.message();
  error.clear();
  fs::create_hard_link(backup, target, error);
  if (error) {
    workspace.retain();
    throw std::runtime_error("Cannot publish update: " + failure +
                             "; original retained at " + backup.string() +
                             " because restoration failed: " + error.message());
  }
  throw std::runtime_error("Cannot publish update; original restored: " +
                           failure);
}

struct UpdateTarget {
  std::string path;
  bool in_place = false;
};

auto resolve_update_target(const UpdateOptions &options) -> UpdateTarget {
  const fs::path input_target = fs::canonical(options.input_path);
  const std::string output =
      options.output_path.empty() ? options.input_path : options.output_path;
  const bool same_file = paths_refer_to_same_file(output, options.input_path);
  if (same_file && normalized_path_key(fs::canonical(output).string()) !=
                       normalized_path_key(input_target.string())) {
    throw std::runtime_error(
        "Update output is a different hard link to the input archive.");
  }
  const bool in_place =
      normalized_path_key(output) == normalized_path_key(options.input_path) ||
      same_file;
  const std::string target = in_place ? input_target.string() : output;
  if (!in_place) {
    validate_output_targets(options.input_path, {target});
  }
  std::error_code target_ec;
  if (!in_place && fs::exists(fs::symlink_status(target, target_ec))) {
    throw std::runtime_error("Update output already exists: " + target);
  }
  if (target_ec && target_ec != std::errc::no_such_file_or_directory) {
    throw std::runtime_error("Cannot inspect upgrade output: " +
                             target_ec.message());
  }
  return {.path = target, .in_place = in_place};
}

auto prepare_work_parent(const UpdateOptions &options,
                         const fs::path &output_parent) -> fs::path {
  if (options.temp_dir.empty()) {
    return output_parent;
  }
  fs::path work_parent(options.temp_dir);
  std::error_code ec;
  fs::create_directories(work_parent, ec);
  if (ec) {
    throw std::runtime_error("Cannot create upgrade temporary directory '" +
                             work_parent.string() + "': " + ec.message());
  }
  return work_parent;
}

struct UpdateStaging {
  sha256_digest source_digest{};
  std::string snapshot;
  std::string candidate;
  UpdateTarget target;
};

void publish_if_source_unchanged(const UpdateOptions &options,
                                 const UpdateStaging &staging,
                                 UpgradeWorkspace &output_workspace) {
  throw_if_interrupted();
  if (sha256_file(options.input_path) != staging.source_digest) {
    throw std::runtime_error("Source archive changed during update.");
  }
  publish_update(staging.candidate, staging.target.path,
                 staging.target.in_place, output_workspace);
}

struct UpdatePlan {
  compression_params::QualityConfig quality{};
  bool quality_changed = false;
  bool format_changed = false;
  bool recompress = false;
};

void plan_quality_change(const UpdateOptions &options,
                         const UpgradeLayout &source, UpdatePlan &plan) {
  if (options.quality_options.empty()) {
    return;
  }
  compression_params requested{};
  configure_quality_options(requested, options.quality_options);
  plan.quality = requested.quality;
  if (options.strip_quality) {
    return;
  }
  for (const auto &lane : source.lanes) {
    const auto &cp = lane.params;
    if (!cp.encoding.preserve_quality) {
      continue;
    }
    if (options.quality_options.front() == "lossless" &&
        (cp.quality.ill_bin_flag || cp.quality.bin_thr_flag)) {
      throw std::runtime_error("Lossy quality values cannot be restored.");
    }
    plan.quality_changed |= cp.quality != plan.quality;
  }
}

auto is_current_archive(const UpgradeLayout &source) -> bool {
  return std::ranges::all_of(source.lanes, [](const UpgradeLane &lane) {
    const auto &info = lane.params.read_info;
    return !info.legacy_spring &&
           info.archive_format_version >= ARCHIVE_FORMAT_VERSION_V3 &&
           info.compressor_version == VERSION;
  });
}

auto removes_stored_data(const UpdateOptions &options,
                         const UpgradeLayout &source) -> bool {
  return (options.strip_order && source.reads.encoding.preserve_order) ||
         std::ranges::any_of(source.lanes, [&](const UpgradeLane &lane) {
           return (options.strip_ids && lane.params.encoding.preserve_id) ||
                  (options.strip_quality &&
                   lane.params.encoding.preserve_quality);
         });
}

auto has_compression_setting_request(const UpdateOptions &options) -> bool {
  return options.level_explicit || options.strip_order || options.strip_ids ||
         options.strip_quality || !options.quality_options.empty();
}

auto note_needs_update(const UpdateOptions &options,
                       const UpgradeLayout &source) -> bool {
  return options.note &&
         std::ranges::any_of(source.lanes, [&](const auto &lane) {
           return lane.params.read_info.legacy_spring ||
                  lane.params.read_info.note != *options.note;
         });
}

auto plan_update(const UpdateOptions &options, const UpgradeLayout &source,
                 bool force_format, bool accessions_changed) -> UpdatePlan {
  UpdatePlan plan;
  plan_quality_change(options, source, plan);
  const bool current = is_current_archive(source);
  plan.format_changed = options.format && (force_format || !current);
  plan.recompress =
      plan.format_changed || plan.quality_changed ||
      (options.level_explicit &&
       options.compression_level != source.reads.encoding.compression_level) ||
      removes_stored_data(options, source);
  if (options.format && !plan.format_changed) {
    const bool note_changed = note_needs_update(options, source);
    if (!plan.recompress && !note_changed && !accessions_changed) {
      if (options.note || options.accession_number ||
          has_compression_setting_request(options)) {
        throw std::runtime_error(
            "Archive is already in the latest appropriate format.\n"
            "No other requested archive settings require changes.");
      }
      throw std::runtime_error(
          "Archive is already in the latest appropriate format.");
    }
    std::cerr << "Warning: Archive is already in the latest appropriate "
                 "format; its format will not be updated. Continuing with "
                 "other requested updates.\n";
  }
  if (plan.recompress && !plan.format_changed && !current) {
    throw std::runtime_error(
        "Recompressing an older archive requires --format.");
  }
  if (!plan.recompress && options.route_explicit) {
    std::cerr << "Warning: --compression-route has no effect without "
                 "recompression.\n";
  }
  return plan;
}

auto can_strip_streams(const UpdateOptions &options,
                       const UpgradeLayout &source, const UpdatePlan &plan,
                       const UpdateStaging &staging) -> bool {
  const bool supported =
      std::ranges::all_of(source.lanes, [&](const auto &lane) {
        const auto &cp = lane.params;
        return (cp.read_info.archive_format_version ==
                    ARCHIVE_FORMAT_VERSION_V2 ||
                cp.read_info.archive_format_version ==
                    ARCHIVE_FORMAT_VERSION_V3) &&
               !cp.encoding.cb_prefix_stripped &&
               !cp.encoding.poly_at_stripped &&
               !cp.encoding.atac_adapter_stripped &&
               !cp.encoding.bisulfite_ternary &&
               !cp.encoding.index_id_suffix_reconstructed;
      });
  const bool otherwise_supported =
      supported && !plan.format_changed && !plan.quality_changed &&
      !(options.strip_order && source.reads.encoding.preserve_order) &&
      (!options.level_explicit ||
       options.compression_level == source.reads.encoding.compression_level) &&
      removes_stored_data(options, source);
  if (!otherwise_supported || !options.strip_ids ||
      std::ranges::none_of(source.lanes, [](const auto &lane) {
        return lane.params.read_info.archive_format_version ==
               ARCHIVE_FORMAT_VERSION_V3;
      })) {
    return otherwise_supported;
  }
  const std::vector<std::string> formats{"format_1.bsc", "format_2.bsc"};
  if (!source.manifest) {
    return read_files_from_tar_memory(staging.snapshot, formats).empty();
  }
  const auto &manifest = *source.manifest;
  std::unordered_map<std::string, std::vector<std::string>> targets;
  targets.emplace(manifest.read_archive_name, formats);
  if (manifest.has_r3 && manifest.read3_alias_source.empty()) {
    targets.emplace(manifest.read3_archive_name, formats);
  }
  if (manifest.has_index) {
    targets.emplace(manifest.index_archive_name, formats);
  }
  return read_files_from_nested_tars(staging.snapshot, {}, targets).empty();
}

auto can_requantize_quality(const UpdateOptions &options,
                            const UpgradeLayout &source, const UpdatePlan &plan)
    -> bool {
  const bool supported =
      std::ranges::all_of(source.lanes, [&](const auto &lane) {
        const auto &cp = lane.params;
        const int block_size = cp.encoding.long_flag
                                   ? cp.encoding.num_reads_per_block_long
                                   : cp.encoding.num_reads_per_block;
        return (cp.read_info.archive_format_version ==
                    ARCHIVE_FORMAT_VERSION_V2 ||
                cp.read_info.archive_format_version ==
                    ARCHIVE_FORMAT_VERSION_V3) &&
               cp.encoding.preserve_quality && cp.quality != plan.quality &&
               cp.read_info.max_readlen > 0 && block_size > 0 &&
               static_cast<std::uint64_t>(cp.read_info.max_readlen) *
                       std::min(
                           static_cast<std::uint64_t>(cp.read_info.num_reads),
                           static_cast<std::uint64_t>(block_size)) <=
                   kMaxSelectiveQualityBytes &&
               !cp.encoding.cb_prefix_stripped &&
               !cp.encoding.poly_at_stripped &&
               !cp.encoding.atac_adapter_stripped &&
               !cp.encoding.bisulfite_ternary &&
               !cp.encoding.index_id_suffix_reconstructed;
      });
  return supported && !plan.format_changed && plan.quality_changed &&
         (plan.quality.ill_bin_flag || plan.quality.bin_thr_flag) &&
         !options.strip_ids && !options.strip_quality && !options.strip_order &&
         (!options.level_explicit ||
          options.compression_level == source.reads.encoding.compression_level);
}

// Handles requests that need neither recompression nor a note change.
void finish_without_changes(const UpdateOptions &options,
                            const UpdateStaging &staging,
                            UpgradeWorkspace &output_workspace) {
  const bool setting_requested = options.note || options.accession_number ||
                                 has_compression_setting_request(options);
  if (!options.audit && !setting_requested) {
    throw std::runtime_error("No archive update was requested.");
  }
  if (options.audit) {
    audit_for_upgrade(staging.snapshot, options.num_threads, "Source");
  }
  if (!staging.target.in_place) {
    if (!setting_requested) {
      throw std::runtime_error("Audit-only update does not produce an output.");
    }
    fs::copy_file(staging.snapshot, staging.candidate);
    publish_if_source_unchanged(options, staging, output_workspace);
  }
  std::cout << "No archive changes needed.\n";
}

void publish_metadata_update(const UpdateOptions &options,
                             const AccessionChanges &accessions,
                             const UpgradeLayout &source,
                             const UpdateStaging &staging,
                             const fs::path &work_dir,
                             UpgradeWorkspace &output_workspace) {
  if (options.audit) {
    audit_for_upgrade(staging.snapshot, options.num_threads, "Source");
  }
  rewrite_metadata_archive(
      {
          .input = staging.snapshot,
          .output = staging.candidate,
          .directory = work_dir / "metadata",
      },
      options.note, accessions, source);
  UpgradeLayout updated;
  inspect_upgrade_layout(staging.candidate, updated, false);
  if (options.note && std::ranges::any_of(updated.lanes, [&](const auto &lane) {
        return lane.params.read_info.note != *options.note;
      })) {
    throw std::runtime_error("Updated archive note verification failed.");
  }
  for (const auto &[member, expected] : accessions) {
    const compression_params *cp = &updated.reads;
    if (updated.manifest && member == updated.manifest->read3_archive_name &&
        updated.read3) {
      cp = &*updated.read3;
    } else if (updated.manifest &&
               member == updated.manifest->index_archive_name &&
               updated.index) {
      cp = &*updated.index;
    }
    if (cp->read_info.sra_accessions != expected) {
      throw std::runtime_error(
          "Updated archive SRA accession verification failed.");
    }
  }
  if (options.audit) {
    audit_for_upgrade(staging.candidate, options.num_threads, "Output");
  }
  publish_if_source_unchanged(options, staging, output_workspace);
  std::cout << "Update published: " << staging.target.path << '\n';
}

template <typename AdjustMetadata>
void add_grouped_inputs(CompressOptions &compression,
                        const UpgradeLayout &source,
                        const bundle_manifest &manifest,
                        const string_list &staged,
                        const AdjustMetadata &adjust_metadata) {
  compression.source_lane_names = {
      manifest.r1_name, manifest.r2_name, manifest.r3_name,
      manifest.i1_name, manifest.i2_name,
  };
  std::size_t next = 2;
  if (manifest.has_r3) {
    if (!source.read3) {
      throw std::runtime_error("Grouped read3 metadata is missing.");
    }
    compression.r3_path = staged.at(next++);
    compression.source_read3_metadata = metadata_from_params(*source.read3);
    adjust_metadata(*compression.source_read3_metadata);
  }
  if (manifest.has_index) {
    if (!source.index) {
      throw std::runtime_error("Grouped index metadata is missing.");
    }
    compression.i1_path = staged.at(next++);
    if (manifest.has_i2) {
      compression.i2_path = staged.at(next++);
    }
    compression.source_index_metadata = metadata_from_params(*source.index);
    adjust_metadata(*compression.source_index_metadata);
  }
}

auto make_compress_options(const UpdateOptions &options,
                           const UpgradeLayout &source, const UpdatePlan &plan,
                           const string_list &staged,
                           const UpdateStaging &staging,
                           const fs::path &work_dir) -> CompressOptions {
  CompressOptions compression;
  compression.input_paths.push_back(staged.at(0));
  if (source.reads.encoding.paired_end) {
    compression.input_paths.push_back(staged.at(1));
  }
  compression.output_paths = {staging.candidate};
  compression.num_threads = options.num_threads;
  compression.strip_order =
      !source.reads.encoding.preserve_order || options.strip_order;
  compression.strip_ids =
      !source.reads.encoding.preserve_id || options.strip_ids;
  compression.strip_quality =
      !source.reads.encoding.preserve_quality || options.strip_quality;
  if (plan.quality_changed) {
    compression.quality_options = options.quality_options;
  }
  compression.compression_level = options.level_explicit
                                      ? options.compression_level
                                      : source.reads.encoding.compression_level;
  compression.verbosity = options.verbosity;
  compression.memory_cap_gb = options.memory_cap_gb;
  compression.compression_route = options.compression_route;
  compression.temp_dir = work_dir.string();
  compression.source_metadata = metadata_from_params(source.reads);
  const auto adjust_metadata = [&](CompressionSourceMetadata &metadata) {
    if (plan.format_changed) {
      metadata.minimum_archive_format = 0;
    }
    metadata.preserve_id &= !options.strip_ids;
    metadata.preserve_quality &= !options.strip_quality;
    if (!metadata.preserve_quality) {
      metadata.quality = {};
    }
    if (options.note) {
      metadata.note = *options.note;
    }
  };
  adjust_metadata(*compression.source_metadata);
  if (source.manifest) {
    add_grouped_inputs(compression, source, *source.manifest, staged,
                       adjust_metadata);
  }
  return compression;
}

struct DecodedRecords {
  string_list source;
  string_list candidate;
};

auto make_verification_lanes(const UpdateOptions &options,
                             const UpgradeLayout &source,
                             const UpdatePlan &plan,
                             const DecodedRecords &decoded)
    -> std::vector<UpgradeVerificationLane> {
  std::vector<UpgradeVerificationLane> lanes;
  for (std::size_t i = 0; i < source.lanes.size(); ++i) {
    const auto &cp = source.lanes.at(i).params;
    lanes.push_back({
        .source_path = decoded.source.at(i),
        .candidate_path = decoded.candidate.at(i),
        .fasta = cp.encoding.fasta_mode,
        .preserve_id = cp.encoding.preserve_id && !options.strip_ids,
        .preserve_quality =
            cp.encoding.preserve_quality && !options.strip_quality,
    });
  }
  const auto &quality = plan.quality;
  if (!plan.quality_changed ||
      (!quality.ill_bin_flag && !quality.bin_thr_flag)) {
    return lanes;
  }
  quality_byte_mapping mapping{};
  if (quality.ill_bin_flag) {
    generate_illumina_binning_table(mapping.data());
  } else {
    generate_binary_binning_table(mapping.data(), quality.bin_thr_thr,
                                  quality.bin_thr_high, quality.bin_thr_low);
  }
  for (std::size_t i = 0; i < lanes.size(); ++i) {
    if (lanes.at(i).preserve_quality &&
        source.lanes.at(i).params.quality != quality) {
      lanes.at(i).source_quality_mapping = mapping;
    }
  }
  return lanes;
}

void verify_streamed_records(const UpdateOptions &options,
                             const UpdateStaging &staging,
                             const UpdatePlan &plan) {
  SpringReader before(staging.snapshot, options.num_threads);
  SpringReader after(staging.candidate, options.num_threads);
  const auto &source_cp = before.params();
  const auto &output_cp = after.params();
  if (before.paired_end() != after.paired_end()) {
    throw std::runtime_error("Updated archive pairing differs.");
  }
  const auto streams = before.paired_end() ? std::size_t{2} : std::size_t{1};
  for (std::size_t stream = 0; stream < streams; ++stream) {
    if (source_cp.encoding.use_crlf_by_stream.at(stream) !=
            output_cp.encoding.use_crlf_by_stream.at(stream) ||
        source_cp.read_info.quality_header_has_id_by_stream.at(stream) !=
            output_cp.read_info.quality_header_has_id_by_stream.at(stream)) {
      throw std::runtime_error("Updated archive text formatting differs.");
    }
  }
  std::array<ReadRecord, 2> original;
  std::array<ReadRecord, 2> updated;
  quality_byte_mapping quality_mapping{};
  if (plan.quality_changed) {
    if (plan.quality.ill_bin_flag) {
      generate_illumina_binning_table(quality_mapping.data());
    } else {
      generate_binary_binning_table(
          quality_mapping.data(), plan.quality.bin_thr_thr,
          plan.quality.bin_thr_high, plan.quality.bin_thr_low);
    }
  }
  for (;;) {
    throw_if_interrupted();
    const bool has_original = before.paired_end()
                                  ? before.next(original.at(0), original.at(1))
                                  : before.next(original.at(0));
    const bool has_updated = after.paired_end()
                                 ? after.next(updated.at(0), updated.at(1))
                                 : after.next(updated.at(0));
    if (has_original != has_updated) {
      throw std::runtime_error("Source and candidate record counts differ.");
    }
    if (!has_original) {
      break;
    }
    for (std::size_t stream = 0; stream < streams; ++stream) {
      auto &left = original.at(stream);
      const auto &right = updated.at(stream);
      if (plan.quality_changed) {
        quantize_quality(&left.quality, 1, quality_mapping.data());
      }
      if (left.sequence != right.sequence ||
          (source_cp.encoding.preserve_id && !options.strip_ids &&
           left.id != right.id) ||
          (source_cp.encoding.preserve_quality && !options.strip_quality &&
           left.quality != right.quality) ||
          left.id.empty() != right.id.empty() ||
          (!left.id.empty() && left.id.front() != right.id.front())) {
        throw std::runtime_error("Updated archive records differ.");
      }
    }
  }
  if (before.verify_digests().mismatch || after.verify_digests().mismatch) {
    throw std::runtime_error(
        "Updated archive record digest verification failed.");
  }
}

void verify_updated_archive(const UpdateOptions &options,
                            const UpgradeLayout &source, const UpdatePlan &plan,
                            const string_list &staged,
                            const UpdateStaging &staging,
                            const fs::path &work_dir, bool stream_records) {
  UpgradeLayout upgraded;
  inspect_upgrade_layout(staging.candidate, upgraded);
  if (!plan.format_changed) {
    if (source.lanes.size() != upgraded.lanes.size()) {
      throw std::runtime_error("Updated archive lane count differs.");
    }
    for (std::size_t index = 0; index < source.lanes.size(); ++index) {
      if (source.lanes.at(index).params.read_info.archive_format_version !=
          upgraded.lanes.at(index).params.read_info.archive_format_version) {
        throw std::runtime_error(
            "Recompression would change archive format; use --format.");
      }
    }
  }
  validate_output_metadata(source, upgraded, options,
                           plan.quality_changed ? &plan.quality : nullptr);
  if (source.reads.read_info.sra_accessions !=
          upgraded.reads.read_info.sra_accessions ||
      (source.read3 &&
       (!upgraded.read3 || source.read3->read_info.sra_accessions !=
                               upgraded.read3->read_info.sra_accessions)) ||
      (source.index &&
       (!upgraded.index || source.index->read_info.sra_accessions !=
                               upgraded.index->read_info.sra_accessions))) {
    throw std::runtime_error(
        "Updated archive SRA accession verification failed.");
  }
  if (options.audit) {
    audit_for_upgrade(staging.candidate, options.num_threads, "Output");
  }
  if (stream_records) {
    verify_streamed_records(options, staging, plan);
    return;
  }
  const DecodedRecords decoded{
      .source = staged,
      .candidate = stage_paths(upgraded, work_dir, "output-"),
  };
  decompress({staging.candidate}, decoded.candidate, options.num_threads,
             options.verbosity, true, true);
  verify_upgrade_records(
      make_verification_lanes(options, source, plan, decoded),
      source.reads.encoding.preserve_order && !options.strip_order, work_dir);
}

} // namespace

namespace {

void update_impl(const UpdateOptions &options, bool force_format) {
  Logger::set_level(options.verbosity);
  if (options.input_path.empty() || options.num_threads <= 0) {
    throw std::runtime_error(
        "Update requires an input and positive thread count.");
  }
  UpdateStaging staging;
  staging.target = resolve_update_target(options);
  const fs::path output_parent =
      fs::absolute(fs::path(staging.target.path)).parent_path();
  const UpgradeWorkspace workspace(prepare_work_parent(options, output_parent));
  UpgradeWorkspace output_workspace(output_parent);
  staging.snapshot = (workspace.path() / "source.sp").string();
  staging.candidate = (output_workspace.path() / "candidate.sp").string();

  throw_if_interrupted();
  staging.source_digest = sha256_file(options.input_path);
  fs::copy_file(options.input_path, staging.snapshot);
  if (sha256_file(staging.snapshot) != staging.source_digest ||
      sha256_file(options.input_path) != staging.source_digest) {
    throw std::runtime_error(
        "Source archive changed while taking an upgrade snapshot.");
  }
  UpgradeLayout source;
  inspect_upgrade_layout(staging.snapshot, source, false);
  const AccessionChanges accessions =
      options.accession_number
          ? scan_accessions(staging.snapshot, source, options.num_threads)
          : AccessionChanges{};
  const UpdatePlan plan =
      plan_update(options, source, force_format, !accessions.empty());
  apply_accession_changes(source, accessions);
  if (!plan.recompress) {
    if (note_needs_update(options, source) || !accessions.empty()) {
      publish_metadata_update(options, accessions, source, staging,
                              workspace.path(), output_workspace);
    } else {
      if (options.note) {
        verify_unchanged_note_archive(
            staging.snapshot, workspace.path() / "unchanged-note", source);
      }
      finish_without_changes(options, staging, output_workspace);
    }
    return;
  }
  if (options.audit) {
    audit_for_upgrade(staging.snapshot, options.num_threads, "Source");
  }
  {
    UpgradeLayout aligned_source;
    inspect_upgrade_layout(staging.snapshot, aligned_source, true);
  }
  const string_list staged = stage_paths(source, workspace.path(), "source-");
  const bool strip_streams = can_strip_streams(options, source, plan, staging);
  const bool requantize_quality = can_requantize_quality(options, source, plan);
  const bool selective = strip_streams || requantize_quality;
  const bool stream_records =
      selective && !source.manifest && source.reads.encoding.preserve_order &&
      !source.reads.encoding.fasta_mode &&
      (source.reads.read_info.archive_format_version ==
           ARCHIVE_FORMAT_VERSION_V2 ||
       (source.reads.read_info.archive_format_version ==
            ARCHIVE_FORMAT_VERSION_V3 &&
        read_files_from_tar_memory(staging.snapshot,
                                   {"format_1.bsc", "format_2.bsc"})
            .empty())) &&
      fs::file_size(staging.snapshot) <= kStreamingArchiveLimit;
  if (!stream_records) {
    decompress({staging.snapshot}, staged, options.num_threads,
               options.verbosity, true, true);
  }
  if (selective) {
    if (options.route_explicit) {
      std::cerr << "Warning: --compression-route has no effect on selective "
                   "updates.\n";
    }
    const ArchiveRewrite paths{
        .input = staging.snapshot,
        .output = staging.candidate,
        .directory = workspace.path() / "selective",
    };
    if (strip_streams) {
      rewrite_stripped_archive(paths, options, accessions, source);
    } else {
      rewrite_quality_archive(paths, options, accessions, source, plan.quality);
    }
  } else {
    const CompressOptions compression = make_compress_options(
        options, source, plan, staged, staging, workspace.path());
    compress(compression);
  }
  verify_updated_archive(options, source, plan, staged, staging,
                         workspace.path(), stream_records);
  publish_if_source_unchanged(options, staging, output_workspace);
  std::cout << "Update verified and published: " << staging.target.path << '\n';
}

} // namespace

void update(const UpdateOptions &options) { update_impl(options, false); }

void upgrade(const UpgradeOptions &options) {
  if (options.output_path.empty() ||
      normalized_path_key(options.input_path) ==
          normalized_path_key(options.output_path) ||
      paths_refer_to_same_file(options.input_path, options.output_path)) {
    throw std::runtime_error("Upgrade requires a separate output archive.");
  }
  UpdateOptions update_options;
  static_cast<UpgradeOptions &>(update_options) = options;
  update_options.format = true;
  update_options.audit = true;
  update_options.level_explicit = true;
  update_impl(update_options, true);
}

} // namespace spring
