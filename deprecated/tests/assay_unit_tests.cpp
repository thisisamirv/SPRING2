// Merged unit tests. Sources: assay_detector_unit_tests.cpp,
// assay_detector_real_data_unit_tests.cpp, assay_atac_strip_unit_tests.cpp,
// assay_bisulfite_unit_tests.cpp, assay_sc_rna_cb_strip_unit_tests.cpp
#include "../support/doctest.h"
#include "assay_atac.h"
#include "assay_bisulfite.h"
#include "assay_detector.h"
#include "assay_rna.h"
#include "assay_sc_atac.h"
#include "assay_sc_rna.h"
#include "params.h"
#include "rna_segment_dictionary.h"
#include "rna_split_reference.h"
#include "rna_stream_codecs.h"
#include "rna_tail_sparse.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <ostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>

// --- from assay_detector_unit_tests.cpp ---

using spring::append_grouped_sc_rna_index_suffix_to_id;
using spring::apply_bisulfite_auto_config;
using spring::AssayDetectionStats;
using spring::AssayDetector;
using spring::AtacAdapterStripSample;
using spring::compression_params;
using spring::detect_and_strip_rna_tail;
using spring::has_atac_adapter;
using spring::has_poly_a_tail;
using spring::kAtacAdapterStripMinSampleReads;
using spring::kMinLaneSamplesForSignalRate;
using spring::max_lane_signal_rate;
using spring::note_bisulfite_pair;
using spring::pick_specialty_assay;
using spring::score_atac_assay;
using spring::score_bisulfite_assay;
using spring::score_rna_assay;
using spring::should_consider_atac_adapter_stripping;
using spring::should_enable_rna_tail_stripping;
using spring::should_enable_sc_rna_cb_prefix_stripping;
using spring::strip_grouped_sc_rna_index_suffix_from_id;
using spring::update_atac_adapter_strip_sample;

namespace {

// Literal test data exposes assay decision thresholds and boundary values.
// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
constexpr double kTiedAtacScore = 80.0;
constexpr double kTiedRnaScore = 40.0;
constexpr double kDominantBisulfiteScore = 90.0;
constexpr double kLowSpecialtyScore = 10.0;
constexpr int kStartupTotalReads = 12050;
constexpr int kStartupFragmentCap = 10000;
constexpr int kShortSampleLength = 80;
constexpr int kLongSampleLength = 700;
constexpr int kDetectorSampleReads = 100;
constexpr int kBisulfiteSampleReads = 1001;

struct sampling_fastq_spec {
  int total_reads = 0;
  int short_reads = 0;
  int short_len = 0;
  int long_len = 0;
};

TEST_CASE("Specialty assay ties prefer ATAC/RNA over bisulfite") {
  CHECK(std::string(pick_specialty_assay(kTiedAtacScore, kTiedAtacScore,
                                         kTiedRnaScore)) == "atac");
  CHECK(std::string(pick_specialty_assay(kTiedAtacScore, kTiedRnaScore,
                                         kTiedAtacScore)) == "rna");
  CHECK(std::string(pick_specialty_assay(kTiedAtacScore, kTiedRnaScore,
                                         kTiedRnaScore)) == "bisulfite");
  CHECK(std::string(pick_specialty_assay(kDominantBisulfiteScore,
                                         kTiedAtacScore, kTiedAtacScore)) ==
        "bisulfite");
  CHECK(pick_specialty_assay(kLowSpecialtyScore, kLowSpecialtyScore,
                             kLowSpecialtyScore) == nullptr);
}

auto create_sampling_fastq(const std::string &path,
                           const sampling_fastq_spec &spec) -> void {
  std::ofstream out(path, std::ios::binary);
  static constexpr std::array<char, 4> kBaseCycle{'A', 'C', 'G', 'T'};
  for (int i = 0; i < spec.total_reads; ++i) {
    const int read_len = i < spec.short_reads ? spec.short_len : spec.long_len;
    std::string read;
    read.reserve(static_cast<size_t>(read_len));
    for (int j = 0; j < read_len; ++j) {
      const auto base_index = static_cast<size_t>((i + j) % 4);
      read.push_back(kBaseCycle.at(base_index));
    }
    out << "@sample_" << i << "\n";
    out << read << "\n";
    out << "+\n";
    out << std::string(static_cast<size_t>(read_len), 'I') << "\n";
  }
}

auto write_sampling_fastq_records(std::ostream &out, const std::string &seq,
                                  int count) -> void {
  const std::string record =
      "@sample\n" + seq + "\n+\n" + std::string(seq.size(), 'I') + "\n";
  for (int i = 0; i < count; ++i) {
    out << record;
  }
}

TEST_CASE("Non-window startup sampling stops at 10,000 fragments") {
  AssayDetector detector;
  const std::string test_fq = "test_startup_sample_limit.fq";
  create_sampling_fastq(test_fq, {
                                     .total_reads = kStartupTotalReads,
                                     .short_reads = kStartupFragmentCap,
                                     .short_len = kShortSampleLength,
                                     .long_len = kLongSampleLength,
                                 });

  const AssayDetector::StartupAnalysisResult res =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false,
                                      true, false);
  CHECK(res.input_summary.sampled_fragments ==
        static_cast<uint64_t>(kStartupFragmentCap));
  CHECK(res.input_summary.max_read_length ==
        static_cast<uint32_t>(kShortSampleLength));
  CHECK_FALSE(res.input_summary.requires_long_mode());

  std::filesystem::remove(test_fq);
}

TEST_CASE("Inconclusive automatic samples extend beyond 10,000 usable reads") {
  const std::string test_fq = "test_inconclusive_startup.fq";
  create_sampling_fastq(test_fq, {
                                     .total_reads = kStartupTotalReads,
                                     .short_reads = kStartupFragmentCap,
                                     .short_len = kShortSampleLength,
                                     .long_len = kLongSampleLength,
                                 });
  AssayDetector detector;
  const auto res =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(res.input_summary.sampled_fragments ==
        static_cast<uint64_t>(kStartupTotalReads));
  CHECK(res.input_summary.max_read_length ==
        static_cast<uint32_t>(kLongSampleLength));
  std::filesystem::remove(test_fq);
}

TEST_CASE("Adaptive FASTQ sampling extends for sparse reads") {
  const std::string test_fq = "test_adaptive_startup.fq";
  std::ofstream out(test_fq, std::ios::binary);
  const std::string converted = "GTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTT";
  write_sampling_fastq_records(out, std::string(40, '.'), 10000);
  write_sampling_fastq_records(out, converted, 10001);
  out.close();

  AssayDetector detector;
  const auto adaptive =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(adaptive.input_summary.sampled_fragments == 20000);
  CHECK(adaptive.assay_result.assay == "bisulfite");

  const auto fixed = detector.analyze_startup_sample(test_fq, "", "", "", "",
                                                     false, false, false);
  CHECK(fixed.input_summary.sampled_fragments == 10000);
  CHECK(fixed.assay_result.assay == "dna");
  std::filesystem::remove(test_fq);
}

TEST_CASE("Adaptive FASTA sampling extends for sparse reads") {
  const std::string test_fa = "test_adaptive_startup.fa";
  std::ofstream out(test_fa, std::ios::binary);
  const std::string converted = "GTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTT";
  for (int i = 0; i < 10000; ++i) {
    out << ">sample\n" << std::string(40, 'N') << '\n';
  }
  for (int i = 0; i < 10001; ++i) {
    out << ">sample\n" << converted << '\n';
  }
  out.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(test_fa, "", "", "", "", false, true);
  CHECK(result.input_summary.sampled_fragments == 20000);
  CHECK(result.assay_result.assay == "bisulfite");
  std::filesystem::remove(test_fa);
}

TEST_CASE("Adaptive sampling accepts a usable short mate") {
  const std::string r1 = "test_adaptive_pair_R1.fq";
  const std::string r2 = "test_adaptive_pair_R2.fq";
  std::ofstream out1(r1, std::ios::binary);
  std::ofstream out2(r2, std::ios::binary);
  write_sampling_fastq_records(out1, std::string(40, 'N'), 10001);
  write_sampling_fastq_records(out2, "ACGTACGT", 10001);
  out1.close();
  out2.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(r1, r2, "", "", "", true, false);
  CHECK(result.input_summary.sampled_fragments == 10001);
  const auto fixed = detector.analyze_startup_sample(r1, r2, "", "", "", true,
                                                     false, true, false);
  CHECK(fixed.input_summary.sampled_fragments == 10000);
  std::filesystem::remove(r1);
  std::filesystem::remove(r2);
}

TEST_CASE("Grouped R3 sampling follows the extended primary sample") {
  const std::string r1 = "test_adaptive_grouped_R1.fq";
  const std::string r3 = "test_adaptive_grouped_R3.fq";
  std::ofstream out1(r1, std::ios::binary);
  std::ofstream out3(r3, std::ios::binary);
  write_sampling_fastq_records(out1, std::string(40, 'N'), 12000);
  write_sampling_fastq_records(out3, std::string(40, 'N'), 11000);
  write_sampling_fastq_records(out3, std::string(600, 'N'), 1);
  write_sampling_fastq_records(out3, std::string(40, 'N'), 999);
  write_sampling_fastq_records(out3, ".", 1);
  out1.close();
  out3.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(r1, "", r3, "", "", false, false);
  CHECK(result.input_summary.sampled_fragments == 12000);
  CHECK(result.input_summary.max_read_length == 600);
  CHECK_FALSE(result.input_summary.contains_non_acgtn_symbols);
  std::filesystem::remove(r1);
  std::filesystem::remove(r3);
}

TEST_CASE("Adaptive sampling stops at 250,000 sparse fragments") {
  const std::string test_fq = "test_adaptive_startup_cap.fq";
  std::ofstream out(test_fq, std::ios::binary);
  write_sampling_fastq_records(out, std::string(40, 'N'), 250001);
  out.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(result.input_summary.sampled_fragments == 250000);
  CHECK(result.assay_result.assay == "dna");
  std::filesystem::remove(test_fq);
}

TEST_CASE("Inconclusive usable samples stop at 250,000 fragments") {
  const std::string test_fq = "test_inconclusive_startup_cap.fq";
  std::ofstream out(test_fq, std::ios::binary);
  write_sampling_fastq_records(out, "ACGTACGTACGTACGTACGTACGTACGTACGTACGTACGT",
                               250001);
  out.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(result.input_summary.sampled_fragments == 250000);
  CHECK(result.assay_result.assay == "dna");
  std::filesystem::remove(test_fq);
}

TEST_CASE("Grouped R3 evidence prevents unnecessary resampling") {
  const std::string r1 = "test_decisive_grouped_R1.fq";
  const std::string r3 = "test_decisive_grouped_R3.fq";
  std::ofstream out1(r1, std::ios::binary);
  std::ofstream out3(r3, std::ios::binary);
  write_sampling_fastq_records(out1, "ACGTACGTACGTACGTACGTACGTACGTACGTACGTACGT",
                               10001);
  write_sampling_fastq_records(
      out3, "ACGTACGTACGTACGTACGT" + std::string(21, 'A'), 10001);
  out1.close();
  out3.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(r1, "", r3, "", "", false, false);
  CHECK(result.input_summary.sampled_fragments == 10000);
  CHECK(result.assay_result.assay == "sc-rna");
  std::filesystem::remove(r1);
  std::filesystem::remove(r3);
}

// The doctest assertions contribute to the reported complexity.
// NOLINTNEXTLINE(readability-function-cognitive-complexity)
TEST_CASE("Window fallback considers competing specialty assays") {
  const std::string test_fq = "test_window_assays.fq";
  const std::string balanced = "ACGT" + std::string(36, 'N');
  const std::string converted = "GTTT" + std::string(36, 'N');
  std::string rna(17, 'N');
  rna.append("CG");
  rna.append(21, 'A');
  int bisulfite_windows = 1;
  bool include_rna = false;
  std::string expected = "bisulfite";
  SUBCASE("One positive window") {}
  SUBCASE("Conflicting windows tie") {
    include_rna = true;
    expected = "dna";
  }
  SUBCASE("A plurality wins") {
    bisulfite_windows = 2;
    include_rna = true;
  }

  std::ofstream out(test_fq, std::ios::binary);
  for (int i = 0; i < bisulfite_windows; ++i) {
    write_sampling_fastq_records(out, converted, 25000);
  }
  if (include_rna) {
    write_sampling_fastq_records(out, rna, 500);
    write_sampling_fastq_records(out, balanced, 24500);
  }
  for (int i = bisulfite_windows + (include_rna ? 1 : 0); i < 10; ++i) {
    write_sampling_fastq_records(out, balanced, 25000);
  }
  out.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(result.input_summary.sampled_fragments == 250000);
  CHECK(result.assay_result.assay == expected);
  if (expected == "bisulfite") {
    CHECK(result.assay_result.confidence.find("low (25,000-fragment window") ==
          0);
    CHECK(result.assay_result.c_ratio > 0.15);
    CHECK(result.assay_result.depleted_base_by_stream.at(0) == 'N');
    compression_params cp{};
    apply_bisulfite_auto_config(cp, result.assay_result);
    CHECK(cp.encoding.bisulfite_ternary);
  } else {
    CHECK(result.assay_result.confidence.find("conflicting") !=
          std::string::npos);
  }

  std::filesystem::remove(test_fq);
}

