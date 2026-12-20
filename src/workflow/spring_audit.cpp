// Implements the top-level archive audit workflows on top of the shared
// workflow helpers.

#include "archive_integrity.h"
#include "archive_record_reconstruction.h"
#include "bounded_access.h"
#include "common/bundle_manifest.h"
#include "fs_utils.h"
#include "integrity_utils.h"
#include "params.h"
#include "progress.h"
#include "workflow_internal.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

namespace spring {

namespace {

struct reconstructed_stream_digests {
  std::array<std::uint32_t, 2> sequence{};
  std::array<std::uint32_t, 2> quality{};
  std::array<std::uint32_t, 2> id{};
};

auto copy_digest_array(std::span<const std::uint32_t, 2> values)
    -> std::array<std::uint32_t, 2> {
  return {spring::at(values, 0), spring::at(values, 1)};
}

void fill_reconstructed_digests(const NullDecompressionSink &sink,
                                reconstructed_stream_digests &digests) {
  sink.get_digests({
      .sequence = digests.sequence,
      .quality = digests.quality,
      .id = digests.id,
  });
}

auto verify_sink_digests(const NullDecompressionSink &sink,
                         const compression_params &cp)
    -> digest_verification_result {
  const digest_channel_mask channels = digest_channels_for_archive(
      cp.encoding.preserve_order, cp.encoding.preserve_quality,
      cp.encoding.preserve_id, cp.quality.ill_bin_flag,
      cp.quality.bin_thr_flag);
  reconstructed_stream_digests digests;
  if (channels.any()) {
    fill_reconstructed_digests(sink, digests);
  }
  return verify_reconstructed_digests(
      channels, cp.read_info.digests_present, cp.encoding.paired_end,
      digest_comparison{
          .stored =
              {
                  .sequence = cp.read_info.sequence_crc,
                  .quality = cp.read_info.quality_crc,
                  .id = cp.read_info.id_crc,
              },
          .actual =
              {
                  .sequence = digests.sequence,
                  .quality = digests.quality,
                  .id = digests.id,
              },
      });
}

void report_digest_mismatches(const compression_params &cp,
                              const reconstructed_stream_digests &digests,
                              const lossless_digest_check &check) {
  const std::array<std::uint32_t, 2> expected_sequence =
      copy_digest_array(cp.read_info.sequence_crc);
  const std::array<std::uint32_t, 2> expected_quality =
      copy_digest_array(cp.read_info.quality_crc);
  const std::array<std::uint32_t, 2> expected_id =
      copy_digest_array(cp.read_info.id_crc);
  for (int stream_index = 0; stream_index < check.stream_count;
       ++stream_index) {
    const auto index = static_cast<std::size_t>(stream_index);
    if (spring::at(check.sequence_mismatch, index)) {
      Logger::log_error(
          "Stream " + std::to_string(stream_index + 1) +
          " sequence digest mismatch: expected=" +
          std::to_string(expected_sequence.at(index)) +
          " actual=" + std::to_string(digests.sequence.at(index)));
      std::cerr << "Stream " << (stream_index + 1)
                << " sequence digest mismatch!\n";
    }
    if (spring::at(check.quality_mismatch, index)) {
      Logger::log_error("Stream " + std::to_string(stream_index + 1) +
                        " quality digest mismatch: expected=" +
                        std::to_string(expected_quality.at(index)) +
                        " actual=" + std::to_string(digests.quality.at(index)));
      std::cerr << "Stream " << (stream_index + 1)
                << " quality digest mismatch!\n";
    }
    if (spring::at(check.id_mismatch, index)) {
      Logger::log_error("Stream " + std::to_string(stream_index + 1) +
                        " ID digest mismatch: expected=" +
                        std::to_string(expected_id.at(index)) +
                        " actual=" + std::to_string(digests.id.at(index)));
      std::cerr << "Stream " << (stream_index + 1) << " ID digest mismatch!\n";
    }
  }
}

void finish_audit_digest_outcome(std::string_view archive_label,
                                 const compression_params &cp,
                                 const NullDecompressionSink &sink,
                                 const digest_verification_result &result) {
  const std::string label(archive_label);
  switch (result.status) {
  case digest_check_status::verified:
    std::cout << "Audit verified digests: " << label << " is valid.\n";
    return;
  case digest_check_status::skipped_lossy:
    std::cout << "Audit completed (digest check skipped: no verifiable "
                 "channels, e.g. order stripped): "
              << label << '\n';
    return;
  case digest_check_status::skipped_no_digests:
    throw std::runtime_error("Audit failed: archive has verifiable channels "
                             "but no stored digests (" +
                             label + ").");
  case digest_check_status::mismatch: {
    reconstructed_stream_digests digests;
    fill_reconstructed_digests(sink, digests);
    report_digest_mismatches(cp, digests, result.check);
    throw std::runtime_error("Archive integrity audit failed!");
  }
  }
}

void perform_audit_standard_artifact(
    const decompression_archive_artifact &artifact,
    std::string_view archive_label) {
  const std::string label(archive_label);
  SPRING_LOG_DEBUG("Audit (standard) started for archive: " + label +
                   " (in-memory)");

  require_archive_integrity(artifact.files, label,
                            /*warn_if_absent=*/true);

  compression_params cp{};
  read_archive_compression_params(artifact, cp);
  const archive_decompression_plan decompression_plan =
      build_archive_decompression_plan(cp);
  ensure_archive_decompression_plan_supported(decompression_plan);

  NullDecompressionSink sink;
  sink.set_digest_length_framed(cp.read_info.digest_length_framed);
  execute_archive_decompression_plan(artifact, sink, cp, decompression_plan);

  const digest_verification_result result = verify_sink_digests(sink, cp);
  finish_audit_digest_outcome(label, cp, sink, result);
}

void perform_audit_standard_bytes(const std::string &archive_contents,
                                  std::string_view archive_label) {
  decompression_archive_artifact artifact;
  artifact.files = read_all_files_from_tar_bytes(archive_contents);
  artifact.scratch_dir.clear();
  perform_audit_standard_artifact(artifact, archive_label);
}

} // namespace

void perform_audit_standard(const std::string &archive_path) {
  decompression_archive_artifact artifact;
  artifact.files = read_all_files_from_tar_memory(archive_path);
  artifact.scratch_dir.clear();
  perform_audit_standard_artifact(artifact, archive_path);
}

void perform_audit(const std::string &archive_path) {
  SPRING_LOG_DEBUG("Audit started for archive: " + archive_path +
                   " (in-memory)");

  const std::unordered_map<std::string, std::string> top_level_files =
      read_all_files_from_tar_memory(archive_path);
  require_archive_integrity(top_level_files, archive_path,
                            /*warn_if_absent=*/true);
  const auto manifest_it = top_level_files.find(kBundleManifestName);
  if (manifest_it != top_level_files.end()) {
    const bundle_manifest manifest =
        read_bundle_manifest_from_string(manifest_it->second);

    const auto require_member =
        [&](const std::string &member_name) -> const std::string & {
      const auto member_it = top_level_files.find(member_name);
      if (member_it == top_level_files.end()) {
        throw std::runtime_error(
            "Grouped archive is missing required member: " + member_name);
      }
      return member_it->second;
    };

    const std::string &read_member = require_member(manifest.read_archive_name);
    perform_audit_standard_bytes(read_member, manifest.read_archive_name);
    if (manifest.has_r3) {
      if (!manifest.read3_alias_source.empty()) {
        verify_read3_alias_binding(manifest, read_member,
                                   /*require_digests=*/true);
        std::cout << "Audit verified aliased R3 binding to "
                  << manifest.read3_alias_source << ".\n";
      } else {
        perform_audit_standard_bytes(
            require_member(manifest.read3_archive_name),
            manifest.read3_archive_name);
      }
    }
    if (manifest.has_index) {
      perform_audit_standard_bytes(require_member(manifest.index_archive_name),
                                   manifest.index_archive_name);
    }

    std::cout << "Audit finished: all grouped archive members processed.\n";
    return;
  }

  decompression_archive_artifact artifact;
  artifact.files = top_level_files;
  artifact.scratch_dir.clear();
  perform_audit_standard_artifact(artifact, archive_path);
}

} // namespace spring
