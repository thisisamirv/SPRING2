// Declares assay detection interfaces used for startup sampling and
// automatic assay classification.

#ifndef SPRING_ASSAY_DETECTOR_H_
#define SPRING_ASSAY_DETECTOR_H_

#include "input_preparation.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {

// Defined in generated/reference_data.cpp: the zlib-compressed assay reference
// and the size of its uncompressed form.
[[nodiscard]] auto embedded_reference() -> std::span<const unsigned char>;
[[nodiscard]] auto embedded_reference_uncompressed_size() -> std::size_t;

struct AssayDetectionStats {
  // Fragments sampled (PE pair = 1).
  uint64_t total_reads = 0;
  uint64_t r1_C = 0, r1_T = 0, r1_G = 0, r1_A = 0;
  uint64_t r2_C = 0, r2_T = 0, r2_G = 0, r2_A = 0;
  uint64_t bisulfite_cg_pairs = 0;
  uint64_t bisulfite_gc_pairs = 0;
  std::vector<int> r1_lengths;
  std::vector<int> r2_lengths;
  std::vector<int> r3_lengths; // chemistry-only sample (not used for PE layout)
  // Per-lane signal counts (not fragments). Score with max_lane_signal_rate().
  uint64_t atac_adapters_r1 = 0;
  uint64_t atac_adapters_r2 = 0;
  uint64_t atac_adapters_r3 = 0;
  uint64_t poly_a_tails_r1 = 0;
  uint64_t poly_a_tails_r2 = 0;
  uint64_t poly_a_tails_r3 = 0;
  uint64_t rna_hits = 0;
  uint64_t atac_hits = 0;
  uint64_t intron_hits = 0;
  uint64_t total_sampled_kmers = 0;
  uint64_t rna_junction_reads_r1 = 0;
  uint64_t rna_junction_reads_r2 = 0;
  uint64_t rna_junction_reads_r3 = 0;
  uint64_t rna_junction_transcripts = 0;
  std::array<uint64_t, 3> rna_junction_transcripts_by_lane{};
  std::vector<std::pair<uint64_t, uint64_t>> r1_barcode_observations;
  uint64_t headers_with_cb_tag = 0;
  uint64_t headers_with_umi_tag = 0;
};

// Lanes with fewer sampled reads than this do not contribute to
// max_lane_signal_rate (avoids a single Tn5/poly-A hit on a 1-read R3
// scoring as rate 1.0).
inline constexpr size_t kMinLaneSamplesForSignalRate = 50;

// Max of per-lane hit rates so PE cannot exceed 1.0 (unlike hits/fragments),
// a signal on only one mate is preserved, and multiome R3 chemistry counts.
// Lanes below kMinLaneSamplesForSignalRate are ignored (rate 0).
[[nodiscard]] inline auto
max_lane_signal_rate(uint64_t r1_hits, uint64_t r2_hits, uint64_t r3_hits,
                     const AssayDetectionStats &stats) -> double {
  auto const rate = [](uint64_t hits, const std::vector<int> &lengths) {
    if (lengths.size() < kMinLaneSamplesForSignalRate) {
      return 0.0;
    }
    return static_cast<double>(hits) / static_cast<double>(lengths.size());
  };
  const double r1_rate = rate(r1_hits, stats.r1_lengths);
  const double r2_rate = rate(r2_hits, stats.r2_lengths);
  const double r3_rate = rate(r3_hits, stats.r3_lengths);
  return std::max({r1_rate, r2_rate, r3_rate});
}

struct AssayScoreBreakdown {
  double score = 0.0;
  std::vector<std::string> evidence;
};

struct BisulfiteDetectionScore {
  AssayScoreBreakdown breakdown;
  double c_ratio = 1.0;
  double g_ratio = 1.0;
  std::array<char, 2> depleted_base_by_stream{'N', 'N'};
};

struct SingleCellDetectionEvidence {
  bool is_single_cell = false;
  int indicator_count = 0;
  std::vector<std::string> evidence;
};