TEST_CASE("Window fallback includes grouped R3 chemistry") {
  const std::string r1 = "test_window_grouped_R1.fq";
  const std::string r3 = "test_window_grouped_R3.fq";
  const std::string balanced = "ACGT" + std::string(36, 'N');
  std::string rna(17, 'N');
  rna.append("CG");
  rna.append(21, 'A');
  std::ofstream out1(r1, std::ios::binary);
  std::ofstream out3(r3, std::ios::binary);
  write_sampling_fastq_records(out1, balanced, 250000);
  write_sampling_fastq_records(out3, balanced, 25000);
  write_sampling_fastq_records(out3, rna, 500);
  write_sampling_fastq_records(out3, balanced, 224500);
  out1.close();
  out3.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(r1, "", r3, "", "", false, false);
  CHECK(result.input_summary.sampled_fragments == 250000);
  CHECK(result.assay_result.assay == "sc-rna");
  CHECK(result.assay_result.confidence.find("rna=1") != std::string::npos);
  std::filesystem::remove(r1);
  std::filesystem::remove(r3);
}

TEST_CASE("Window fallback works on FASTA") {
  const std::string test_fa = "test_window_assays.fa";
  const std::string balanced = "ACGT" + std::string(36, 'N');
  const std::string converted = "GTTT" + std::string(36, 'N');
  std::ofstream out(test_fa, std::ios::binary);
  for (int i = 0; i < 250000; ++i) {
    out << ">sample\n" << (i < 25000 ? converted : balanced) << '\n';
  }
  out.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(test_fa, "", "", "", "", false, true);
  CHECK(result.input_summary.sampled_fragments == 250000);
  CHECK(result.assay_result.assay == "bisulfite");
  CHECK(result.assay_result.confidence.find("bisulfite=1") !=
        std::string::npos);
  std::filesystem::remove(test_fa);
}

TEST_CASE("No reads parsed") {
  AssayDetector detector;
  const AssayDetector::DetectionResult res =
      detector.detect("", "", "", "", "");
  CHECK(res.assay == "dna");
  CHECK(res.confidence == "low (no reads parsed)");
}

TEST_CASE("Low-complexity k-mers do not obscure exon evidence") {
  const std::string test_fq = "test_low_complexity_kmers.fq";
  std::ofstream out(test_fq, std::ios::binary);
  write_sampling_fastq_records(out, "GTTGGCCTTGGGGTTCA", 100);
  write_sampling_fastq_records(out, "CCCCCCCCCTTTTTTTT", 100);
  out.close();

  AssayDetector detector;
  const auto result = detector.detect(test_fq, "", "", "", "");
  CHECK(result.assay == "rna");
  std::filesystem::remove(test_fq);
}

TEST_CASE("Inconclusive short reads receive denser reference sampling") {
  const std::string test_fq = "test_dense_short_kmers.fq";
  std::ofstream out(test_fq, std::ios::binary);
  const std::string read = "NGTTGGCCTTGGGGTTCAACGTACGT";
  write_sampling_fastq_records(out, read, 100);
  out.close();

  AssayDetector detector;
  const auto fixed = detector.analyze_startup_sample(test_fq, "", "", "", "",
                                                     false, false, false);
  CHECK(fixed.assay_result.assay == "dna");
  const auto adaptive =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(adaptive.input_summary.sampled_fragments == 100);
  CHECK(adaptive.assay_result.assay == "rna");
  std::filesystem::remove(test_fq);
}

TEST_CASE("Dense short-read k-mer support is counted per read") {
  const std::string test_fq = "test_dense_short_read_counts.fq";
  std::ofstream out(test_fq, std::ios::binary);
  write_sampling_fastq_records(out, "NTTCTATCACACCTCTGGGGAACCCC", 2);
  out.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(result.assay_result.assay == "dna");
  std::filesystem::remove(test_fq);
}

TEST_CASE("Dense short-read retry includes grouped FASTA R3") {
  const std::string r1 = "test_dense_short_R1.fa";
  const std::string r3 = "test_dense_short_R3.fa";
  std::ofstream out1(r1, std::ios::binary);
  std::ofstream out3(r3, std::ios::binary);
  for (int i = 0; i < 100; ++i) {
    out1 << ">sample\n" << std::string(26, 'N') << '\n';
    out3 << ">sample\nNGTTGGCCTTGGGGTTCAACGTACGT\n";
  }
  out1.close();
  out3.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(r1, "", r3, "", "", false, true);
  CHECK(result.input_summary.sampled_fragments == 100);
  CHECK(result.assay_result.assay == "sc-rna");
  std::filesystem::remove(r1);
  std::filesystem::remove(r3);
}

TEST_CASE("Junction scoring requires enough reads and multiple transcripts") {
  AssayDetectionStats stats;
  stats.r1_lengths.assign(10000, 75);
  stats.rna_junction_reads_r1 = 9;
  stats.rna_junction_transcripts = 3;
  CHECK(score_rna_assay(stats, false, false).score == 0.0);
  stats.rna_junction_reads_r1 = 10;
  stats.rna_junction_transcripts = 1;
  CHECK(score_rna_assay(stats, false, false).score == 0.0);
  stats.rna_junction_transcripts = 3;
  CHECK(score_rna_assay(stats, false, false).score > 0.0);
  stats.r1_lengths.assign(100000, 75);
  stats.r2_lengths.assign(100, 75);
  stats.rna_junction_reads_r2 = 9;
  CHECK(score_rna_assay(stats, false, false).score == 0.0);
}

TEST_CASE("Weak RNA signals require corroboration in the same lane") {
  AssayDetectionStats stats;
  stats.r1_lengths.assign(250000, 28);
  stats.r2_lengths.assign(250000, 90);
  stats.rna_junction_reads_r2 = 25;
  stats.rna_junction_transcripts = 3;
  stats.rna_junction_transcripts_by_lane.at(1) = 3;
  stats.poly_a_tails_r2 = 750;

  SUBCASE("combined support scores RNA") {
    const auto score = score_rna_assay(stats, false, false);
    CHECK(score.score > 0.0);
    REQUIRE(score.evidence.size() == 1);
    CHECK(score.evidence.front() == spring::kWeakCombinedRnaEvidence);
    return;
  }
  SUBCASE("too few junction reads") { stats.rna_junction_reads_r2 = 24; }
  SUBCASE("too few tails") { stats.poly_a_tails_r2 = 749; }
  SUBCASE("only one transcript") {
    stats.rna_junction_transcripts_by_lane.at(1) = 1;
  }
  SUBCASE("tails are on a different lane") {
    stats.poly_a_tails_r1 = stats.poly_a_tails_r2;
    stats.poly_a_tails_r2 = 0;
  }
  SUBCASE("transcript diversity is on a different lane") {
    stats.rna_junction_transcripts_by_lane.at(0) = 2;
    stats.rna_junction_transcripts_by_lane.at(1) = 1;
  }
  SUBCASE("bisulfite suppression applies") {
    CHECK(score_rna_assay(stats, false, true).score == 0.0);
    return;
  }
  CHECK(score_rna_assay(stats, false, false).score == 0.0);
}

TEST_CASE("Barcode layout needs diverse suffixes across many prefixes") {
  AssayDetectionStats stats;
  stats.total_reads = 1000;
  stats.r1_lengths.assign(1000, 28);
  for (std::uint64_t i = 0; i < 1000; ++i) {
    stats.r1_barcode_observations.emplace_back(i % 200, i / 200);
  }
  SUBCASE("diverse prefixes and suffixes") {
    CHECK(spring::detect_single_cell_layout(stats, false).is_single_cell);
    return;
  }
  SUBCASE("identical suffixes are PCR duplicates") {
    for (auto &observation : stats.r1_barcode_observations) {
      observation.second = 0;
    }
  }
  SUBCASE("too few distinct prefixes") {
    for (auto &observation : stats.r1_barcode_observations) {
      observation.first %= 5;
    }
  }
  SUBCASE("no repeated prefixes") {
    for (std::size_t i = 0; i < stats.r1_barcode_observations.size(); ++i) {
      stats.r1_barcode_observations.at(i).first = i;
    }
  }
  SUBCASE("eligible reads are a small minority of the sample") {
    stats.r1_lengths.assign(10000, 28);
  }
  CHECK_FALSE(spring::detect_single_cell_layout(stats, false).is_single_cell);
}

TEST_CASE("detect() sniffs FASTA and classifies poly-A tails") {
  AssayDetector detector;
  const std::string test_fa = "test_rna_detect.fa";
  std::ofstream out(test_fa);
  for (int i = 0; i < kDetectorSampleReads; ++i) {
    out << ">read" << i << "\n";
    out << "GCTAGCTAGCTAGCTAGCTAGCTAGCTAGCAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n";
  }
  out.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_fa, "", "", "", "");
  CHECK(res.assay == "rna");
  CHECK(res.confidence.find("poly-A/T tails") != std::string::npos);

  std::filesystem::remove(test_fa);
}

TEST_CASE("Test poly-A detection signature directly") {
  AssayDetector detector;
  const std::string test_fq = "test_sc_rna.fq";
  std::ofstream out(test_fq);
  for (int i = 0; i < kDetectorSampleReads; ++i) {
    out << "@read" << i << "\n";
    out << "GCTAGCTAGCTAGCTAGCTAGCTAGCTAGCAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n";
    out << "+\n";
    out << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
  }
  out.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_fq, "", "", "", "");
  CHECK(res.assay == "rna");
  CHECK(res.confidence.find("poly-A/T tails") != std::string::npos);

  std::filesystem::remove(test_fq);
}

TEST_CASE("Test ATAC Tn5 detection signature directly") {
  AssayDetector detector;
  const std::string test_fq = "test_sc_atac.fq";
  const std::string test_i1 = "test_sc_atac_I1.fq";
  std::ofstream out(test_fq);
  std::ofstream out_i1(test_i1);
  // Terminal mosaic-end overlap (matches strip); internal-only 12-mers must
  // not classify ATAC.
  for (int i = 0; i < kDetectorSampleReads; ++i) {
    out << "@read" << i << "\n";
    out << "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACTGTCTCTTATACACATCT\n";
    out << "+\n";
    out << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
    out_i1 << "@i1_" << i << "\n";
    out_i1 << "ACGTACGTACGTACGT\n";
    out_i1 << "+\n";
    out_i1 << "IIIIIIIIIIIIIIII\n";
  }
  out.close();
  out_i1.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_fq, "", "", test_i1, "");
  CHECK(res.assay == "sc-atac");
  CHECK(res.confidence.find("Tn5 adapters") != std::string::npos);
  CHECK(res.confidence.find("explicit lanes") != std::string::npos);

  std::filesystem::remove(test_fq);
  std::filesystem::remove(test_i1);
}

TEST_CASE("R3 CB header tags do not inflate sc CB fractions") {
  AssayDetector detector;
  const std::string test_r1 = "test_r3_cb_R1.fq";
  const std::string test_r2 = "test_r3_cb_R2.fq";
  const std::string test_r3 = "test_r3_cb_R3.fq";
  std::ofstream out_r1(test_r1);
  std::ofstream out_r2(test_r2);
  std::ofstream out_r3(test_r3);
  for (int i = 0; i < kDetectorSampleReads; ++i) {
    out_r1 << "@r1_" << i << "\n";
    out_r1 << "ACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGT\n";
    out_r1 << "+\n";
    out_r1 << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
    out_r2 << "@r2_" << i << "\n";
    out_r2 << "ACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGT\n";
    out_r2 << "+\n";
    out_r2 << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
    // CB tags on R3 must not count toward headers_with_cb_tag / total_reads.
    out_r3 << "@r3_" << i << " CB:Z:AAAAAAAAAAAAAAA\n";
    out_r3 << "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACTGTCTCTTATACACATCT\n";
    out_r3 << "+\n";
    out_r3 << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
  }
  out_r1.close();
  out_r2.close();
  out_r3.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_r1, test_r2, test_r3, "", "");
  CHECK(res.confidence.find("CB tags") == std::string::npos);

  std::filesystem::remove(test_r1);
  std::filesystem::remove(test_r2);
  std::filesystem::remove(test_r3);
}

