// Converts an archive through verified reconstructed records.

#include "archive_audit_internal.h"
#include "archive_decompression_plan.h"
#include "archive_integrity.h"
#include "archive_record_reconstruction.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "command_api.h"
#include "command_internal.h"
#include "fs_utils.h"
#include "integrity_utils.h"
#include "interrupt.h"
#include "params.h"
#include "progress.h"
#include "sha256.h"
#include "thread_pool.h"
#include "upgrade/workflow/upgrade_verification.h"

#include <array>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <new>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {
namespace {

namespace fs = std::filesystem;

class UpgradeWorkspace {
public:
  explicit UpgradeWorkspace(const fs::path &parent) {
    std::random_device random;
    for (unsigned int attempt = 0; attempt < 128; ++attempt) {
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
      if (!path_.empty()) {
        std::error_code ec;
        fs::remove_all(path_, ec);
        if (ec) {
          std::cerr << "Warning: cannot remove upgrade workspace '"
                    << path_.string() << "': " << ec.message() << '\n';
        }
      }
    } catch (const std::bad_alloc &) {
      static_cast<void>(
          std::fputs("Warning: cannot remove upgrade workspace.\n", stderr));
    } catch (const std::system_error &) {
      static_cast<void>(
          std::fputs("Warning: cannot remove upgrade workspace.\n", stderr));
    }
  }
  [[nodiscard]] auto path() const -> const fs::path & { return path_; }

private:
  fs::path path_;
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
  std::vector<UpgradeLane> lanes;
};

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
      .input_filename_1 = cp.read_info.input_filename_1,
      .input_filename_2 = cp.read_info.input_filename_2,
      .note = cp.read_info.note,
  };
}