// Shared single-cell layout heuristic (explicit lanes, CB/UMI header tags,
// R1/R2 read-length asymmetry) used by AssayDetector during startup sampling.
[[nodiscard]] auto detect_single_cell_layout(const AssayDetectionStats &stats,
                                             bool explicit_sc_layout)
    -> SingleCellDetectionEvidence;

// Specialty assay with the highest score (>= min_score). On exact ties, prefer
// sequence evidence (atac, then rna) over composition (bisulfite). Returns
// nullptr when no specialty score clears min_score (caller treats as dna).
inline constexpr double kMinimumSpecialtyAssayScore = 20.0;

[[nodiscard]] auto pick_specialty_assay(
    double bisulfite_score, double atac_score, double rna_score,
    double min_score = kMinimumSpecialtyAssayScore) -> const char *;

class AssayDetector {
public:
  AssayDetector() = default;

  struct DetectionResult {
    std::string assay;
    std::string confidence;
    double c_ratio = 1.0;
    double g_ratio = 1.0;
    std::array<char, 2> depleted_base_by_stream{'N', 'N'};
  };

  struct StartupAnalysisResult {
    input_detection_summary input_summary;
    DetectionResult assay_result;
  };

  // Runs the 5-stage heuristic detection on the provided FASTQ or FASTA
  // inputs (format is sniffed from R1). Returns the predicted assay type.
  auto detect(const std::string &r1_path, const std::string &r2_path,
              const std::string &r3_path, const std::string &i1_path,
              const std::string &i2_path) -> DetectionResult;

  auto analyze_startup_sample(const std::string &r1_path,
                              const std::string &r2_path,
                              const std::string &r3_path,
                              const std::string &i1_path,
                              const std::string &i2_path, bool paired_end,
                              bool fasta_input,
                              bool adaptive_sampling = true,
                              bool window_fallback = true)
      -> StartupAnalysisResult;

private:
  enum class BlockID : uint8_t {
    NONE = 0,
    RNA_EXON = 1,
    ATAC_PROMOTER = 2,
    INTRON_CTRL = 3,
    GENOME_BACKBONE = 4,
    // Kmer seen under more than one specialty label — ignored when scoring.
    AMBIGUOUS = 5,
    RNA_JUNCTION = 6,
  };

  void load_reference();
  void add_junction_reference(const std::string &sequence,
                              std::uint64_t transcript);
  [[nodiscard]] auto evaluate_stages(const AssayDetectionStats &stats,
                                     bool explicit_sc_layout) const
      -> DetectionResult;

  void note_kmer_hits(AssayDetectionStats &stats, const std::string &seq,
                      std::uint8_t lane);

  void record_startup_sequence(AssayDetectionStats &stats,
                               input_detection_summary &summary,
                               const std::string &header,
                               const std::string &seq, std::uint8_t lane);

  [[nodiscard]] auto sample_fastq_mates(const std::string &read1_path,
                                        const std::string &read2_path,
                                        bool paired_end, bool adaptive_sampling,
                                        bool window_fallback, bool sample_to_limit,
                                        bool &stopped_for_target,
                                        std::vector<AssayDetectionStats> &windows,
                                        StartupAnalysisResult &result) -> bool;

  [[nodiscard]] auto sample_fasta_mates(const std::string &read1_path,
                                        const std::string &read2_path,
                                        bool paired_end, bool adaptive_sampling,
                                        bool window_fallback, bool sample_to_limit,
                                        bool &stopped_for_target,
                                        std::vector<AssayDetectionStats> &windows,
                                        StartupAnalysisResult &result) -> bool;

  void sample_grouped_r3(const std::string &read3_path, bool fasta_input,
                         bool window_fallback,
                         std::vector<AssayDetectionStats> &windows,
                         StartupAnalysisResult &result);

  std::unordered_map<uint64_t, BlockID> kmer_index_;
  std::unordered_map<uint64_t, uint64_t> junction_kmer_index_;
  bool reference_loaded_ = false;
  bool reference_load_attempted_ = false;
  static constexpr int kKmerSize = 17;
};

} // namespace spring

#endif // SPRING_ASSAY_DETECTOR_H_