TEST_CASE("Multiome R3 Tn5 chemistry influences base assay") {
  AssayDetector detector;
  const std::string test_r1 = "test_multiome_R1.fq";
  const std::string test_r2 = "test_multiome_R2.fq";
  const std::string test_r3 = "test_multiome_R3.fq";
  const std::string test_i1 = "test_multiome_I1.fq";
  std::ofstream out_r1(test_r1);
  std::ofstream out_r2(test_r2);
  std::ofstream out_r3(test_r3);
  std::ofstream out_i1(test_i1);
  for (int i = 0; i < kDetectorSampleReads; ++i) {
    out_r1 << "@r1_" << i << "\n";
    out_r1 << "ACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGT\n";
    out_r1 << "+\n";
    out_r1 << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
    out_r2 << "@r2_" << i << "\n";
    out_r2 << "ACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGT\n";
    out_r2 << "+\n";
    out_r2 << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
    out_r3 << "@r3_" << i << "\n";
    out_r3 << "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACTGTCTCTTATACACATCT\n";
    out_r3 << "+\n";
    out_r3 << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
    out_i1 << "@i1_" << i << "\n";
    out_i1 << "ACGTACGTACGTACGT\n";
    out_i1 << "+\n";
    out_i1 << "IIIIIIIIIIIIIIII\n";
  }
  out_r1.close();
  out_r2.close();
  out_r3.close();
  out_i1.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_r1, test_r2, test_r3, test_i1, "");
  CHECK(res.assay == "sc-atac");
  CHECK(res.confidence.find("Tn5 adapters") != std::string::npos);

  std::filesystem::remove(test_r1);
  std::filesystem::remove(test_r2);
  std::filesystem::remove(test_r3);
  std::filesystem::remove(test_i1);
}

TEST_CASE("Missing index path does not force sc-atac") {
  AssayDetector detector;
  const std::string test_fq = "test_atac_missing_i1.fq";
  std::ofstream out(test_fq);
  for (int i = 0; i < kDetectorSampleReads; ++i) {
    out << "@read" << i << "\n";
    out << "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACTGTCTCTTATACACATCT\n";
    out << "+\n";
    out << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
  }
  out.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_fq, "", "", "definitely_missing_i1.fq", "");
  CHECK(res.assay == "atac");
  CHECK(res.confidence.find("explicit lanes") == std::string::npos);

  std::filesystem::remove(test_fq);
}

TEST_CASE("Bulk DNA with real index lane stays dna not sc-dna") {
  AssayDetector detector;
  const std::string test_fq = "test_bulk_dna_with_i1.fq";
  const std::string test_i1 = "test_bulk_dna_I1.fq";
  std::ofstream out(test_fq);
  std::ofstream out_i1(test_i1);
  for (int i = 0; i < kDetectorSampleReads; ++i) {
    out << "@read" << i << "\n";
    out << "ACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGT\n";
    out << "+\n";
    out << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
    out_i1 << "@i1_" << i << "\n";
    out_i1 << "ACGTACGTACGTACGT\n";
    out_i1 << "+\n";
    out_i1 << "IIIIIIIIIIIIIIII\n";
  }
  out.close();
  out_i1.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_fq, "", "", test_i1, "");
  CHECK(res.assay == "dna");
  CHECK(res.assay != "sc-dna");
  CHECK(res.confidence.find("sc:") == std::string::npos);

  std::filesystem::remove(test_fq);
  std::filesystem::remove(test_i1);
}

TEST_CASE("Test Bisulfite signature directly") {
  AssayDetector detector;
  const std::string test_fq = "test_bisulfite.fq";
  std::ofstream out(test_fq);
  for (int i = 0; i < kBisulfiteSampleReads; ++i) {
    out << "@read" << i << "\n";
    out << "GTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTT\n";
    out << "+\n";
    out << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
  }
  out.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_fq, "", "", "", "");
  CHECK(res.assay == "bisulfite");
  CHECK(res.confidence.find("-depletion") != std::string::npos);
  CHECK(res.depleted_base_by_stream.at(0) == 'C');
  CHECK(res.depleted_base_by_stream.at(1) == 'C');

  std::filesystem::remove(test_fq);
}

TEST_CASE("Lowercase bisulfite FASTQ still detects C-depletion") {
  AssayDetector detector;
  const std::string test_fq = "test_bisulfite_lower.fq";
  std::ofstream out(test_fq);
  for (int i = 0; i < kDetectorSampleReads; ++i) {
    out << "@read" << i << "\n";
    out << "gtttgtttgtttgtttgtttgtttgtttgtttgtttgtttgtttgtttgtttgtttgttt\n";
    out << "+\n";
    out << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
  }
  out.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_fq, "", "", "", "");
  CHECK(res.assay == "bisulfite");
  CHECK(res.depleted_base_by_stream.at(0) == 'C');

  std::filesystem::remove(test_fq);
}

TEST_CASE("Small clear bisulfite library is not forced to dna") {
  AssayDetector detector;
  const std::string test_fq = "test_bisulfite_small.fq";
  std::ofstream out(test_fq);
  for (int i = 0; i < 40; ++i) {
    out << "@read" << i << "\n";
    out << "GTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTTGTTT\n";
    out << "+\n";
    out << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
  }
  out.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_fq, "", "", "", "");
  CHECK(res.assay == "bisulfite");
  CHECK(res.confidence.find("-depletion") != std::string::npos);

  std::filesystem::remove(test_fq);
}

TEST_CASE("Mixed-strand bisulfite survives adapter contamination") {
  const std::string r1 = "test_mixed_bisulfite_R1.fq";
  const std::string r2 = "test_mixed_bisulfite_R2.fq";
  const std::string i1 = "test_mixed_bisulfite_I1.fq";
  std::ofstream out_r1(r1);
  std::ofstream out_r2(r2);
  std::ofstream out_i1(i1);
  const std::string c_depleted = "GTTAGTTAGTTAGTTAGTTAGTTAGTTAGTTAGTTAGTTA";
  const std::string g_depleted = "CAATCAATCAATCAATCAATCAATCAATCAATCAATCAAT";
  const std::string adapter =
      "AGATCGGAAGAGCACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGT";
  for (int i = 0; i < 200; ++i) {
    const std::string seq1 = (i % 2 == 0 ? c_depleted : g_depleted) + adapter;
    const std::string seq2 = (i % 2 == 0 ? g_depleted : c_depleted) + adapter;
    out_r1 << "@read" << i << '\n'
           << seq1 << "\n+\n"
           << std::string(seq1.size(), 'I') << '\n';
    out_r2 << "@read" << i << '\n'
           << seq2 << "\n+\n"
           << std::string(seq2.size(), 'I') << '\n';
  }
  out_i1 << "@index\nACGT\n+\nIIII\n";
  out_r1.close();
  out_r2.close();
  out_i1.close();

  AssayDetector detector;
  const auto result = detector.detect(r1, r2, "", "", "");
  CHECK(result.assay == "bisulfite");
  CHECK(result.confidence.find("mixed-strand") != std::string::npos);
  CHECK(result.depleted_base_by_stream.at(0) == 'N');
  CHECK(result.depleted_base_by_stream.at(1) == 'N');
  compression_params cp{};
  apply_bisulfite_auto_config(cp, result);
  CHECK(cp.encoding.bisulfite_ternary);

  const auto grouped = detector.detect(r1, r2, "", i1, "");
  CHECK(grouped.assay == "sc-bisulfite");
  CHECK(grouped.confidence.find("explicit lanes") != std::string::npos);

  std::filesystem::remove(r1);
  std::filesystem::remove(r2);
  std::filesystem::remove(i1);
}

TEST_CASE("Mixed-strand evidence requires sufficient paired observations") {
  AssayDetectionStats stats;
  stats.total_reads = 199;
  stats.bisulfite_cg_pairs = 100;
  stats.bisulfite_gc_pairs = 99;
  CHECK(score_bisulfite_assay(stats).breakdown.score == 0.0);

  stats.total_reads = 200;
  stats.bisulfite_cg_pairs = 9;
  stats.bisulfite_gc_pairs = 100;
  CHECK(score_bisulfite_assay(stats).breakdown.score == 0.0);

  stats.total_reads = 1000;
  stats.bisulfite_cg_pairs = 49;
  stats.bisulfite_gc_pairs = 100;
  CHECK(score_bisulfite_assay(stats).breakdown.score == 0.0);

  stats.bisulfite_cg_pairs = 50;
  CHECK(score_bisulfite_assay(stats).breakdown.score >=
        spring::kMinimumSpecialtyAssayScore);
}

TEST_CASE("Mixed-strand evidence excludes low-complexity reads") {
  AssayDetectionStats stats;
  const std::string at_rich =
      "ATATATATATATATATATATATATATATATATATATATATATATATATATATATATATAT";
  for (int i = 0; i < 200; ++i) {
    note_bisulfite_pair(stats, std::string(60, 'A'), std::string(60, 'T'));
    note_bisulfite_pair(stats, at_rich, at_rich);
  }
  CHECK(stats.bisulfite_cg_pairs == 0);
  CHECK(stats.bisulfite_gc_pairs == 0);
}

TEST_CASE("Mixed-strand evidence still enables bisulfite encoding") {
  AssayDetectionStats stats;
  stats.total_reads = 200;
  stats.bisulfite_cg_pairs = 100;
  stats.bisulfite_gc_pairs = 100;
  stats.r1_T = stats.r2_T = 10000;
  stats.r1_G = stats.r2_G = 1000;
  const auto score = score_bisulfite_assay(stats);
  CHECK(score.depleted_base_by_stream.at(0) == 'N');
  CHECK(score.depleted_base_by_stream.at(1) == 'N');
  AssayDetector::DetectionResult detection;
  detection.assay = "bisulfite";
  detection.c_ratio = score.c_ratio;
  detection.g_ratio = score.g_ratio;
  detection.depleted_base_by_stream = score.depleted_base_by_stream;
  compression_params cp{};
  apply_bisulfite_auto_config(cp, detection);
  CHECK(cp.encoding.bisulfite_ternary);
}

TEST_CASE("Infer sc-Bisulfite from paired layout heuristic") {
  AssayDetector detector;
  const std::string test_r1 = "test_sc_bisulfite_R1.fq";
  const std::string test_r2 = "test_sc_bisulfite_R2.fq";
  std::ofstream out_r1(test_r1);
  std::ofstream out_r2(test_r2);

  for (int i = 0; i < kBisulfiteSampleReads; ++i) {
    out_r1 << "@read" << i << "\n";
    out_r1 << "GTTTGTTTGTTTGTTTGTTTGTTTGTTTGT\n";
    out_r1 << "+\n";
    out_r1 << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";

    out_r2 << "@read" << i << "\n";
    out_r2 << "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
              "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n";
    out_r2 << "+\n";
    out_r2 << "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII"
              "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n";
  }

  out_r1.close();
  out_r2.close();

  const AssayDetector::DetectionResult res =
      detector.detect(test_r1, test_r2, "", "", "");
  CHECK(res.assay == "sc-bisulfite");
  CHECK(res.confidence.find("-depletion") != std::string::npos);

  std::filesystem::remove(test_r1);
  std::filesystem::remove(test_r2);
}

} // namespace

// --- from assay_detector_real_data_unit_tests.cpp ---

