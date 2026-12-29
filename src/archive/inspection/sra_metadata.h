#ifndef SPRING_SRA_METADATA_H_
#define SPRING_SRA_METADATA_H_

#include "common/sra_accessions.h"
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace spring {

inline constexpr std::array<std::string_view, 14> kSraMetadataFields = {
    "run_accession",     "library_strategy",     "library_source",
    "library_selection", "library_layout",       "experiment_title",
    "scientific_name",   "instrument_platform",  "instrument_model",
    "sample_alias",      "sample_description",   "sample_title",
    "study_title",       "submission_accession",
};

// Text preview labels, in the same order as kSraMetadataFields.
inline constexpr std::array<std::string_view, kSraMetadataFields.size()>
    kSraMetadataLabels = {
        "Run Accession",     "Library Strategy",     "Library Source",
        "Library Selection", "Library Layout",       "Experiment Title",
        "Species",           "Sequencing Platform",  "Instrument Model",
        "Sample Alias",      "Sample Description",   "Sample Title",
        "Study Title",       "Submission Accession",
};

using sra_metadata_record = std::array<std::string, kSraMetadataFields.size()>;
using sra_metadata = std::vector<sra_metadata_record>;

auto parse_sra_metadata(std::string_view response, std::string_view accession)
    -> sra_metadata_record;
auto fetch_sra_metadata(const sra_accession_set &accessions) -> sra_metadata;

} // namespace spring

#endif // SPRING_SRA_METADATA_H_
