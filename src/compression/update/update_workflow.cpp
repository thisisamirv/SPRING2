// Converts an archive through verified reconstructed records.

#include "archive_audit_internal.h"
#include "archive_decompression_plan.h"
#include "archive_integrity.h"
#include "archive_record_reconstruction.h"
#include "archive_stream_reader.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "command_api.h"
#include "command_internal.h"
#include "common/sra_accessions.h"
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
#include <iterator>
#include <optional>
#include <random>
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

auto stage_tar_members(const std::string &archive, const fs::path &directory)
    -> std::vector<tar_archive_source> {
  fs::create_directories(directory);
  tar::Reader reader{tar::FromFile{archive}};
  tar::Entry entry;
  std::vector<tar_archive_source> sources;
  std::unordered_set<std::string> names;
  constexpr std::size_t kCopyBufferBytes = std::size_t{64} * 1024;
  std::array<char, kCopyBufferBytes> buffer{};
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
    static_cast<void>(resolve_archive_entry_disk_path(directory, entry.path));
    if (!names.insert(entry.path).second) {
      throw std::runtime_error("Duplicate archive member: " + entry.path);
    }
    const fs::path path = directory / std::to_string(sources.size());
    std::ofstream output(path, std::ios::binary);
    if (!output) {
      throw std::runtime_error("Cannot stage archive member: " + entry.path);
    }
    for (;;) {
      const auto count =
          reader.read_payload_chunk(buffer.data(), buffer.size());
      if (count == 0) {
        break;
      }
      output.write(buffer.data(), static_cast<std::streamsize>(count));
      if (!output) {
        throw std::runtime_error("Cannot write archive member: " + entry.path);
      }
    }
    output.close();
    if (!output) {
      throw std::runtime_error("Cannot close archive member: " + entry.path);
    }
    sources.push_back({
        .archive_path = entry.path,
        .disk_path = path.string(),
        .contents = {},
        .from_memory = false,
    });
  }
  return sources;
}

auto find_source(std::vector<tar_archive_source> &sources,
                 const std::string &name) -> tar_archive_source & {
  const auto source = std::ranges::find_if(
      sources, [&](const auto &item) { return item.archive_path == name; });
  if (source != sources.end()) {
    return *source;
  }
  throw std::runtime_error("Archive is missing member: " + name);
}

auto read_staged_member(const tar_archive_source &source) -> std::string {
  constexpr std::uintmax_t kMaxMetadataBytes =
      std::uintmax_t{16} * 1024U * 1024U;
  if (fs::file_size(source.disk_path) > kMaxMetadataBytes) {
    throw std::runtime_error("Archive metadata is too large: " +
                             source.archive_path);
  }
  std::ifstream input(source.disk_path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot read staged member: " +
                             source.archive_path);
  }
  std::string bytes{std::istreambuf_iterator<char>(input),
                    std::istreambuf_iterator<char>()};
  if (input.bad()) {
    throw std::runtime_error("Cannot read staged member: " +
                             source.archive_path);
  }
  return bytes;
}

auto verify_staged_manifest(std::vector<tar_archive_source> &sources) -> bool {
  for (const auto &source : sources) {
    if (source.archive_path != kIntegrityManifestName) {
      continue;
    }
    const auto manifest = parse_integrity_manifest(read_staged_member(source));
    if (manifest.members.size() + 1 != sources.size()) {
      throw std::runtime_error("Archive integrity member count differs.");
    }
    for (const auto &member : manifest.members) {
      const auto &staged = find_source(sources, member.path);
      if (sha256_file(staged.disk_path) != member.digest) {
        throw std::runtime_error("Archive integrity mismatch for " +
                                 member.path);
      }
    }
    return true;
  }
  return false;
}

struct ArchiveRewrite {
  std::string input;
  std::string output;
  fs::path directory;
};

// Restages an archive, applies `edit` to its members and writes the result with
// a refreshed integrity manifest.
template <typename Edit>
void rewrite_archive(const ArchiveRewrite &paths, const Edit &edit) {
  auto sources = stage_tar_members(paths.input, paths.directory);
  const bool has_integrity = verify_staged_manifest(sources);
  edit(sources);
  if (has_integrity) {
    append_integrity_manifest_to_sources(sources);
  }
  create_tar_archive_from_sources(paths.output, sources);
}