namespace {

auto real_data_dir() -> std::string {
#ifdef UNIT_TEST_ASSET_DIR
  return (std::filesystem::path(UNIT_TEST_ASSET_DIR)).generic_string() + "/";
#else
  return "tests/data/";
#endif
}

auto assay_reference_path() -> std::string {
#ifdef UNIT_TEST_REFERENCE_DIR
  return (std::filesystem::path(UNIT_TEST_REFERENCE_DIR) /
          "ref_hg38_gencode49.fa")
      .generic_string();
#else
  return "data/assay-reference/ref_hg38_gencode49.fa";
#endif
}

void require_assay_reference() {
  const std::string ref_path = assay_reference_path();
  INFO("Missing assay reference FASTA: " << ref_path);
  REQUIRE(std::filesystem::exists(ref_path));
}

TEST_CASE("Testing AssayDetector with real bisulfite and RRBS data") {
  AssayDetector detector;
  const std::string data_dir = real_data_dir();
  require_assay_reference();

  SUBCASE("Detect Bisulfite (fixture_10)") {
    const std::string r1 = data_dir + "fixture_10_R1.fastq.gz";
    const std::string r2 = data_dir + "fixture_10_R2.fastq.gz";
    INFO("Missing bisulfite fixtures under " << data_dir);
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    const AssayDetector::DetectionResult res =
        detector.detect(r1, r2, "", "", "");
    CHECK(res.assay == "bisulfite");
    CHECK(res.confidence.find("-depletion") != std::string::npos);
  }

  SUBCASE("Detect bisulfite chemistry (fixture_13)") {
    const std::string r1 = data_dir + "fixture_13_R1.fastq.gz";
    const std::string r2 = data_dir + "fixture_13_R2.fastq.gz";
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    CHECK(detector.detect(r1, r2, "", "", "").assay == "bisulfite");
  }

  SUBCASE("Detect mixed-strand bisulfite (fixture_14)") {
    const std::string r1 = data_dir + "fixture_14_R1.fastq.gz";
    const std::string r2 = data_dir + "fixture_14_R2.fastq.gz";
    INFO("Missing mixed-strand bisulfite fixtures under " << data_dir);
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    const AssayDetector::DetectionResult res =
        detector.detect(r1, r2, "", "", "");
    CHECK(res.assay == "bisulfite");
    CHECK(res.confidence.find("mixed-strand") != std::string::npos);
    CHECK(res.depleted_base_by_stream.at(0) == 'N');
    CHECK(res.depleted_base_by_stream.at(1) == 'N');
  }

  SUBCASE("Bound sparse RRBS sampling (fixture_15)") {
    const std::string r1 = data_dir + "fixture_15.fastq.gz";
    REQUIRE(std::filesystem::exists(r1));
    const auto res =
        detector.analyze_startup_sample(r1, "", "", "", "", false, false);
    CHECK(res.input_summary.sampled_fragments == 250000);
    CHECK(res.assay_result.assay == "bisulfite");
    CHECK(res.assay_result.confidence.find("bisulfite=1") != std::string::npos);
    CHECK(res.assay_result.depleted_base_by_stream.at(0) == 'N');

    const auto pooled = detector.analyze_startup_sample(
        r1, "", "", "", "", false, false, true, false);
    CHECK(pooled.assay_result.assay == "dna");
  }
}

TEST_CASE("Testing AssayDetector with real RNA data") {
  AssayDetector detector;
  const std::string data_dir = real_data_dir();
  require_assay_reference();

  SUBCASE("Detect total RNA (fixture_16)") {
    const std::string r1 = data_dir + "fixture_16.fastq.gz";
    REQUIRE(std::filesystem::exists(r1));
    const auto res =
        detector.analyze_startup_sample(r1, "", "", "", "", false, false);
    CHECK(res.input_summary.sampled_fragments == 10000);
    CHECK(res.assay_result.assay == "rna");
    CHECK(res.assay_result.confidence.starts_with("medium"));
    CHECK(res.assay_result.confidence.find(
              "genome-screened splice junctions") != std::string::npos);
  }

  SUBCASE("Detect paired single-nucleus RNA (fixture_17)") {
    const std::string r1 = data_dir + "fixture_17_R1.fastq.gz";
    const std::string r2 = data_dir + "fixture_17_R2.fastq.gz";
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    const auto res =
        detector.analyze_startup_sample(r1, r2, "", "", "", true, false);
    CHECK(res.input_summary.sampled_fragments == 250000);
    CHECK(res.assay_result.assay == "sc-rna");
    CHECK(res.assay_result.confidence.starts_with("low"));
    CHECK(res.assay_result.confidence.find(spring::kWeakCombinedRnaEvidence) !=
          std::string::npos);
    CHECK(res.assay_result.confidence.find("barcode-like R1 prefixes") !=
          std::string::npos);
    compression_params cp{};
    cp.read_info.assay = res.assay_result.assay;
    cp.read_info.assay_confidence = res.assay_result.confidence;
    cp.encoding.cb_len = 16;
    cp.encoding.cb_len_was_explicit = true;
    cp.encoding.preserve_order = true;
    CHECK(should_enable_sc_rna_cb_prefix_stripping(cp));
    cp.encoding.preserve_order = false;
    CHECK(should_enable_rna_tail_stripping(cp));
  }

  SUBCASE("Barcode layout alone does not determine the assay (fixture_17)") {
    const std::string r1 = data_dir + "fixture_17_R1.fastq.gz";
    REQUIRE(std::filesystem::exists(r1));
    const auto res = detector.detect(r1, "", "", "", "");
    CHECK(res.assay == "dna");
    CHECK(res.confidence.find("barcode-like R1 prefixes") != std::string::npos);
  }
}

TEST_CASE("Testing AssayDetector with real ATAC data") {
  AssayDetector detector;
  const std::string data_dir = real_data_dir();
  require_assay_reference();

  SUBCASE("Detect bulk ATAC (fixture_18)") {
    const std::string r1 = data_dir + "fixture_18_R1.fastq.gz";
    const std::string r2 = data_dir + "fixture_18_R2.fastq.gz";
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    const auto res = detector.detect(r1, r2, "", "", "");
    CHECK(res.assay == "atac");
    CHECK(res.confidence.find("Tn5 adapters") != std::string::npos);
  }

  SUBCASE("Detect sc-ATAC (fixture_11)") {
    const std::string r1 = data_dir + "fixture_11_R1.fastq.gz";
    const std::string r2 = data_dir + "fixture_11_R2.fastq.gz";
    const std::string r3 = data_dir + "fixture_11_R3.fastq.gz";
    const std::string i1 = data_dir + "fixture_11_I1.fastq.gz";
    INFO("Missing sc-ATAC fixtures under " << data_dir);
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    REQUIRE(std::filesystem::exists(r3));
    REQUIRE(std::filesystem::exists(i1));
    const AssayDetector::DetectionResult res =
        detector.detect(r1, r2, r3, i1, "");
    CHECK(res.assay == "sc-atac");
    CHECK(res.confidence.find("Tn5 adapters") != std::string::npos);
  }

  SUBCASE("Detect sc-RNA (fixture_12)") {
    const std::string r1 = data_dir + "fixture_12_R1.fastq.gz";
    const std::string r2 = data_dir + "fixture_12_R2.fastq.gz";
    const std::string i1 = data_dir + "fixture_12_I1.fastq.gz";
    const std::string i2 = data_dir + "fixture_12_I2.fastq.gz";
    INFO("Missing sc-RNA fixtures under " << data_dir);
    REQUIRE(std::filesystem::exists(r1));
    REQUIRE(std::filesystem::exists(r2));
    REQUIRE(std::filesystem::exists(i1));
    REQUIRE(std::filesystem::exists(i2));
    const AssayDetector::DetectionResult res =
        detector.detect(r1, r2, "", i1, i2);
    CHECK(res.assay == "sc-rna");
    CHECK(res.confidence.find("poly-A/T tails") != std::string::npos);
  }
}

TEST_CASE("Testing AssayDetector with real DNA data") {
  AssayDetector detector;
  const std::string data_dir = real_data_dir();
  require_assay_reference();

  SUBCASE("Detect DNA (fixture_5)") {
    const std::string r1 = data_dir + "fixture_5.fastq.gz";
    INFO("Missing DNA fixture: " << r1);
    REQUIRE(std::filesystem::exists(r1));
    const AssayDetector::DetectionResult res =
        detector.detect(r1, "", "", "", "");
    CHECK(res.assay == "dna");
  }

  SUBCASE("Shortened DNA reads do not become ATAC") {
    std::ifstream input(data_dir + "fixture_4.fastq", std::ios::binary);
    REQUIRE(input.is_open());
    const std::string trimmed_path = "test_short_dna_fixture.fq";
    std::ofstream out(trimmed_path, std::ios::binary);
    std::string header;
    std::string sequence;
    std::string plus;
    std::string quality;
    while (std::getline(input, header) && std::getline(input, sequence) &&
           std::getline(input, plus) && std::getline(input, quality)) {
      out << header << '\n'
          << sequence.substr(0, 26) << '\n'
          << plus << '\n'
          << quality.substr(0, 26) << '\n';
    }
    out.close();
    CHECK(detector.detect(trimmed_path, "", "", "", "").assay == "dna");
    std::filesystem::remove(trimmed_path);
  }
}

} // namespace

// --- from assay_atac_strip_unit_tests.cpp ---

using spring::AssayDetectionStats;
using spring::AtacAdapterStripSample;
using spring::compression_params;
using spring::has_atac_adapter;
using spring::kAtacAdapterStripMinSampleReads;
using spring::score_atac_assay;
using spring::score_rna_assay;
using spring::should_consider_atac_adapter_stripping;
using spring::update_atac_adapter_strip_sample;

TEST_CASE("ATAC strip sample waits for min eligible reads before deciding") {
  constexpr uint32_t kPartialEligible = 100;
  constexpr uint64_t kPartialBases = 500;
  constexpr uint32_t kDecisionThreshold = 1000;
  constexpr uint32_t kEarlyEligible = 800;
  constexpr uint64_t kEarlyBases = 800;
  AtacAdapterStripSample sample;
  CHECK_FALSE(update_atac_adapter_strip_sample(
      sample, kPartialEligible, kPartialBases,
      /*end_of_input=*/false, kDecisionThreshold));
  CHECK_FALSE(sample.decided);
  CHECK(sample.eligible_reads == kPartialEligible);

  CHECK_FALSE(update_atac_adapter_strip_sample(sample, kPartialEligible, 0,
                                               /*end_of_input=*/false,
                                               kDecisionThreshold));
  CHECK_FALSE(sample.decided);
  CHECK(sample.eligible_reads == kPartialEligible + kPartialEligible);

  CHECK(update_atac_adapter_strip_sample(sample, kEarlyEligible, kEarlyBases,
                                         /*end_of_input=*/false,
                                         kDecisionThreshold));
  CHECK(sample.decided);
  CHECK(sample.active);
  CHECK(sample.eligible_reads == kDecisionThreshold);
}

TEST_CASE("ATAC strip sample ignores all-N steps until real eligible reads") {
  AtacAdapterStripSample sample;
  CHECK_FALSE(update_atac_adapter_strip_sample(sample, 0, 0,
                                               /*end_of_input=*/false));
  CHECK_FALSE(sample.decided);

  CHECK(update_atac_adapter_strip_sample(
      sample, kAtacAdapterStripMinSampleReads,
      static_cast<uint64_t>(kAtacAdapterStripMinSampleReads) * 2U,
      /*end_of_input=*/false));
  CHECK(sample.decided);
  CHECK(sample.active);
}

TEST_CASE("ATAC strip sample can disable on sparse evidence at EOF") {
  AtacAdapterStripSample sample;
  // Sparse: 14 bases on 1/64 reads ≈ 0.22 avg over the min sample window.
  const uint32_t eligible = kAtacAdapterStripMinSampleReads;
  const uint64_t stripped = (static_cast<uint64_t>(eligible) / 64U) * 14U;
  CHECK(update_atac_adapter_strip_sample(sample, eligible, stripped,
                                         /*end_of_input=*/true));
  CHECK(sample.decided);
  CHECK_FALSE(sample.active);
}

TEST_CASE("ATAC strip sample decides early on short/EOF step") {
  AtacAdapterStripSample sample;
  constexpr uint32_t kEofEligible = 50;
  constexpr uint64_t kEofStrippedBases =
      static_cast<uint64_t>(kEofEligible) * 12U;
  CHECK(update_atac_adapter_strip_sample(
      sample, kEofEligible, kEofStrippedBases,
      /*end_of_input=*/true, kAtacAdapterStripMinSampleReads));
  CHECK(sample.decided);
  CHECK(sample.active);
}

TEST_CASE("Auto medium-confidence ATAC arms stripping") {
  compression_params cp{};
  cp.read_info.assay = "atac";
  cp.read_info.assay_confidence = "medium";
  CHECK(should_consider_atac_adapter_stripping(cp, false, true));

  cp.read_info.assay_confidence = "high";
  CHECK(should_consider_atac_adapter_stripping(cp, false, true));

  cp.read_info.assay_confidence = "N/A";
  CHECK(should_consider_atac_adapter_stripping(cp, false, true));
}

