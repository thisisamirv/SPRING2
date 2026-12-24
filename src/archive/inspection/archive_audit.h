// Declares archive audit reporting entry points.

#ifndef SPRING_ARCHIVE_AUDIT_H_
#define SPRING_ARCHIVE_AUDIT_H_

#include <cstdint>
#include <iosfwd>
#include <string>

namespace spring {

enum class ArchiveAuditStatus : uint8_t {
  verified,
  skipped,
  failed,
};

auto report_archive_audit(const std::string &archive_path, std::ostream &out,
                          bool json) -> ArchiveAuditStatus;
void perform_audit(const std::string &archive_path);

} // namespace spring

#endif // SPRING_ARCHIVE_AUDIT_H_