void replace_member_note(std::vector<tar_archive_source> &sources,
                         const std::string &note) {
  auto &source = find_source(sources, "cp.bin");
  const std::string bytes = read_staged_member(source);
  if (params_from_bytes(bytes).read_info.legacy_spring) {
    throw std::runtime_error(
        "Original SPRING archives require --format to store a note.");
  }
  source.contents = replace_compression_params_note(bytes, note);
  source.from_memory = true;
}

using AccessionChanges = std::unordered_map<std::string, sra_accession_set>;

void apply_member_metadata(std::vector<tar_archive_source> &sources,
                           const std::optional<std::string> &note,
                           const sra_accession_set *accessions) {
  if (note) {
    replace_member_note(sources, *note);
  }
  if (accessions == nullptr) {
    return;
  }
  const std::string name(kSraAccessionsMember);
  const auto found =
      std::ranges::find(sources, name, &tar_archive_source::archive_path);
  if (found == sources.end()) {
    sources.push_back({
        .archive_path = name,
        .disk_path = {},
        .contents = serialize_sra_accessions(*accessions),
        .from_memory = true,
    });
  } else {
    found->contents = serialize_sra_accessions(*accessions);
    found->from_memory = true;
  }
}

void rewrite_metadata_archive(const ArchiveRewrite &paths,
                              const std::optional<std::string> &note,
                              const AccessionChanges &accessions) {
  rewrite_archive(paths, [&](std::vector<tar_archive_source> &sources) {
    const bool grouped = std::ranges::any_of(sources, [](const auto &source) {
      return source.archive_path == kBundleManifestName;
    });
    if (!grouped) {
      const auto found = accessions.find("");
      apply_member_metadata(
          sources, note, found == accessions.end() ? nullptr : &found->second);
      return;
    }
    const auto manifest = read_bundle_manifest_from_string(
        read_staged_member(find_source(sources, kBundleManifestName)));
    std::vector<std::string> members{manifest.read_archive_name};
    if (manifest.has_r3 && manifest.read3_alias_source.empty()) {
      members.push_back(manifest.read3_archive_name);
    }
    if (manifest.has_index) {
      members.push_back(manifest.index_archive_name);
    }
    for (std::size_t index = 0; index < members.size(); ++index) {
      const auto found = accessions.find(members.at(index));
      if (!note && found == accessions.end()) {
        continue;
      }
      auto &source = find_source(sources, members.at(index));
      const ArchiveRewrite member{
          .input = source.disk_path,
          .output =
              (paths.directory / ("updated-" + std::to_string(index))).string(),
          .directory = paths.directory / ("nested-" + std::to_string(index)),
      };
      rewrite_archive(member, [&](std::vector<tar_archive_source> &nested) {
        apply_member_metadata(
            nested, note, found == accessions.end() ? nullptr : &found->second);
      });
      source.disk_path = member.output;
    }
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
           info.archive_format_version >= ARCHIVE_FORMAT_VERSION_V2 &&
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
    const bool note_changed =
        options.note &&
        std::ranges::any_of(source.lanes, [&](const auto &lane) {
          return lane.params.read_info.note != *options.note;
        });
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

// Handles requests that need neither recompression nor a note change.
void finish_without_changes(const UpdateOptions &options,
                            const UpdateStaging &staging,
                            UpgradeWorkspace &output_workspace) {
  const bool setting_requested =
      options.accession_number || has_compression_setting_request(options);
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
      options.note, accessions);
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

void verify_recompressed_archive(const UpdateOptions &options,
                                 const UpgradeLayout &source,
                                 const UpdatePlan &plan,
                                 const string_list &staged,
                                 const UpdateStaging &staging,
                                 const fs::path &work_dir) {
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
    if (options.note || !accessions.empty()) {
      publish_metadata_update(options, accessions, staging, workspace.path(),
                              output_workspace);
    } else {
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
  decompress({staging.snapshot}, staged, options.num_threads, options.verbosity,
             true, true);
  const CompressOptions compression = make_compress_options(
      options, source, plan, staged, staging, workspace.path());
  compress(compression);
  verify_recompressed_archive(options, source, plan, staged, staging,
                              workspace.path());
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