TEST_CASE("ATAC adapter detection matches terminal strip, not internal kmers") {
  const std::string internal_only =
      "GCTAGCTAGCTCTGTCTCTTATAGCTAGCTAGCTAGCTAGCTAGCTAGCTAGCTAGCTAG";
  CHECK_FALSE(has_atac_adapter(internal_only));

  const std::string terminal =
      "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACTGTCTCTTATACACATCT";
  CHECK(has_atac_adapter(terminal));

  const std::string reverse_terminal =
      "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAGATGTGTATAAGAGACAG";
  CHECK(has_atac_adapter(reverse_terminal));

  const std::string lowercase_terminal =
      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaactgtctcttatacacatct";
  CHECK(has_atac_adapter(lowercase_terminal));
}

TEST_CASE("Full internal Tn5 motifs are weak supporting evidence") {
  CHECK(spring::has_full_atac_motif("ACctgtctcttatacacatctGG"));
  CHECK(spring::has_full_atac_motif("AGATGTGTATAAGAGACAGTT"));
  CHECK_FALSE(spring::has_full_atac_motif("ACCTGTCTCTTATACGG"));

  AssayDetectionStats stats;
  stats.r1_lengths.assign(25000, 26);
  stats.internal_atac_reads.at(0) = {1, 2};
  const auto weak = score_atac_assay(stats, false);
  CHECK(weak.score > 0.0);
  CHECK(weak.score < spring::kMinimumSpecialtyAssayScore);
  CHECK(pick_specialty_assay(0.0, weak.score, 0.0) == nullptr);
  stats.atac_hits = 9;
  stats.intron_hits = 3;
  stats.total_sampled_kmers = 100;
  const auto combined = score_atac_assay(stats, true);
  stats.internal_atac_reads.at(0).clear();
  CHECK(combined.score == score_atac_assay(stats, true).score + weak.score);
  stats.internal_atac_reads.at(0) = {1, 2};
  stats.r1_lengths.pop_back();
  CHECK(score_atac_assay(stats, false).score == 0.0);
  stats.r1_lengths.push_back(26);
  stats.internal_atac_reads.at(0).pop_back();
  CHECK(score_atac_assay(stats, false).score == 0.0);
}

TEST_CASE("Duplicate internal Tn5 reads cannot supply diverse evidence") {
  const std::string test_fq = "test_duplicate_internal_tn5.fq";
  std::ofstream out(test_fq, std::ios::binary);
  write_sampling_fastq_records(out, "ACCTGTCTCTTATACACATCTGG", 12500);
  write_sampling_fastq_records(out, "acctgtctcttatacacatctgg", 12501);
  out.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(result.assay_result.assay == "dna");
  CHECK(result.assay_result.confidence.find("internal Tn5") ==
        std::string::npos);
  std::filesystem::remove(test_fq);
}

TEST_CASE("Terminal Tn5 matches are not also internal evidence") {
  const std::string test_fq = "test_terminal_tn5_not_internal.fq";
  std::ofstream out(test_fq, std::ios::binary);
  write_sampling_fastq_records(out, "ACGTACGTACGTACGTACGTACGT", 24998);
  write_sampling_fastq_records(out, "AACTGTCTCTTATACACATCT", 1);
  write_sampling_fastq_records(out, "CCAGATGTGTATAAGAGACAG", 1);
  out.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(result.assay_result.assay == "dna");
  CHECK(result.assay_result.confidence.find("internal Tn5") ==
        std::string::npos);
  std::filesystem::remove(test_fq);
}

TEST_CASE(
    "Distinct internal Tn5 reads survive window merging but remain weak") {
  const std::string test_fq = "test_internal_tn5_windows.fq";
  std::ofstream out(test_fq, std::ios::binary);
  write_sampling_fastq_records(out, "ACCTGTCTCTTATACACATCTGG", 1);
  write_sampling_fastq_records(out, "ACGTACGTACGTACGTACGTACGT", 24999);
  write_sampling_fastq_records(out, "TCCTGTCTCTTATACACATCTGT", 1);
  out.close();

  AssayDetector detector;
  const auto result =
      detector.analyze_startup_sample(test_fq, "", "", "", "", false, false);
  CHECK(result.assay_result.assay == "dna");
  CHECK(result.assay_result.confidence.find("internal Tn5 motifs") !=
        std::string::npos);
  std::filesystem::remove(test_fq);
}

TEST_CASE("ATAC adapter-only read is not stripped to empty") {
  const std::string adapter_only = "CTGTCTCTTATACACATCT"; // 19-mer mosaic end
  CHECK_FALSE(has_atac_adapter(adapter_only));

  std::string read = adapter_only;
  auto len = static_cast<uint32_t>(read.size());
  const uint8_t info = spring::detect_atac_adapter_tail_info(read, len);
  CHECK(info == 0);
  spring::strip_atac_adapter_tail(read, len, info);
  CHECK(len == adapter_only.size());
  CHECK(read == adapter_only);

  // One residual base + full adapter: strip leaves the residual.
  std::string with_residual = "G";
  with_residual += adapter_only;
  len = static_cast<uint32_t>(with_residual.size());
  const uint8_t strip_info =
      spring::detect_atac_adapter_tail_info(with_residual, len);
  CHECK(strip_info != 0);
  spring::strip_atac_adapter_tail(with_residual, len, strip_info);
  CHECK(len == 1);
  CHECK(with_residual == "G");
}

TEST_CASE("PE ATAC adapter rate uses max per-mate rate not hits/fragments") {
  // Both mates at 5%: old hits/fragments = 10/100 = 10% (>5% → 90). Max mate
  // rate stays 5% (>1% → 70), matching SE at the same per-read rate.
  constexpr uint32_t kLaneReads = 100;
  constexpr uint32_t kMateLength = 50;
  constexpr double kFivePercentScore = 70.0;
  AssayDetectionStats pe;
  pe.total_reads = kLaneReads;
  pe.r1_lengths.assign(kLaneReads, kMateLength);
  pe.r2_lengths.assign(kLaneReads, kMateLength);
  pe.atac_adapters_r1 = 5;
  pe.atac_adapters_r2 = 5;
  const auto pe_score = score_atac_assay(pe, /*reference_loaded=*/false);
  CHECK(pe_score.score == kFivePercentScore);

  AssayDetectionStats se;
  se.total_reads = kLaneReads;
  se.r1_lengths.assign(kLaneReads, kMateLength);
  se.atac_adapters_r1 = 5;
  const auto se_score = score_atac_assay(se, /*reference_loaded=*/false);
  CHECK(se_score.score == pe_score.score);

  // R3-only adapters at 5% match SE/PE rate (multiome chemistry lane).
  AssayDetectionStats r3_only;
  r3_only.total_reads = kLaneReads;
  r3_only.r1_lengths.assign(kLaneReads, kMateLength);
  r3_only.r3_lengths.assign(kLaneReads, kMateLength);
  r3_only.atac_adapters_r3 = 5;
  CHECK(score_atac_assay(r3_only, false).score == pe_score.score);
}

TEST_CASE("Lane signal rate ignores undersampled lanes") {
  using spring::kMinLaneSamplesForSignalRate;
  using spring::max_lane_signal_rate;

  constexpr uint32_t kLaneReads = 100;
  constexpr uint32_t kMateLength = 50;
  constexpr double kFivePercent = 5.0;
  AssayDetectionStats tiny_r3;
  tiny_r3.total_reads = kLaneReads;
  tiny_r3.r1_lengths.assign(kLaneReads, kMateLength);
  tiny_r3.r3_lengths.assign(kMinLaneSamplesForSignalRate - 1, kMateLength);
  tiny_r3.atac_adapters_r3 =
      kMinLaneSamplesForSignalRate - 1; // rate would be 1.0
  CHECK(max_lane_signal_rate(0, 0, tiny_r3.atac_adapters_r3, tiny_r3) == 0.0);
  CHECK(score_atac_assay(tiny_r3, false).score == 0.0);

  AssayDetectionStats enough_r3;
  enough_r3.total_reads = kLaneReads;
  enough_r3.r1_lengths.assign(kLaneReads, kMateLength);
  enough_r3.r3_lengths.assign(kMinLaneSamplesForSignalRate, kMateLength);
  enough_r3.atac_adapters_r3 = 5; // 10% of 50
  CHECK(max_lane_signal_rate(0, 0, enough_r3.atac_adapters_r3, enough_r3) ==
        doctest::Approx(kFivePercent / kMinLaneSamplesForSignalRate));
}

TEST_CASE("ATAC detect rejects read_length past string size") {
  const std::string read =
      "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACTGTCTCTTATACACATCT";
  CHECK(spring::detect_atac_adapter_tail_info(
            read, static_cast<uint32_t>(read.size())) != 0);
  CHECK(spring::detect_atac_adapter_tail_info(
            read, static_cast<uint32_t>(read.size()) + 10) == 0);
}

TEST_CASE("ATAC restore throws when quality length mismatches overlap") {
  std::string seq = "ACGT";
  std::string qual = "IIII";
  const std::string bad_qual = "II"; // too short for overlap packed in info
  // Build a valid adapter_info for overlap 12, adapter 0.
  const auto info = static_cast<uint8_t>(12U << 1U);
  CHECK_THROWS_AS(
      spring::restore_atac_adapter_tail(seq, &qual, info, &bad_qual),
      std::runtime_error);
}

TEST_CASE("sc-ATAC consider respects grouped archive notes") {
  compression_params cp{};
  cp.read_info.assay = "sc-atac";
  cp.read_info.assay_confidence = "N/A";
  CHECK(spring::should_consider_sc_atac_adapter_stripping(cp, false));
  cp.read_info.note = "index-group";
  CHECK_FALSE(spring::should_consider_sc_atac_adapter_stripping(cp, false));
  cp.read_info.note = "read3-group";
  CHECK_FALSE(spring::should_consider_sc_atac_adapter_stripping(cp, false));
}

TEST_CASE("PE poly-A on one mate is not diluted by the other") {
  constexpr uint32_t kLaneReads = 100;
  constexpr uint32_t kBarcodeLength = 28;
  constexpr uint32_t kInsertLength = 90;
  constexpr uint32_t kBalancedLength = 50;
  constexpr double kHighPolyAScore = 80.0;
  constexpr double kMediumPolyAScore = 60.0;
  AssayDetectionStats pe;
  pe.total_reads = kLaneReads;
  pe.r1_lengths.assign(kLaneReads, kBarcodeLength); // barcode mate: no poly-A
  pe.r2_lengths.assign(kLaneReads, kInsertLength);
  pe.poly_a_tails_r2 = 12; // 12% of R2 — should stay >5% high band
  const auto pe_score = score_rna_assay(pe, /*reference_loaded=*/false,
                                        /*suppress_poly_a_signal=*/false);
  CHECK(pe_score.score == kHighPolyAScore);

  // Both mates at 3%: old hits/fragments = 6%. Max rate = 3% → medium band.
  AssayDetectionStats both;
  both.total_reads = kLaneReads;
  both.r1_lengths.assign(kLaneReads, kBalancedLength);
  both.r2_lengths.assign(kLaneReads, kBalancedLength);
  both.poly_a_tails_r1 = 3;
  both.poly_a_tails_r2 = 3;
  const auto both_score = score_rna_assay(both, false, false);
  CHECK(both_score.score == kMediumPolyAScore);
}

// --- from assay_bisulfite_unit_tests.cpp ---

using spring::apply_bisulfite_auto_config;
using spring::AssayDetectionStats;
using spring::AssayDetector;
using spring::compression_params;
using spring::score_bisulfite_assay;

TEST_CASE("Directional PE bisulfite keeps per-stream depleted bases") {
  constexpr uint32_t kReads = 2000;
  constexpr uint32_t kMajorBase = 800;
  constexpr uint32_t kBalancedBase = 400;
  constexpr double kMinDirectionalScore = 160.0;
  AssayDetectionStats stats;
  stats.total_reads = kReads;
  // R1: strong C-depletion (C rare vs T)
  stats.r1_C = 20;
  stats.r1_T = kMajorBase;
  stats.r1_G = kBalancedBase;
  stats.r1_A = kBalancedBase;
  // R2: strong G-depletion (G rare vs A)
  stats.r2_C = kBalancedBase;
  stats.r2_T = kBalancedBase;
  stats.r2_G = 20;
  stats.r2_A = kMajorBase;

  const auto score = score_bisulfite_assay(stats);
  CHECK(score.depleted_base_by_stream.at(0) == 'C');
  CHECK(score.depleted_base_by_stream.at(1) == 'G');
  CHECK(score.breakdown.score >= kMinDirectionalScore);

  AssayDetector::DetectionResult detection;
  detection.assay = "bisulfite";
  detection.c_ratio = score.c_ratio;
  detection.g_ratio = score.g_ratio;
  detection.depleted_base_by_stream.at(0) = score.depleted_base_by_stream.at(0);
  detection.depleted_base_by_stream.at(1) = score.depleted_base_by_stream.at(1);

  compression_params cp{};
  apply_bisulfite_auto_config(cp, detection);
  CHECK(cp.encoding.bisulfite_ternary);
  CHECK(cp.encoding.depleted_base_by_stream[0] ==
        cp.encoding.depleted_base_by_stream[1]);
}

