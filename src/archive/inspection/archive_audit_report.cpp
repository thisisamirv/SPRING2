// Implements the `--preview --audit` verification report on top of the shared
// audit core: container integrity plus record-digest verification, as
// human-readable text or a JSON document, without writing any reconstructed
// output.

#include "archive_audit.h"
#include "archive_audit_internal.h"
#include "archive_integrity.h"
#include "archive_preview.h"
#include "integrity_utils.h"
#include "json_writer.h"
#include "params.h"
#include <cstddef>
#include <cstdint>
#include <exception>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace spring {

namespace {

constexpr int kJsonSchemaVersion = 1;

enum class channel_kind : std::uint8_t { sequence, quality, id };

struct audit_run {
  bool grouped = false;
  bool container_seen = false;
  archive_integrity_result container;
  std::vector<audit_member_report> members;
  std::string error;
};

[[nodiscard]] auto integrity_name(const archive_integrity_status status)
    -> std::string_view {
  switch (status) {
  case archive_integrity_status::verified:
    return "verified";
  case archive_integrity_status::skipped_absent:
    return "absent";
  case archive_integrity_status::mismatch:
    return "mismatch";
  }
  return "mismatch";
}

[[nodiscard]] auto channel_name(const channel_kind kind) -> std::string_view {
  switch (kind) {
  case channel_kind::sequence:
    return "sequence";
  case channel_kind::quality:
    return "quality";
  case channel_kind::id:
    return "ids";
  }
  return "sequence";
}

// Why a channel is excluded from digest comparison; empty when it is compared.
[[nodiscard]] auto skip_reason(const compression_params &cp,
                               const channel_kind kind) -> std::string_view {
  if (!cp.encoding.preserve_order) {
    return "order_not_preserved";
  }
  if (kind == channel_kind::quality) {
    if (!cp.encoding.preserve_quality) {
      return "quality_not_stored";
    }
    if (cp.quality.ill_bin_flag || cp.quality.bin_thr_flag) {
      return "quality_binned";
    }
  }
  if (kind == channel_kind::id && !cp.encoding.preserve_id) {
    return "ids_not_stored";
  }
  return {};
}

[[nodiscard]] auto channel_mismatch(const lossless_digest_check &check,
                                    const channel_kind kind,
                                    const std::size_t stream) -> bool {
  switch (kind) {
  case channel_kind::sequence:
    return check.sequence_mismatch.at(stream);
  case channel_kind::quality:
    return check.quality_mismatch.at(stream);
  case channel_kind::id:
    return check.id_mismatch.at(stream);
  }
  return false;
}

[[nodiscard]] auto member_status(const audit_member_report &member)
    -> std::string_view {
  if (member.is_alias_binding) {
    return "verified";
  }
  if (!member.decoded) {
    return "not_decoded";
  }
  if (member.text_format_mismatch) {
    return "failed";
  }
  switch (member.verification.status) {
  case digest_check_status::verified:
    return "verified";
  case digest_check_status::skipped_lossy:
  case digest_check_status::skipped_no_digests:
    return "skipped";
  case digest_check_status::mismatch:
    return "failed";
  }
  return "failed";
}

// Short explanation of why this member counts as failed, or empty.
[[nodiscard]] auto member_failure(const audit_member_report &member)
    -> std::string {
  if (member.container.status == archive_integrity_status::mismatch) {
    return "container integrity mismatch in " + member.label + ": " +
           member.container.detail;
  }
  if (!member.decoded && !member.is_alias_binding) {
    return member.label + " could not be decoded";
  }
  if (member.is_alias_binding) {
    return {};
  }
  if (member.text_format_mismatch) {
    return "original text formatting not reproduced in " + member.label;
  }
  if (member.verification.status == digest_check_status::mismatch) {
    return "record digest mismatch in " + member.label;
  }
  return {};
}

[[nodiscard]] auto overall_status(const audit_run &run) -> ArchiveAuditStatus {
  if (!run.error.empty() ||
      run.container.status == archive_integrity_status::mismatch) {
    return ArchiveAuditStatus::failed;
  }
  bool any_verified = false;
  bool missing_digests = false;
  for (const audit_member_report &member : run.members) {
    if (!member_failure(member).empty()) {
      return ArchiveAuditStatus::failed;
    }
    if (!member.is_alias_binding &&
        member.verification.status == digest_check_status::skipped_no_digests) {
      missing_digests = true;
    }
    if (member_status(member) == "verified") {
      any_verified = true;
    }
  }
  if (run.members.empty()) {
    return ArchiveAuditStatus::failed;
  }
  return any_verified && !missing_digests ? ArchiveAuditStatus::verified
                                          : ArchiveAuditStatus::skipped;
}

[[nodiscard]] auto status_name(const ArchiveAuditStatus status)
    -> std::string_view {
  switch (status) {
  case ArchiveAuditStatus::verified:
    return "verified";
  case ArchiveAuditStatus::skipped:
    return "skipped";
  case ArchiveAuditStatus::failed:
    return "failed";
  }
  return "failed";
}

[[nodiscard]] auto first_failure(const audit_run &run) -> std::string {
  if (!run.error.empty()) {
    return run.error;
  }
  if (run.container.status == archive_integrity_status::mismatch) {
    return "container integrity mismatch: " + run.container.detail;
  }
  for (const audit_member_report &member : run.members) {
    std::string failure = member_failure(member);
    if (!failure.empty()) {
      return failure;
    }
  }
  if (run.members.empty()) {
    return "no archive members were audited";
  }
  return {};
}

[[nodiscard]] auto run_audit(const std::string &archive_path,
                             const int num_threads) -> audit_run {
  audit_run run;
  audit_events events;
  events.on_container = [&](const archive_integrity_result &container,
                            const bool grouped) -> void {
    run.container = container;
    run.container_seen = true;
    run.grouped = grouped;
  };
  events.on_member = [&](const audit_member_report &member) -> void {
    run.members.push_back(member);
  };
  try {
    audit_archive(archive_path,
                  audit_policy{
                      .warn_if_absent = false,
                      .throw_on_container_mismatch = false,
                      .num_threads = num_threads,
                  },
                  events);
  } catch (const std::exception &error) {
    run.error = error.what();
  }
  return run;
}

void write_channel_json(json_writer &writer, const audit_member_report &member,
                        const channel_kind kind) {
  writer.key(channel_name(kind));
  writer.begin_object();
  const std::string_view reason = skip_reason(member.cp, kind);
  if (!reason.empty()) {
    writer.field("status", "not_checked");
    writer.field("reason", reason);
  } else if (member.verification.status ==
             digest_check_status::skipped_no_digests) {
    writer.field("status", "unverifiable");
    writer.field("reason", "no_stored_digests");
  } else {
    bool any_mismatch = false;
    for (int stream = 0; stream < member.verification.check.stream_count;
         ++stream) {
      any_mismatch =
          any_mismatch || channel_mismatch(member.verification.check, kind,
                                           static_cast<std::size_t>(stream));
    }
    writer.field("status", any_mismatch ? "mismatch" : "verified");
    writer.key("streams");
    writer.begin_array();
    for (int stream = 0; stream < member.verification.check.stream_count;
         ++stream) {
      writer.value(channel_mismatch(member.verification.check, kind,
                                    static_cast<std::size_t>(stream))
                       ? "mismatch"
                       : "match");
    }
    writer.end_array();
  }
  writer.end_object();
}

void write_member_json(json_writer &writer, const audit_member_report &member) {
  writer.begin_object();
  writer.field("name", member.label);
  writer.field("kind", member.is_alias_binding ? "aliased_lane" : "archive");
  writer.field("status", member_status(member));
  if (member.is_alias_binding) {
    writer.field("alias_of", member.alias_source);
    writer.end_object();
    return;
  }
  writer.field("container_integrity", integrity_name(member.container.status));
  if (!member.decoded) {
    writer.end_object();
    return;
  }
  writer.field("paired_end", member.cp.encoding.paired_end);
  writer.field("digests_stored", member.cp.read_info.digests_present);
  writer.key("channels");
  writer.begin_object();
  write_channel_json(writer, member, channel_kind::sequence);
  write_channel_json(writer, member, channel_kind::quality);
  write_channel_json(writer, member, channel_kind::id);
  writer.end_object();
  writer.end_object();
}

void write_audit_json(std::ostream &out, const std::string &archive_path,
                      const audit_run &run, const ArchiveAuditStatus status,
                      const archive_assay_result *assay) {
  json_writer writer(out);
  writer.begin_object();
  writer.field("schema_version", kJsonSchemaVersion);
  writer.field("command", "audit");
  writer.key("archive");
  writer.begin_object();
  writer.field("path", archive_path);
  writer.field("layout", run.grouped ? "grouped" : "standard");
  writer.end_object();
  writer.field("status", status_name(status));
  if (assay != nullptr) {
    writer.key("assay");
    writer.begin_object();
    writer.field("type", assay->type);
    if (assay->confidence.empty() || assay->confidence == "N/A") {
      writer.field_null("confidence");
    } else {
      writer.field("confidence", assay->confidence);
    }
    writer.field("source", assay->recorded ? "recorded" : "detected");
    writer.end_object();
  }
  if (run.container_seen) {
    writer.key("container");
    writer.begin_object();
    writer.field("integrity", integrity_name(run.container.status));
    writer.field("detail", run.container.detail);
    writer.end_object();
  } else {
    writer.field_null("container");
  }
  writer.key("members");
  writer.begin_array();
  for (const audit_member_report &member : run.members) {
    write_member_json(writer, member);
  }
  writer.end_array();
  const std::string failure = first_failure(run);
  if (status == ArchiveAuditStatus::failed && !failure.empty()) {
    writer.field("error", failure);
  } else {
    writer.field_null("error");
  }
  writer.end_object();
  writer.finish();
}

[[nodiscard]] auto describe_container(const archive_integrity_result &result)
    -> std::string {
  switch (result.status) {
  case archive_integrity_status::verified:
    return "verified (integrity.meta SHA-256)";
  case archive_integrity_status::skipped_absent:
    return "not verified (no integrity.meta; legacy archive)";
  case archive_integrity_status::mismatch:
    return "MISMATCH: " + result.detail;
  }
  return "unknown";
}

[[nodiscard]] auto describe_channel(const audit_member_report &member,
                                    const channel_kind kind) -> std::string {
  const std::string_view reason = skip_reason(member.cp, kind);
  if (!reason.empty()) {
    return "not checked (" + std::string(reason) + ")";
  }
  if (member.verification.status == digest_check_status::skipped_no_digests) {
    return "cannot verify (no stored digests)";
  }
  std::string mismatched;
  for (int stream = 0; stream < member.verification.check.stream_count;
       ++stream) {
    if (channel_mismatch(member.verification.check, kind,
                         static_cast<std::size_t>(stream))) {
      mismatched +=
          (mismatched.empty() ? "" : ", ") + std::to_string(stream + 1);
    }
  }
  if (!mismatched.empty()) {
    return "MISMATCH in stream " + mismatched;
  }
  return "verified (" + std::to_string(member.verification.check.stream_count) +
         (member.verification.check.stream_count == 1 ? " stream)"
                                                      : " streams)");
}

void write_member_text(std::ostream &out, const audit_member_report &member) {
  out << "Member: " << member.label << '\n';
  if (member.is_alias_binding) {
    out << "  aliased lane: verified against " << member.alias_source << '\n';
    return;
  }
  out << "  container integrity: " << describe_container(member.container)
      << '\n';
  if (!member.decoded) {
    out << "  not decoded\n";
    return;
  }
  for (const channel_kind kind :
       {channel_kind::sequence, channel_kind::quality, channel_kind::id}) {
    out << "  " << channel_name(kind) << ": " << describe_channel(member, kind)
        << '\n';
  }
}

void write_audit_text(std::ostream &out, const std::string &archive_path,
                      const audit_run &run, const ArchiveAuditStatus status,
                      const archive_assay_result *assay) {
  out << "Archive: " << archive_path << '\n';
  out << "Layout: " << (run.grouped ? "grouped" : "standard") << '\n';
  if (assay != nullptr) {
    out << "Assay Type: " << assay->type << " ("
        << (assay->recorded ? "recorded" : "detected");
    if (!assay->confidence.empty() && assay->confidence != "N/A") {
      out << ", " << assay->confidence;
    }
    out << ")\n";
  }
  if (run.container_seen) {
    out << "Container integrity: " << describe_container(run.container) << '\n';
  }
  for (const audit_member_report &member : run.members) {
    write_member_text(out, member);
  }
  switch (status) {
  case ArchiveAuditStatus::verified:
    out << "Result: VERIFIED - every verifiable channel matches its stored "
           "digest.\n";
    break;
  case ArchiveAuditStatus::skipped:
    out << "Result: SKIPPED - record digest verification is incomplete or "
           "unavailable; details and container integrity are reported above.\n";
    break;
  case ArchiveAuditStatus::failed:
    out << "Result: FAILED - " << first_failure(run) << '\n';
    break;
  }
}

} // namespace

auto report_archive_audit(const std::string &archive_path, std::ostream &out,
                          const bool json, const archive_assay_result *assay,
                          const int num_threads) -> ArchiveAuditStatus {
  const audit_run run = run_audit(archive_path, num_threads);
  const ArchiveAuditStatus status = overall_status(run);
  if (json) {
    write_audit_json(out, archive_path, run, status, assay);
  } else {
    write_audit_text(out, archive_path, run, status, assay);
  }
  out.flush();
  return status;
}

} // namespace spring
