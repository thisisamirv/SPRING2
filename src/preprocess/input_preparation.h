// Declares the preprocessing stage that converts raw input reads into the
// temporary files consumed by Spring's reorder and encode passes.

#ifndef SPRING_INPUT_PREPARATION_H_
#define SPRING_INPUT_PREPARATION_H_

#include "io_utils.h"
#include "params.h"
#include "quality_id_reordering.h"
#include "read_reordering.h"
#include "sra_accessions.h"
#include "text_format.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace spring {

class ProgressBar;
struct compression_params;

struct input_detection_summary {
  uint32_t max_read_length = 0;
  std::array<bool, 2> use_crlf_by_stream = {false, false};
  // Line forms counted by startup sampling; they choose each stream's defaults.
  std::array<line_form_counts, 2> sampled_forms{};
  bool contains_non_acgtn_symbols = false;
  // Per-stream input forms the archive does not reproduce byte for byte,
  // observed while the records are ingested.
  std::array<fastq_format_notes, 2> format_notes{};
  uint64_t sampled_fragments = 0;
  sra_accession_set sra_accessions;

  [[nodiscard]] auto use_crlf() const -> bool {
    return use_crlf_by_stream.at(0) || use_crlf_by_stream.at(1);
  }

  [[nodiscard]] auto requires_long_mode() const -> bool {
    return max_read_length > MAX_READ_LEN || contains_non_acgtn_symbols;
  }
};

class preprocess_retry_exception : public std::runtime_error {
public:
  explicit preprocess_retry_exception(const input_detection_summary &summary);

  [[nodiscard]] auto updated_summary() const
      -> const input_detection_summary & {
    return updated_summary_;
  }

private:
  input_detection_summary updated_summary_;
};

struct preprocess_artifact {
  reorder_input_artifact reorder_inputs;
  post_encode_side_stream_artifact post_encode_side_streams;
  std::unordered_map<std::string, std::string> archive_members;
  std::filesystem::path disk_artifact_root;
  std::filesystem::path archive_members_disk_dir;
  std::filesystem::path side_stream_artifact_root;
};

// Normalize input reads into Spring's temporary block files and side streams.
auto preprocess(const std::string &infile_1, const std::string &infile_2,
                compression_params &cp, const bool &fasta_input,
                ProgressBar *progress = nullptr,
                const input_detection_summary *expected_summary = nullptr,
                const std::vector<std::string> *memory_inputs = nullptr,
                const std::filesystem::path &disk_artifact_dir = {})
    -> preprocess_artifact;

auto detect_input_properties(const std::string &infile_1,
                             const std::string &infile_2, bool paired_end,
                             bool fasta_input) -> input_detection_summary;

} // namespace spring

#endif // SPRING_INPUT_PREPARATION_H_