TEST_CASE("Uniform C-depleted PE arms C-escape ternary packing") {
  constexpr uint32_t kReads = 2000;
  constexpr uint32_t kR1T = 800;
  constexpr uint32_t kR1Balanced = 400;
  constexpr uint32_t kR2T = 780;
  constexpr uint32_t kR2G = 390;
  constexpr uint32_t kR2A = 410;
  AssayDetectionStats stats;
  stats.total_reads = kReads;
  stats.r1_C = 10;
  stats.r1_T = kR1T;
  stats.r1_G = kR1Balanced;
  stats.r1_A = kR1Balanced;
  stats.r2_C = 12;
  stats.r2_T = kR2T;
  stats.r2_G = kR2G;
  stats.r2_A = kR2A;

  const auto score = score_bisulfite_assay(stats);
  CHECK(score.depleted_base_by_stream.at(0) == 'C');
  CHECK(score.depleted_base_by_stream.at(1) == 'C');

  AssayDetector::DetectionResult detection;
  detection.assay = "bisulfite";
  detection.c_ratio = score.c_ratio;
  detection.g_ratio = score.g_ratio;
  detection.depleted_base_by_stream.at(0) = 'C';
  detection.depleted_base_by_stream.at(1) = 'C';

  compression_params cp{};
  apply_bisulfite_auto_config(cp, detection);
  CHECK(cp.encoding.bisulfite_ternary);
  CHECK(cp.encoding.bisulfite_ternary_escape_base == 'C');
}

TEST_CASE("Uniform G-depleted PE arms G-escape ternary packing") {
  constexpr uint32_t kReads = 2000;
  constexpr uint32_t kR1Balanced = 400;
  constexpr uint32_t kR1A = 800;
  constexpr uint32_t kR2C = 390;
  constexpr uint32_t kR2T = 410;
  constexpr uint32_t kR2A = 780;
  AssayDetectionStats stats;
  stats.total_reads = kReads;
  stats.r1_C = kR1Balanced;
  stats.r1_T = kR1Balanced;
  stats.r1_G = 10;
  stats.r1_A = kR1A;
  stats.r2_C = kR2C;
  stats.r2_T = kR2T;
  stats.r2_G = 12;
  stats.r2_A = kR2A;

  const auto score = score_bisulfite_assay(stats);
  CHECK(score.depleted_base_by_stream.at(0) == 'G');
  CHECK(score.depleted_base_by_stream.at(1) == 'G');

  AssayDetector::DetectionResult detection;
  detection.assay = "bisulfite";
  detection.c_ratio = score.c_ratio;
  detection.g_ratio = score.g_ratio;
  detection.depleted_base_by_stream.at(0) = 'G';
  detection.depleted_base_by_stream.at(1) = 'G';

  compression_params cp{};
  apply_bisulfite_auto_config(cp, detection);
  CHECK(cp.encoding.bisulfite_ternary);
  CHECK(cp.encoding.bisulfite_ternary_escape_base == 'G');
}

TEST_CASE("SE bisulfite mirrors depleted base into stream 1") {
  constexpr uint32_t kReads = 1000;
  constexpr uint32_t kMajorT = 500;
  constexpr uint32_t kBalanced = 250;
  constexpr double kObservedC = 10.0;
  constexpr double kRatioEpsilon = 1e-9;
  constexpr double kMinCRatio = 0.01;
  AssayDetectionStats stats;
  stats.total_reads = kReads;
  stats.r1_C = 10;
  stats.r1_T = kMajorT;
  stats.r1_G = kBalanced;
  stats.r1_A = kBalanced;

  const auto score = score_bisulfite_assay(stats);
  CHECK(score.depleted_base_by_stream.at(0) == 'C');
  CHECK(score.depleted_base_by_stream.at(1) == 'C');
  // Absent R2 must not collapse c_ratio via min(r1, 0/(0+1)).
  CHECK(score.c_ratio ==
        doctest::Approx(kObservedC /
                        (kObservedC + static_cast<double>(kMajorT) + 1.0))
            .epsilon(kRatioEpsilon));
  CHECK(score.c_ratio > kMinCRatio);
}

TEST_CASE("SE moderate depletion enables ternary without collapsing R2 ratio") {
  constexpr uint32_t kReads = 1000;
  constexpr uint32_t kModerateC = 55;
  constexpr uint32_t kModerateT = 400;
  constexpr uint32_t kModerateOther = 200;
  constexpr double kModerateFloor = 0.05;
  constexpr double kRatioEpsilon = 1e-9;
  AssayDetectionStats stats;
  stats.total_reads = kReads;
  // Moderate C-depletion on R1 only (~0.12); previously min with absent R2
  // forced c_ratio to 0 and incorrectly armed ternary.
  stats.r1_C = kModerateC;
  stats.r1_T = kModerateT;
  stats.r1_G = kModerateOther;
  stats.r1_A = kModerateOther;

  const auto score = score_bisulfite_assay(stats);
  CHECK(score.depleted_base_by_stream.at(0) == 'C');
  CHECK(score.depleted_base_by_stream.at(1) == 'C');
  CHECK(score.c_ratio > doctest::Approx(kModerateFloor)
                            .epsilon(kRatioEpsilon)); // stays moderate, not ~0

  AssayDetector::DetectionResult detection;
  detection.assay = "bisulfite";
  detection.c_ratio = score.c_ratio;
  detection.g_ratio = score.g_ratio;
  detection.depleted_base_by_stream.at(0) = score.depleted_base_by_stream.at(0);
  detection.depleted_base_by_stream.at(1) = score.depleted_base_by_stream.at(1);

  compression_params cp{};
  apply_bisulfite_auto_config(cp, detection);
  CHECK(cp.encoding.bisulfite_ternary);
}

TEST_CASE("SE strong depletion still arms ternary without R2") {
  constexpr uint32_t kReads = 1000;
  constexpr uint32_t kMajorT = 500;
  constexpr uint32_t kBalanced = 250;
  AssayDetectionStats stats;
  stats.total_reads = kReads;
  stats.r1_C = 10;
  stats.r1_T = kMajorT;
  stats.r1_G = kBalanced;
  stats.r1_A = kBalanced;

  const auto score = score_bisulfite_assay(stats);
  AssayDetector::DetectionResult detection;
  detection.assay = "bisulfite";
  detection.c_ratio = score.c_ratio;
  detection.g_ratio = score.g_ratio;
  detection.depleted_base_by_stream.at(0) = score.depleted_base_by_stream.at(0);
  detection.depleted_base_by_stream.at(1) = score.depleted_base_by_stream.at(1);

  compression_params cp{};
  apply_bisulfite_auto_config(cp, detection);
  CHECK(cp.encoding.bisulfite_ternary);
  CHECK(cp.encoding.bisulfite_ternary_escape_base == 'C');
}

TEST_CASE("Pure poly-A mate does not score as G-depletion") {
  constexpr uint32_t kReads = 1000;
  constexpr uint32_t kBalanced = 200;
  AssayDetectionStats stats;
  stats.total_reads = kReads;
  stats.r1_C = kBalanced;
  stats.r1_T = kBalanced;
  stats.r1_G = kBalanced;
  stats.r1_A = kBalanced;
  stats.r2_A = kReads;
  stats.r2_G = 5;

  const auto score = score_bisulfite_assay(stats);
  CHECK(score.depleted_base_by_stream.at(1) == 'N');
  CHECK(score.breakdown.score == doctest::Approx(0.0));
}

TEST_CASE("Pure poly-T mate does not score as C-depletion") {
  constexpr uint32_t kReads = 1000;
  constexpr uint32_t kBalanced = 200;
  AssayDetectionStats stats;
  stats.total_reads = kReads;
  stats.r1_C = kBalanced;
  stats.r1_T = kBalanced;
  stats.r1_G = kBalanced;
  stats.r1_A = kBalanced;
  stats.r2_T = kReads;
  stats.r2_C = 5;

  const auto score = score_bisulfite_assay(stats);
  CHECK(score.depleted_base_by_stream.at(1) == 'N');
  CHECK(score.breakdown.score == doctest::Approx(0.0));
}

TEST_CASE(
    "Small bisulfite libraries still score without a 500-fragment floor") {
  AssayDetectionStats stats;
  constexpr uint32_t kDepletedT = 200;
  constexpr uint32_t kOtherBase = 100;
  constexpr double kMinSmallLibraryScore = 80.0;
  stats.total_reads = 40; // previously ignored entirely
  stats.r1_C = 5;
  stats.r1_T = kDepletedT;
  stats.r1_G = kOtherBase;
  stats.r1_A = kOtherBase;

  const auto score = score_bisulfite_assay(stats);
  CHECK(score.breakdown.score >= kMinSmallLibraryScore);
  CHECK(score.depleted_base_by_stream.at(0) == 'C');
  CHECK(score.depleted_base_by_stream.at(1) == 'C');
}

TEST_CASE("Same-stream strong C and G picks the more depleted base") {
  constexpr uint32_t kReads = 1000;
  constexpr uint32_t kComplementT = 460;
  constexpr uint32_t kComplementA = 490;
  AssayDetectionStats stats;
  stats.total_reads = kReads;
  // Both C and G look "strong", but G is more depleted (ratio 0.02 vs 0.08).
  stats.r1_C = 40;
  stats.r1_T = kComplementT; // c_ratio ≈ 40/501 ≈ 0.08
  stats.r1_G = 10;
  stats.r1_A = kComplementA; // g_ratio ≈ 10/501 ≈ 0.02

  const auto score = score_bisulfite_assay(stats);
  CHECK(score.depleted_base_by_stream.at(0) == 'G');
  CHECK(score.breakdown.evidence.at(0).find("G-depletion") !=
        std::string::npos);
}

TEST_CASE("Archive metadata round-trips mate depleted base") {
  compression_params cp{};
  cp.encoding.bisulfite_ternary = true;
  cp.encoding.depleted_base_by_stream[0] = 'C';
  cp.encoding.depleted_base_by_stream[1] = 'G';
  cp.encoding.bisulfite_ternary_escape_base = 'G';
  cp.read_info.digest_length_framed = true;

  std::ostringstream out(std::ios::binary);
  spring::write_compression_params(out, cp);

  compression_params parsed{};
  std::istringstream in(out.str(), std::ios::binary);
  spring::read_compression_params(in, parsed);
  CHECK(parsed.encoding.bisulfite_ternary);
  CHECK(parsed.encoding.depleted_base_by_stream[0] == 'C');
  CHECK(parsed.encoding.depleted_base_by_stream[1] == 'G');
  CHECK(parsed.encoding.bisulfite_ternary_escape_base == 'G');
}

// --- from assay_sc_rna_cb_strip_unit_tests.cpp ---

using spring::append_grouped_sc_rna_index_suffix_to_id;
using spring::compression_params;
using spring::detect_and_strip_rna_tail;
using spring::has_poly_a_tail;
using spring::should_enable_rna_tail_stripping;
using spring::should_enable_sc_rna_cb_prefix_stripping;
using spring::strip_grouped_sc_rna_index_suffix_from_id;

namespace {

auto make_sc_rna_cp(const std::string &confidence, bool cb_len_was_explicit,
                    bool preserve_order = true) -> compression_params {
  compression_params cp{};
  cp.encoding.preserve_order = preserve_order;
  cp.encoding.long_flag = false;
  cp.encoding.cb_len = 16;
  cp.encoding.cb_len_was_explicit = cb_len_was_explicit;
  cp.encoding.cb_prefix_source_external = false;
  cp.read_info.assay = "sc-rna";
  cp.read_info.assay_confidence = confidence;
  return cp;
}

} // namespace

TEST_CASE("Explicit sc-rna enables CB strip with default cb_len") {
  CHECK(should_enable_sc_rna_cb_prefix_stripping(
      make_sc_rna_cp("N/A", /*cb_len_was_explicit=*/false)));
}

TEST_CASE("Auto high-confidence sc-rna uses the default cb_len") {
  CHECK(should_enable_sc_rna_cb_prefix_stripping(
      make_sc_rna_cp("high (poly-A)", /*cb_len_was_explicit=*/false)));
  CHECK(should_enable_sc_rna_cb_prefix_stripping(
      make_sc_rna_cp("high (poly-A)", /*cb_len_was_explicit=*/true)));
}

