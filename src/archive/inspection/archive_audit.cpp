// Implements the top-level archive audit workflows on top of the shared
// workflow helpers.

#include "archive_audit.h"
#include "app/command_internal.h"
#include "archive_audit_internal.h"
#include "archive_integrity.h"
#include "archive_record_reconstruction.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "decompression/workflow/archive_decompression_plan.h"
#include "fs_utils.h"
#include "integrity_utils.h"
#include "params.h"
#include "progress.h"
#include "thread_pool.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace spring {

namespace {

auto copy_digest_array(std::span<const std::uint32_t, 2> values)
    -> std::array<std::uint32_t, 2> {
  return {spring::at(values, 0), spring::at(values, 1)};
}

void fill_reconstructed_digests(const NullDecompressionSink &sink,
                                // The sink writes into these arrays via spans.
                                // cppcheck-suppress constParameter
                                // cppcheck-suppress constParameterReference
                                reconstructed_stream_digests &digests) {
  sink.get_digests({
      .sequence = digests.sequence,
      .quality = digests.quality,
      .id = digests.id,
  });
}

auto verify_sink_digests(const NullDecompressionSink &sink,
                         const compression_params &cp,
                         reconstructed_stream_digests &digests)
    -> digest_verification_result {
  const digest_channel_mask channels = digest_channels_for_archive(
      cp.encoding.preserve_order, cp.encoding.preserve_quality,
      cp.encoding.preserve_id, cp.quality.ill_bin_flag,
      cp.quality.bin_thr_flag);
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

void print_audit_member(const audit_member_report &report) {
  if (report.is_alias_binding) {
    std::cout << "Audit verified aliased R3 binding to " << report.alias_source
              << ".\n";
    return;
  }
  const std::string &label = report.label;
  if (report.text_format_mismatch) {
    throw std::runtime_error(
        "Audit failed: original text formatting was not reproduced (" + label +
        ").");
  }
  switch (report.verification.status) {
  case digest_check_status::verified:
    std::cout << "Audit verified digests: " << label << " is valid.\n";
    return;
  case digest_check_status::skipped_lossy:
    std::cout << "Audit completed (digest check skipped: no verifiable "
                 "channels, e.g. order stripped): "
              << label << '\n';
    return;
  case digest_check_status::skipped_no_digests:
    std::cout << "Audit completed (digest check skipped: no stored digests): "
              << label << '\n';
    return;
  case digest_check_status::mismatch:
    report_digest_mismatches(report.cp, report.actual_digests,
                             report.verification.check);
    throw std::runtime_error("Archive integrity audit failed!");
  }
}

auto check_container_integrity(
    const std::unordered_map<std::string, std::string> &files,
    const std::string &label, const audit_policy &policy)
    -> archive_integrity_result {
  if (policy.throw_on_container_mismatch) {
    return require_archive_integrity_result(files, label, policy.warn_if_absent,
                                            policy.num_threads);
  }
  return verify_archive_integrity(files, policy.num_threads);
}

// precomputed_container lets callers that already verified the same file map
// (the outer archive of a non-grouped audit) avoid hashing it twice.
auto audit_standard_artifact(
    const decompression_archive_artifact &artifact,
    std::string_view archive_label, const audit_policy &policy,
    const archive_integrity_result *precomputed_container)
    -> audit_member_report {
  audit_member_report report;
  report.label = std::string(archive_label);
  SPRING_LOG_DEBUG("Audit (standard) started for archive: " + report.label +
                   " (in-memory)");

  report.container =
      precomputed_container != nullptr
          ? *precomputed_container
          : check_container_integrity(artifact.files, report.label, policy);
  if (report.container.status == archive_integrity_status::mismatch) {
    return report;
  }

  read_archive_compression_params(artifact, report.cp);
  const archive_decompression_plan decompression_plan =
      build_archive_decompression_plan(report.cp);
  ensure_archive_decompression_plan_supported(decompression_plan);

  NullDecompressionSink sink;
  sink.set_digest_length_framed(report.cp.read_info.digest_length_framed);
  SPRING_LOG_DEBUG("Audit decode thread limit: " +
                   std::to_string(policy.num_threads));
  execute_archive_decompression_plan(artifact, sink, report.cp,
                                     decompression_plan, policy.num_threads);

  report.decoded = true;
  report.verification =
      verify_sink_digests(sink, report.cp, report.actual_digests);
  report.text_format_mismatch = !sink.text_format_matches();
  return report;
}

auto audit_standard_bytes(const std::string &archive_contents,
                          std::string_view archive_label,
                          const audit_policy &policy) -> audit_member_report {
  decompression_archive_artifact artifact;
  artifact.files = read_all_files_from_tar_bytes(archive_contents);
  artifact.scratch_dir.clear();
  return audit_standard_artifact(artifact, archive_label, policy, nullptr);
}

} // namespace

void perform_audit_standard(const std::string &archive_path,
                            const int num_threads) {
  std::optional<ScopedParallelThreadBudget> budget;
  if (num_threads > 0) {
    budget.emplace(num_threads);
  }
  decompression_archive_artifact artifact;
  artifact.files = read_all_files_from_tar_memory(archive_path);
  artifact.scratch_dir.clear();
  print_audit_member(audit_standard_artifact(
      artifact, archive_path, audit_policy{.num_threads = num_threads},
      nullptr));
}

void audit_archive(const std::string &archive_path, const audit_policy &policy,
                   const audit_events &events) {
  std::optional<ScopedParallelThreadBudget> budget;
  if (policy.num_threads > 0) {
    budget.emplace(policy.num_threads);
  }
  SPRING_LOG_DEBUG("Audit started for archive: " + archive_path +
                   " (in-memory)");

  std::unordered_map<std::string, std::string> top_level_files =
      read_all_files_from_tar_memory(archive_path);
  const bool grouped = top_level_files.contains(kBundleManifestName);
  const archive_integrity_result container =
      check_container_integrity(top_level_files, archive_path, policy);
  if (events.on_container) {
    events.on_container(container, grouped);
  }
  if (container.status == archive_integrity_status::mismatch) {
    return;
  }

  const auto report_member = [&](const audit_member_report &report) -> bool {
    if (events.on_member) {
      events.on_member(report);
    }
    return report.decoded || report.is_alias_binding;
  };

  if (!grouped) {
    decompression_archive_artifact artifact;
    artifact.files = std::move(top_level_files);
    artifact.scratch_dir.clear();
    report_member(
        audit_standard_artifact(artifact, archive_path, policy, &container));
    return;
  }

  const bundle_manifest manifest =
      read_bundle_manifest_from_string(top_level_files.at(kBundleManifestName));

  const auto require_member =
      [&](const std::string &member_name) -> const std::string & {
    const auto member_it = top_level_files.find(member_name);
    if (member_it == top_level_files.end()) {
      throw std::runtime_error("Grouped archive is missing required member: " +
                               member_name);
    }
    return member_it->second;
  };

  const std::string &read_member = require_member(manifest.read_archive_name);
  if (!report_member(audit_standard_bytes(
          read_member, manifest.read_archive_name, policy))) {
    return;
  }
  if (manifest.has_r3) {
    if (!manifest.read3_alias_source.empty()) {
      verify_read3_alias_binding(manifest, read_member,
                                 policy.require_alias_digests);
      audit_member_report alias;
      alias.label = manifest.r3_name;
      alias.is_alias_binding = true;
      alias.alias_binding_verified = manifest.read3_alias_digests_present;
      alias.alias_source = manifest.read3_alias_source;
      report_member(alias);
    } else if (!report_member(audit_standard_bytes(
                   require_member(manifest.read3_archive_name),
                   manifest.read3_archive_name, policy))) {
      return;
    }
  }
  if (manifest.has_index) {
    report_member(
        audit_standard_bytes(require_member(manifest.index_archive_name),
                             manifest.index_archive_name, policy));
  }
}

void perform_audit(const std::string &archive_path, const int num_threads) {
  bool grouped = false;
  audit_events events;
  events.on_container = [&](const archive_integrity_result &,
                            bool is_grouped) -> void { grouped = is_grouped; };
  events.on_member = print_audit_member;
  audit_archive(archive_path, audit_policy{.num_threads = num_threads}, events);
  if (grouped) {
    std::cout << "Audit finished: all grouped archive members processed.\n";
  }
}

} // namespace spring
