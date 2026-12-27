// Declares archive preview entry points used by the CLI preview and audit
// mode dispatch.

#ifndef SPRING_ARCHIVE_PREVIEW_H_
#define SPRING_ARCHIVE_PREVIEW_H_

#include <iosfwd>
#include <string>

#include "common/sra_accessions.h"
#include "sra_metadata.h"

namespace spring {

inline constexpr int kPreviewJsonSchemaVersion = 2;

struct archive_assay_result {
  std::string type;
  std::string confidence;
  bool recorded = false;
};

auto inspect_archive_assay(const std::string &archive_path, int num_threads = 0)
    -> archive_assay_result;
auto read_preview_sra_accessions(const std::string &archive_path)
    -> sra_accession_set;
void preview(const std::string &archive_path,
             const archive_assay_result *assay = nullptr,
             const sra_metadata *metadata = nullptr);
void preview_json(const std::string &archive_path, std::ostream &out,
                  const archive_assay_result *assay = nullptr,
                  const sra_metadata *metadata = nullptr);

} // namespace spring

#endif // SPRING_ARCHIVE_PREVIEW_H_