TEST_CASE("Auto medium-confidence sc-rna strips CB prefix") {
  CHECK(should_enable_sc_rna_cb_prefix_stripping(
      make_sc_rna_cp("medium (weak)", /*cb_len_was_explicit=*/true)));
  CHECK(should_enable_sc_rna_cb_prefix_stripping(
      make_sc_rna_cp("medium (weak)", /*cb_len_was_explicit=*/false)));
}

TEST_CASE("RNA transforms allow either read order and low confidence") {
  compression_params cp = make_sc_rna_cp("low", false);
  CHECK(should_enable_rna_tail_stripping(cp));
  CHECK(should_enable_sc_rna_cb_prefix_stripping(cp));
  cp.encoding.preserve_order = false;
  CHECK(should_enable_rna_tail_stripping(cp));
  CHECK(should_enable_sc_rna_cb_prefix_stripping(cp));
}

TEST_CASE("External CB source disables R1 CB strip") {
  compression_params cp = make_sc_rna_cp("N/A", /*cb_len_was_explicit=*/true);
  cp.encoding.cb_prefix_source_external = true;
  CHECK_FALSE(should_enable_sc_rna_cb_prefix_stripping(cp));
}

TEST_CASE("Index-group archives do not strip R1 CB prefix") {
  compression_params cp = make_sc_rna_cp("N/A", /*cb_len_was_explicit=*/true);
  cp.read_info.note = "index-group";
  CHECK_FALSE(should_enable_sc_rna_cb_prefix_stripping(cp));
}

TEST_CASE("Read3-group archives do not strip R1 CB prefix") {
  compression_params cp = make_sc_rna_cp("N/A", /*cb_len_was_explicit=*/true);
  cp.read_info.note = "read3-group";
  CHECK_FALSE(should_enable_sc_rna_cb_prefix_stripping(cp));
}

TEST_CASE(
    "Grouped secondary notes disable poly-A strip despite inherited assay") {
  compression_params cp{};
  cp.encoding.long_flag = false;
  cp.encoding.preserve_order = false;
  cp.read_info.assay = "sc-rna";
  cp.read_info.assay_confidence = "N/A";
  CHECK(should_enable_rna_tail_stripping(cp));

  cp.read_info.note = "index-group";
  CHECK_FALSE(should_enable_rna_tail_stripping(cp));
  cp.read_info.note = "read3-group";
  CHECK_FALSE(should_enable_rna_tail_stripping(cp));
}

TEST_CASE("Grouped secondary RNA archives enable poly-A stripping") {
  compression_params cp{};
  cp.read_info.assay = "rna";
  for (const std::string note : {"index-group", "read3-group"}) {
    cp.read_info.note = note;
    for (const bool long_mode : {false, true}) {
      cp.encoding.long_flag = long_mode;
      CHECK(should_enable_rna_tail_stripping(cp));
    }
  }
}

TEST_CASE("Sparse RNA tail groups retain reordered reads and qualities") {
  std::string dense;
  const auto append_dense = [&](uint16_t info) {
    std::array<char, sizeof(info)> bytes{};
    std::memcpy(bytes.data(), &info, sizeof(info));
    dense.append(bytes.data(), bytes.size());
  };
  append_dense(50);
  append_dense(0);
  append_dense(43);
  append_dense(50);
  constexpr std::array<uint32_t, 4> order{2, 0, 3, 1};
  std::string expected;
  const auto append_le = [&](uint32_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
      expected.push_back(static_cast<char>((value >> (8U * i)) & 0xffU));
    }
  };
  append_le(2, 4);
  append_le(43, 2);
  append_le(1, 4);
  append_le(3, 4);
  expected.append(21, 'y');
  append_le(50, 2);
  append_le(2, 4);
  append_le(1, 4);
  expected.append(25, 'z');
  append_le(2, 4);
  expected.append(25, 'x');
  spring::SparseRnaTailReader reader(expected, 4, true);
  const std::array<std::string, 4> tails{
      "", std::string(25, 'A'), std::string(25, 'A'), std::string(21, 'T')};
  const std::array<std::string, 4> qualities{
      "", std::string(25, 'z'), std::string(25, 'x'), std::string(21, 'y')};
  for (size_t i = 0; i < tails.size(); ++i) {
    std::string read = "C";
    std::string quality = "I";
    reader.restore(read, &quality);
    CHECK(read == "C" + tails.at(i));
    CHECK(quality == "I" + qualities.at(i));
  }
  CHECK_NOTHROW(reader.ensure_exhausted());

  const std::string without_quality =
      spring::encode_sparse_rna_tails(dense, 4, order);
  CHECK(without_quality == expected.substr(0, 14) + expected.substr(35, 10) +
                               expected.substr(70, 4));
  spring::SparseRnaTailReader no_quality(without_quality, 4, false);
  for (const auto &tail : tails) {
    std::string read = "C";
    no_quality.restore(read, nullptr);
    CHECK(read == "C" + tail);
  }
  CHECK_NOTHROW(no_quality.ensure_exhausted());

  spring::SparseRnaTailReader full_quality(without_quality, 4, true, true);
  std::array<uint32_t, 4> lengths{1, 1, 1, 1};
  full_quality.add_quality_lengths(0, lengths);
  constexpr std::array<uint32_t, 4> expected_lengths{1, 26, 26, 22};
  CHECK(lengths == expected_lengths);
  std::array<uint32_t, 2> middle_lengths{2, 3};
  full_quality.add_quality_lengths(1, middle_lengths);
  constexpr std::array<uint32_t, 2> expected_middle_lengths{27, 28};
  CHECK(middle_lengths == expected_middle_lengths);
  for (size_t i = 0; i < tails.size(); ++i) {
    std::string read = "C";
    std::string quality = "I" + qualities.at(i);
    full_quality.restore(read, &quality);
    CHECK(read == "C" + tails.at(i));
    CHECK(quality == "I" + qualities.at(i));
  }
  CHECK_NOTHROW(full_quality.ensure_exhausted());
  CHECK_THROWS_AS(full_quality.add_quality_lengths(2, lengths),
                  std::runtime_error);
  spring::SparseRnaTailReader bad_quality(without_quality, 4, true, true);
  std::string read = "C";
  std::string quality = "too long";
  CHECK_THROWS_AS(bad_quality.restore(read, &quality), std::runtime_error);

  CHECK_THROWS_AS(spring::SparseRnaTailReader(expected.substr(0, 3), 4, true),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::SparseRnaTailReader(
                      expected.substr(0, expected.size() - 1), 4, true),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::SparseRnaTailReader(expected + "x", 4, true),
                  std::runtime_error);
  std::string bad_index = expected;
  bad_index.at(10) = 4;
  CHECK_THROWS_AS(spring::SparseRnaTailReader(bad_index, 4, true),
                  std::runtime_error);
  std::string duplicate = expected;
  duplicate.at(10) = 1;
  CHECK_THROWS_AS(spring::SparseRnaTailReader(duplicate, 4, true),
                  std::runtime_error);
}

TEST_CASE(
    "RNA segment dictionary ranks sampled repeats and restores literals") {
  const std::string frequent = "ACGTCGATGCTAGTCGATCGTGACCTAGGCAT";
  const std::string less_frequent = "GACTTGCACTGACCGTATCGACTGGTACCTGA";
  REQUIRE(frequent.size() == spring::RNA_SEGMENT_LENGTH);
  REQUIRE(less_frequent.size() == spring::RNA_SEGMENT_LENGTH);
  spring::RnaSegmentSampler sampler;
  for (int i = 0; i < 1600; ++i) {
    sampler.observe(frequent);
  }
  for (int i = 0; i < 1000; ++i) {
    sampler.observe(less_frequent);
  }
  for (int i = 0; i < 400; ++i) {
    sampler.observe(std::string(96, 'A'));
  }
  const auto words = sampler.finish();
  REQUIRE(words.size() >= 2);
  const auto pack = [](const std::string &sequence) {
    uint64_t word = 0;
    for (const char base : sequence) {
      word =
          (word << 2U) | static_cast<uint64_t>(std::string("ACGT").find(base));
    }
    return word;
  };
  CHECK(words.at(0) == pack(frequent));
  CHECK(words.at(1) == pack(less_frequent));

  const spring::RnaSegmentDictionary dictionary(words);
  const auto serialized = dictionary.serialize();
  const auto parsed = spring::RnaSegmentDictionary::parse(
      std::string_view(serialized.data(), serialized.size()));
  const std::string input =
      "NN" + frequent + "acgt" + less_frequent + frequent + "T";
  const auto encoded = parsed.encode(std::span(input.data(), input.size()));
  CHECK(encoded.size() < input.size());
  const auto decoded = parsed.decode(encoded, input.size());
  CHECK(std::string(decoded.begin(), decoded.end()) == input);
  CHECK_THROWS_AS(static_cast<void>(parsed.decode(encoded, input.size() - 1)),
                  std::runtime_error);
  CHECK_THROWS_AS(
      static_cast<void>(spring::RnaSegmentDictionary::parse(
          std::string_view(serialized.data(), serialized.size() - 1))),
      std::runtime_error);
  auto truncated = encoded;
  truncated.pop_back();
  CHECK_THROWS_AS(static_cast<void>(parsed.decode(truncated, input.size())),
                  std::runtime_error);
  const std::vector<char> bad_reference{32,
                                        0,
                                        0,
                                        0,
                                        2,
                                        0,
                                        0,
                                        0,
                                        static_cast<char>(0xff),
                                        static_cast<char>(0xff)};
  CHECK_THROWS_AS(static_cast<void>(parsed.decode(bad_reference, 32)),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::RnaSegmentDictionary(
                      std::array<uint64_t, 2>{words.at(0), words.at(0)}),
                  std::runtime_error);
  const std::string overlapping = "A" + frequent;
  const std::array<uint64_t, 2> overlapping_words{
      pack(frequent), pack(overlapping.substr(0, spring::RNA_SEGMENT_LENGTH))};
  const spring::RnaSegmentDictionary ranked(overlapping_words);
  const auto ranked_encoded =
      ranked.encode(std::span(overlapping.data(), overlapping.size()));
  REQUIRE(ranked_encoded.size() >= 12);
  CHECK(static_cast<unsigned char>(ranked_encoded.at(8)) == 1);
  CHECK(static_cast<unsigned char>(ranked_encoded.at(10)) == 0);
  CHECK(static_cast<unsigned char>(ranked_encoded.at(11)) == 0x80);
  const auto ranked_decoded = ranked.decode(ranked_encoded, overlapping.size());
  CHECK(std::string(ranked_decoded.begin(), ranked_decoded.end()) ==
        overlapping);
}

TEST_CASE("RNA segment codec handles mixed and long literal spans") {
  const std::string segment = "ACGTCGATGCTAGTCGATCGTGACCTAGGCAT";
  uint64_t word = 0;
  for (const char base : segment) {
    word = (word << 2U) | static_cast<uint64_t>(std::string("ACGT").find(base));
  }
  const std::array words{word};
  const spring::RnaSegmentDictionary dictionary(words);
  std::mt19937 random(137);
  constexpr std::string_view alphabet = "ACGTNacgt";
  for (int iteration = 0; iteration < 100; ++iteration) {
    std::string input;
    for (int i = 0; i < iteration * 7; ++i) {
      input.push_back(alphabet.at(random() % alphabet.size()));
      if ((i + iteration) % 29 == 0) {
        input += segment;
      }
    }
    const auto encoded =
        dictionary.encode(std::span(input.data(), input.size()));
    const auto decoded = dictionary.decode(encoded, input.size());
    CHECK(std::string(decoded.begin(), decoded.end()) == input);
  }
  const std::string long_literal = std::string(70000, 'N') + segment;
  const auto encoded =
      dictionary.encode(std::span(long_literal.data(), long_literal.size()));
  const auto decoded = dictionary.decode(encoded, long_literal.size());
  CHECK(std::string(decoded.begin(), decoded.end()) == long_literal);
}

