// Declares the internal audit model shared by archive verification and reports.

#ifndef SPRING_ARCHIVE_AUDIT_INTERNAL_H_
#define SPRING_ARCHIVE_AUDIT_INTERNAL_H_

#include "archive_integrity.h"
#include "integrity_utils.h"
#include "params.h"
#include <array>
#include <cstdint>
#include <functional>
#include <string>

namespace spring {

struct reconstructed_stream_digests {
  std::array<std::uint32_t, 2> sequence{};
  std::array<std::uint32_t, 2> quality{};
  std::array<std::uint32_t, 2> id{};
};

struct audit_member_report {
  std::string label;
  archive_integrity_result container;
  bool decoded = false;
  bool is_alias_binding = false;
  bool alias_binding_verified = true;
  std::string alias_source;
  compression_params cp{};
  reconstructed_stream_digests actual_digests{};
  digest_verification_result verification{};
  bool text_format_mismatch = false;
};

struct audit_policy {
  bool warn_if_absent = true;
  bool throw_on_container_mismatch = true;
  bool require_alias_digests = true;
  int num_threads = 0;
};

struct audit_events {
  std::function<void(const archive_integrity_result &, bool grouped)>
      on_container;
  std::function<void(const audit_member_report &)> on_member;
};

void perform_audit_standard(const std::string &archive_path,
                            int num_threads = 0);
void audit_archive(const std::string &archive_path, const audit_policy &policy,
                   const audit_events &events);

} // namespace spring

#endif // SPRING_ARCHIVE_AUDIT_INTERNAL_H_