auto inspect_upgrade_layout(const std::string &path) -> UpgradeLayout {
  UpgradeLayout layout;
  const auto top =
      read_files_from_tar_memory(path, {"cp.bin", kBundleManifestName});
  const auto bundle = top.find(kBundleManifestName);
  if (bundle == top.end()) {
    const auto cp = top.find("cp.bin");
    if (cp == top.end()) {
      throw std::runtime_error("Source archive has no compression metadata.");
    }
    layout.reads = params_from_bytes(cp->second);
    layout.lanes.push_back({
        .params = layout.reads,
        .source_name = layout.reads.read_info.input_filename_1,
    });
    if (layout.reads.encoding.paired_end) {
      layout.lanes.push_back({
          .params = layout.reads,
          .source_name = layout.reads.read_info.input_filename_2,
          .stream_index = 1,
      });
    }
    return layout;
  }

  layout.manifest = read_bundle_manifest_from_string(bundle->second);
  const bundle_manifest &manifest = *layout.manifest;
  std::unordered_map<std::string, std::vector<std::string>> targets;
  targets.emplace(manifest.read_archive_name,
                  std::vector<std::string>{"cp.bin"});
  if (manifest.has_r3 && manifest.read3_alias_source.empty()) {
    targets.emplace(manifest.read3_archive_name,
                    std::vector<std::string>{"cp.bin"});
  }
  if (manifest.has_index) {
    targets.emplace(manifest.index_archive_name,
                    std::vector<std::string>{"cp.bin"});
  }
  const auto members = read_files_from_nested_tars(path, {}, targets);
  const auto read_member = [&](const std::string &name) -> compression_params {
    const auto found = members.find(name + "/cp.bin");
    if (found == members.end()) {
      throw std::runtime_error("Grouped archive is missing metadata for " +
                               name);
    }
    return params_from_bytes(found->second);
  };
  layout.reads = read_member(manifest.read_archive_name);
  if (!layout.reads.encoding.paired_end) {
    throw std::runtime_error("Grouped archive requires paired primary reads.");
  }
  layout.lanes.push_back(
      {.params = layout.reads, .source_name = manifest.r1_name});
  layout.lanes.push_back({
      .params = layout.reads,
      .source_name = manifest.r2_name,
      .stream_index = 1,
  });
  if (manifest.has_r3) {
    if (manifest.read3_alias_source.empty()) {
      layout.read3 = read_member(manifest.read3_archive_name);
    } else {
      layout.read3 = layout.reads;
      const std::size_t stream = manifest.read3_alias_source == "R2" ? 1U : 0U;
      layout.read3->gzip.streams[0] =
          spring::at(layout.reads.gzip.streams, stream);
      layout.read3->encoding.paired_end = false;
      layout.read3->read_info.input_filename_1 = manifest.r3_name;
      layout.read3->read_info.input_filename_2.clear();
    }
    if (layout.read3->encoding.paired_end) {
      throw std::runtime_error("Grouped read3 member must be single-ended.");
    }
    layout.lanes.push_back(
        {.params = *layout.read3, .source_name = manifest.r3_name});
  }
  if (manifest.has_index) {
    layout.index = read_member(manifest.index_archive_name);
    if (layout.index->encoding.paired_end != manifest.has_i2) {
      throw std::runtime_error(
          "Grouped index metadata does not match its layout.");
    }
    layout.lanes.push_back(
        {.params = *layout.index, .source_name = manifest.i1_name});
    if (manifest.has_i2) {
      layout.lanes.push_back({
          .params = *layout.index,
          .source_name = manifest.i2_name,
          .stream_index = 1,
      });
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
  if (independently_ordered && !layout.reads.encoding.preserve_order &&
      ((layout.read3 && manifest.read3_alias_source.empty() &&
        layout.read3->encoding.preserve_order) ||
       (layout.index && layout.index->encoding.preserve_order))) {
    throw std::runtime_error(
        "Cannot upgrade grouped archive without losing independently "
        "preserved secondary lane order.");
  }
  if (!version.valid &&
      (!layout.reads.encoding.preserve_order ||
       (layout.read3 && !layout.read3->encoding.preserve_order) ||
       (layout.index && !layout.index->encoding.preserve_order))) {
    throw std::runtime_error("Cannot establish grouped lane alignment for an "
                             "unknown creator version.");
  }
  return layout;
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

void validate_output_metadata(const UpgradeLayout &source,
                              const UpgradeLayout &output) {
  if (source.lanes.size() != output.lanes.size() ||
      source.manifest.has_value() != output.manifest.has_value() ||
      source.reads.encoding.preserve_order !=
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
    if (before.params.encoding.preserve_id !=
            after.params.encoding.preserve_id ||
        before.params.encoding.preserve_quality !=
            after.params.encoding.preserve_quality ||
        before.params.encoding.fasta_mode != after.params.encoding.fasta_mode ||
        before.params.quality.ill_bin_flag !=
            after.params.quality.ill_bin_flag ||
        before.params.quality.bin_thr_flag !=
            after.params.quality.bin_thr_flag ||
        before.params.quality.bin_thr_thr != after.params.quality.bin_thr_thr ||
        before.params.quality.bin_thr_high !=
            after.params.quality.bin_thr_high ||
        before.params.quality.bin_thr_low != after.params.quality.bin_thr_low ||
        before.source_name != after.source_name ||
        before.params.read_info.input_filename_1 !=
            after.params.read_info.input_filename_1 ||
        before.params.read_info.input_filename_2 !=
            after.params.read_info.input_filename_2 ||
        before.params.read_info.note != after.params.read_info.note ||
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

} // namespace

void upgrade(const UpgradeOptions &options) {
  Logger::set_level(options.verbosity);
  if (options.input_path.empty() || options.output_path.empty() ||
      options.num_threads <= 0) {
    throw std::runtime_error(
        "Upgrade requires an input, output, and positive thread count.");
  }
  validate_output_targets(options.input_path, {options.output_path});
  std::error_code target_ec;
  if (fs::exists(fs::symlink_status(options.output_path, target_ec))) {
    throw std::runtime_error("Upgrade output already exists: " +
                             options.output_path);
  }
  if (target_ec && target_ec != std::errc::no_such_file_or_directory) {
    throw std::runtime_error("Cannot inspect upgrade output: " +
                             target_ec.message());
  }
  const fs::path output_parent =
      fs::absolute(fs::path(options.output_path)).parent_path();
  const fs::path work_parent =
      options.temp_dir.empty() ? output_parent : fs::path(options.temp_dir);
  if (!options.temp_dir.empty()) {
    std::error_code ec;
    fs::create_directories(work_parent, ec);
    if (ec) {
      throw std::runtime_error("Cannot create upgrade temporary directory '" +
                               work_parent.string() + "': " + ec.message());
    }
  }
  const UpgradeWorkspace workspace(work_parent);
  const UpgradeWorkspace output_workspace(output_parent);
  const std::string snapshot = (workspace.path() / "source.sp").string();
  const std::string candidate =
      (output_workspace.path() / "candidate.sp").string();

  throw_if_interrupted();
  const auto source_digest = sha256_file(options.input_path);
  fs::copy_file(options.input_path, snapshot);
  if (sha256_file(snapshot) != source_digest ||
      sha256_file(options.input_path) != source_digest) {
    throw std::runtime_error(
        "Source archive changed while taking an upgrade snapshot.");
  }
  const UpgradeLayout source = inspect_upgrade_layout(snapshot);
  audit_for_upgrade(snapshot, options.num_threads, "Source");
  const string_list staged = stage_paths(source, workspace.path(), "source-");
  decompress({snapshot}, staged, options.num_threads, options.verbosity, true,
             true);

  CompressOptions compression;
  compression.input_paths.push_back(staged.at(0));
  if (source.reads.encoding.paired_end) {
    compression.input_paths.push_back(staged.at(1));
  }
  compression.output_paths = {candidate};
  compression.num_threads = options.num_threads;
  compression.strip_order = !source.reads.encoding.preserve_order;
  compression.strip_ids = !source.reads.encoding.preserve_id;
  compression.strip_quality = !source.reads.encoding.preserve_quality;
  compression.compression_level = options.compression_level;
  compression.verbosity = options.verbosity;
  compression.memory_cap_gb = options.memory_cap_gb;
  compression.compression_route = options.compression_route;
  compression.temp_dir = workspace.path().string();
  compression.source_metadata = metadata_from_params(source.reads);
  if (source.manifest) {
    const auto &manifest = *source.manifest;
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
    }
  }
  compress(compression);
  const UpgradeLayout upgraded = inspect_upgrade_layout(candidate);
  validate_output_metadata(source, upgraded);
  audit_for_upgrade(candidate, options.num_threads, "Output");
  const string_list decoded =
      stage_paths(upgraded, workspace.path(), "output-");
  decompress({candidate}, decoded, options.num_threads, options.verbosity, true,
             true);
  std::vector<UpgradeVerificationLane> lanes;
  for (std::size_t i = 0; i < source.lanes.size(); ++i) {
    const auto &cp = source.lanes.at(i).params;
    lanes.push_back({
        .source_path = staged.at(i),
        .candidate_path = decoded.at(i),
        .fasta = cp.encoding.fasta_mode,
        .preserve_id = cp.encoding.preserve_id,
        .preserve_quality = cp.encoding.preserve_quality,
    });
  }
  verify_upgrade_records(lanes, source.reads.encoding.preserve_order,
                         workspace.path());
  throw_if_interrupted();
  if (sha256_file(options.input_path) != source_digest) {
    throw std::runtime_error("Source archive changed during upgrade.");
  }
  std::error_code publish_ec;
  fs::create_hard_link(candidate, options.output_path, publish_ec);
  if (publish_ec) {
    throw std::runtime_error(
        "Cannot publish upgraded archive without replacing "
        "an existing file: " +
        publish_ec.message());
  }
  std::cout << "Upgrade verified and published: " << options.output_path
            << '\n';
}

} // namespace spring