TEST_CASE(
    "RNA compact length streams round-trip paired and exceptional values") {
  const std::array<uint16_t, 12> values{75, 59, 75, 59, 51, 59,
                                        75, 34, 75, 59, 75, 59};
  const std::span<const char> input(
      reinterpret_cast<const char *>(values.data()), sizeof(values));
  for (const bool paired : {false, true}) {
    const auto encoded = spring::encode_rna_lengths(input, paired);
    const auto decoded =
        spring::decode_rna_lengths(encoded, values.size(), paired);
    CHECK(
        std::equal(decoded.begin(), decoded.end(), input.begin(), input.end()));
    CHECK_THROWS_AS(static_cast<void>(spring::decode_rna_lengths(
                        encoded, values.size() - 1, paired)),
                    std::runtime_error);
    auto truncated = encoded;
    truncated.pop_back();
    CHECK_THROWS_AS(static_cast<void>(spring::decode_rna_lengths(
                        truncated, values.size(), paired)),
                    std::runtime_error);
    auto trailing = encoded;
    trailing.push_back(0);
    CHECK_THROWS_AS(static_cast<void>(spring::decode_rna_lengths(
                        trailing, values.size(), paired)),
                    std::runtime_error);
  }
}

TEST_CASE("RNA position stream ranks frequent bins and rejects corruption") {
  std::vector<uint64_t> values;
  for (uint64_t i = 0; i < 1000; ++i) {
    values.push_back((i % 5) * 4096 + i % 4096);
  }
  for (uint64_t i = 0; i < 300; ++i) {
    values.push_back((1000 + i) * 4096);
  }
  const std::span<const char> input(
      reinterpret_cast<const char *>(values.data()),
      values.size() * sizeof(uint64_t));
  const auto encoded = spring::encode_rna_positions(input);
  const auto decoded = spring::decode_rna_positions(encoded, values.size());
  CHECK(std::equal(decoded.begin(), decoded.end(), input.begin(), input.end()));
  CHECK(encoded.size() < input.size());
  CHECK_THROWS_AS(static_cast<void>(
                      spring::decode_rna_positions(encoded, values.size() - 1)),
                  std::runtime_error);
  auto truncated = encoded;
  truncated.pop_back();
  CHECK_THROWS_AS(
      static_cast<void>(spring::decode_rna_positions(truncated, values.size())),
      std::runtime_error);
  auto trailing = encoded;
  trailing.push_back(0);
  CHECK_THROWS_AS(
      static_cast<void>(spring::decode_rna_positions(trailing, values.size())),
      std::runtime_error);
}

TEST_CASE("RNA split references reconstruct exact segments and literals") {
  std::mt19937 random(519);
  std::string reference(2048, 'A');
  for (auto &base : reference) {
    base = std::string_view("ACGT").at(random() % 4);
  }
  const spring::RnaSplitReference index({reference});
  const std::string joined =
      reference.substr(40, 40) + reference.substr(1000, 40);
  const std::string literal = "NNNNACGT";
  const std::string input = joined + literal;
  const std::array<uint16_t, 2> lengths{static_cast<uint16_t>(joined.size()),
                                        static_cast<uint16_t>(literal.size())};
  const auto encoded =
      index.encode(std::span(input.data(), input.size()), lengths);
  REQUIRE(encoded.size() > 8);
  CHECK((static_cast<unsigned char>(encoded.at(8)) & 1U) != 0);
  const auto reader = [&reference](uint64_t position, uint32_t length) {
    if (position > reference.size() || length > reference.size() - position) {
      throw std::runtime_error("Reference bounds");
    }
    return reference.substr(static_cast<size_t>(position), length);
  };
  const auto decoded =
      spring::decode_rna_split_reference(encoded, lengths, reader);
  CHECK(std::string(decoded.begin(), decoded.end()) == input);
  auto truncated = encoded;
  truncated.pop_back();
  CHECK_THROWS_AS(static_cast<void>(spring::decode_rna_split_reference(
                      truncated, lengths, reader)),
                  std::runtime_error);
  auto bad_split = encoded;
  bad_split.at(25) = 0;
  bad_split.at(26) = 0;
  CHECK_THROWS_AS(static_cast<void>(spring::decode_rna_split_reference(
                      bad_split, lengths, reader)),
                  std::runtime_error);
  auto bad_reference = encoded;
  std::fill_n(bad_reference.begin() + 9, 8, static_cast<char>(0xff));
  CHECK_THROWS_AS(static_cast<void>(spring::decode_rna_split_reference(
                      bad_reference, lengths, reader)),
                  std::runtime_error);

  const std::array<char, 5> flags{'0', '1', '2', '3', '4'};
  const std::array<uint16_t, 10> pair_lengths{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
  const auto unaligned_lengths = spring::rna_unaligned_lengths(
      flags,
      std::span(reinterpret_cast<const char *>(pair_lengths.data()),
                sizeof(pair_lengths)),
      true);
  CHECK(unaligned_lengths == std::vector<uint16_t>{5, 6, 8, 9});
}

TEST_CASE("Fixed-length RNA tails infer lengths after reordering") {
  std::string dense;
  for (const uint16_t info : {uint16_t{50}, uint16_t{0}, uint16_t{43}}) {
    std::array<char, sizeof(info)> bytes{};
    std::memcpy(bytes.data(), &info, sizeof(info));
    dense.append(bytes.data(), bytes.size());
  }
  constexpr std::array<uint32_t, 3> order{2, 0, 1};
  const auto encoded = spring::encode_inferred_rna_tails(dense, 3, order, 30);
  spring::SparseRnaTailReader reader(encoded, 3, true, uint32_t{0});
  std::array<uint32_t, 3> lengths{30, 9, 5};
  reader.add_quality_lengths(0, lengths);
  constexpr std::array<uint32_t, 3> expected_lengths{30, 30, 30};
  CHECK(lengths == expected_lengths);
  for (const std::string &sequence :
       {std::string(30, 'C'), std::string(9, 'C') + std::string(21, 'T'),
        std::string(5, 'C') + std::string(25, 'A')}) {
    std::string read = sequence.substr(0, sequence.find_last_not_of("AT") + 1);
    std::string quality(30, 'I');
    reader.restore(read, &quality);
    CHECK(read == sequence);
  }
  CHECK_NOTHROW(reader.ensure_exhausted());
  spring::SparseRnaTailReader with_prefix(encoded, 3, true, uint32_t{3});
  std::array<uint32_t, 3> prefix_lengths{27, 6, 2};
  with_prefix.add_quality_lengths(0, prefix_lengths);
  constexpr std::array<uint32_t, 3> expected_prefix_lengths{27, 27, 27};
  CHECK(prefix_lengths == expected_prefix_lengths);
  for (const std::string &sequence :
       {std::string(30, 'C'), std::string(9, 'C') + std::string(21, 'T'),
        std::string(5, 'C') + std::string(25, 'A')}) {
    std::string read = sequence.substr(0, sequence.find_last_not_of("AT") + 1);
    std::string quality(30, 'I');
    with_prefix.restore(read, &quality);
    CHECK(read == sequence);
  }
  CHECK_NOTHROW(with_prefix.ensure_exhausted());
  CHECK_THROWS_AS(spring::SparseRnaTailReader(encoded, 4, true, uint32_t{0}),
                  std::runtime_error);
  std::string bad_padding = encoded;
  bad_padding.back() |= static_cast<char>(0x80);
  CHECK_THROWS_AS(
      spring::SparseRnaTailReader(bad_padding, 3, true, uint32_t{0}),
      std::runtime_error);
  spring::SparseRnaTailReader bad_length(encoded, 3, false, uint32_t{0});
  std::string invalid(29, 'C');
  CHECK_THROWS_AS(bad_length.restore(invalid, nullptr), std::runtime_error);
}

TEST_CASE("FASTA mode enables RNA but not sc-RNA poly-A strip") {
  compression_params cp{};
  cp.encoding.long_flag = false;
  cp.encoding.preserve_order = false;
  cp.encoding.fasta_mode = true;
  cp.read_info.assay = "rna";
  cp.read_info.assay_confidence = "N/A";
  CHECK(should_enable_rna_tail_stripping(cp));
  cp.encoding.long_flag = true;
  CHECK(should_enable_rna_tail_stripping(cp));
  cp.encoding.long_flag = false;
  cp.read_info.assay = "sc-rna";
  CHECK_FALSE(should_enable_rna_tail_stripping(cp));
  cp.encoding.fasta_mode = false;
  cp.encoding.long_flag = true;
  CHECK_FALSE(should_enable_rna_tail_stripping(cp));
}

TEST_CASE(
    "Long RNA tails preserve case and support runs beyond short metadata") {
  const std::string prefix = "GCT";
  const auto long_tail =
      spring::detect_long_rna_tail(prefix + std::string(40000, 'a'));
  CHECK(long_tail.length == 40000);
  CHECK(long_tail.base == 'a');
  CHECK(has_poly_a_tail(prefix + std::string(40000, 'a')));
  CHECK(spring::detect_long_rna_tail(prefix + std::string(20, 'A')).length ==
        0);
  CHECK(spring::detect_long_rna_tail(std::string(50, 'T')).length == 0);
  CHECK(spring::detect_long_rna_tail("GCN" + std::string(30, 'A')).length == 0);
  CHECK(spring::detect_long_rna_tail(prefix + std::string(21, 'A') +
                                     std::string(21, 'a'))
            .length == 21);
}

TEST_CASE("RNA restore throws when quality length mismatches run") {
  std::string seq = "ACGT";
  std::string qual = "IIII";
  const std::string bad_qual = "II";
  // run=12, base=A → (12 << 1) | 0
  const auto info = static_cast<uint16_t>(12U << 1U);
  CHECK_THROWS_AS(spring::restore_rna_tail(seq, &qual, info, &bad_qual),
                  std::runtime_error);
}

TEST_CASE("Poly-A detection matches contiguous strip, not composition window") {
  // 15 A's in the last 20 bases but broken by other bases — old detector
  // fired; strip requires a contiguous run > 20.
  const std::string composition_only =
      "GCTAGCTAGCTAGCTAGCTAGCTAGCTAGCAAACAAAACAAAACAAAACAAAACAAAA";
  CHECK_FALSE(has_poly_a_tail(composition_only));

  const std::string contiguous_a =
      "GCTAGCTAGCTAGCTAGCTAGCTAGCTAGCAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
  CHECK(has_poly_a_tail(contiguous_a));
  std::string stripped = contiguous_a;
  auto len = static_cast<uint32_t>(stripped.size());
  CHECK(detect_and_strip_rna_tail(stripped, len) != 0);
  CHECK(len < contiguous_a.size());

  const std::string short_run(20, 'A'); // run == MIN_LEN is not stripped
  CHECK_FALSE(has_poly_a_tail(short_run));

  const std::string lowercase_tail =
      "gctagctagctagctagctagctagctgcaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
  CHECK(has_poly_a_tail(lowercase_tail));
}

TEST_CASE("Full-read poly-A homopolymer is not stripped to empty") {
  std::string all_a(40, 'A');
  auto len = static_cast<uint32_t>(all_a.size());
  // Detection and strip both refuse runs that would leave length 0.
  CHECK_FALSE(has_poly_a_tail(all_a));
  CHECK(detect_and_strip_rna_tail(all_a, len) == 0);
  CHECK(len == 40);
  CHECK(all_a.size() == 40);
}

TEST_CASE("Grouped index-ID strip matches paired I1+I2 suffix") {
  std::string id = "@r 1:N:0:ACGT+TGCA";
  const std::string i1 = "ACGT";
  const std::string i2 = "TGCA";
  CHECK(strip_grouped_sc_rna_index_suffix_from_id(id, i1, &i2));
  CHECK(id == "@r 1:N:0:");
  append_grouped_sc_rna_index_suffix_to_id(id, i1, &i2);
  CHECK(id == "@r 1:N:0:ACGT+TGCA");
}

TEST_CASE("Grouped index-ID strip rejects I2 mismatch") {
  std::string id = "@r 1:N:0:ACGT+TGCA";
  const std::string i1 = "ACGT";
  const std::string i2 = "AAAA";
  CHECK_FALSE(strip_grouped_sc_rna_index_suffix_from_id(id, i1, &i2));
  CHECK(id == "@r 1:N:0:ACGT+TGCA");
}

TEST_CASE("Grouped index-ID restore is no-op for unstripped IDs") {
  std::string id = "@r 1:N:0:ACGT+TGCA";
  const std::string i1 = "ACGT";
  const std::string i2 = "TGCA";
  append_grouped_sc_rna_index_suffix_to_id(id, i1, &i2);
  CHECK(id == "@r 1:N:0:ACGT+TGCA");
}

TEST_CASE("Grouped index-ID restore throws on empty ID") {
  std::string id;
  const std::string i1 = "ACGT";
  CHECK_THROWS_AS(append_grouped_sc_rna_index_suffix_to_id(id, i1, nullptr),
                  std::runtime_error);
}
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
