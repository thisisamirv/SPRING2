// Implements assay detection heuristics and startup sampling used for
// automatic assay classification during compression.

#include "assay_detector.h"

#include "archive_record_reconstruction.h"
#include "archive_stream_reader.h"
#include "assay_atac.h"
#include "assay_bisulfite.h"
#include "assay_rna.h"
#include "dna_utils.h"
#include "input_preparation.h"
#include "io_utils.h"
#include "text_format.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <istream>
#include <limits>
#include <numeric>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>
#include <zlib.h>

namespace spring {

namespace {

auto text_contains(std::string_view text, std::string_view needle) -> bool {
  return !std::ranges::search(text, needle).empty();
}

constexpr std::uint8_t kSampleLaneR1 = 0;
constexpr std::uint8_t kSampleLaneR2 = 1;
constexpr std::uint8_t kSampleLaneR3 = 2;
constexpr std::size_t kReferenceKmerStep = 5;
constexpr std::size_t kReadKmerStep = 10;
constexpr std::uint64_t kDefaultSampleFragments = 10000;
constexpr std::uint64_t kMaxSampleFragments = 250000;
constexpr std::uint64_t kAssayWindowFragments = 25000;
constexpr double kMinKmerEntropy = 1.2;
constexpr std::size_t kJunctionKmerLength = 31;
constexpr std::size_t kMaxInternalAtacReadHashes = 2;

auto merge_sample_stats(std::vector<AssayDetectionStats> &windows)
    -> AssayDetectionStats {
  if (windows.size() == 1) {
    return std::move(windows.front());
  }
  AssayDetectionStats merged;
  constexpr std::array counters{
      &AssayDetectionStats::total_reads,
      &AssayDetectionStats::r1_C,
      &AssayDetectionStats::r1_T,
      &AssayDetectionStats::r1_G,
      &AssayDetectionStats::r1_A,
      &AssayDetectionStats::r2_C,
      &AssayDetectionStats::r2_T,
      &AssayDetectionStats::r2_G,
      &AssayDetectionStats::r2_A,
      &AssayDetectionStats::bisulfite_cg_pairs,
      &AssayDetectionStats::bisulfite_gc_pairs,
      &AssayDetectionStats::atac_adapters_r1,
      &AssayDetectionStats::atac_adapters_r2,
      &AssayDetectionStats::atac_adapters_r3,
      &AssayDetectionStats::poly_a_tails_r1,
      &AssayDetectionStats::poly_a_tails_r2,
      &AssayDetectionStats::poly_a_tails_r3,
      &AssayDetectionStats::rna_hits,
      &AssayDetectionStats::atac_hits,
      &AssayDetectionStats::intron_hits,
      &AssayDetectionStats::total_sampled_kmers,
      &AssayDetectionStats::rna_junction_reads_r1,
      &AssayDetectionStats::rna_junction_reads_r2,
      &AssayDetectionStats::rna_junction_reads_r3,
      &AssayDetectionStats::headers_with_cb_tag,
      &AssayDetectionStats::headers_with_umi_tag,
  };
  constexpr std::array lengths{
      &AssayDetectionStats::r1_lengths,
      &AssayDetectionStats::r2_lengths,
      &AssayDetectionStats::r3_lengths,
  };
  for (const auto &window : windows) {
    merged.rna_junction_transcripts |= window.rna_junction_transcripts;
    for (std::size_t lane = 0;
         lane < merged.rna_junction_transcripts_by_lane.size(); ++lane) {
      merged.rna_junction_transcripts_by_lane.at(lane) |=
          window.rna_junction_transcripts_by_lane.at(lane);
      auto &target = merged.internal_atac_reads.at(lane);
      for (const auto hash : window.internal_atac_reads.at(lane)) {
        if (target.size() >= kMaxInternalAtacReadHashes) {
          break;
        }
        if (std::ranges::find(target, hash) == target.end()) {
          target.push_back(hash);
        }
      }
    }
    merged.r1_barcode_observations.insert(
        merged.r1_barcode_observations.end(),
        window.r1_barcode_observations.begin(),
        window.r1_barcode_observations.end());
    for (const auto member : counters) {
      merged.*member += window.*member;
    }
    for (const auto member : lengths) {
      auto &target = merged.*member;
      const auto &source = window.*member;
      target.insert(target.end(), source.begin(), source.end());
    }
  }
  return merged;
}

auto has_usable_sample_bases(std::string_view seq) -> bool {
  if (seq.empty()) {
    return false;
  }
  constexpr std::size_t kMaxRequiredUsableBases = 20;
  const std::size_t required =
      std::min<std::size_t>(kMaxRequiredUsableBases, (seq.size() + 1) / 2);
  std::size_t usable = 0;
  for (const char base : seq) {
    const char upper = dna_ascii_upper(base);
    if ((upper == 'A' || upper == 'C' || upper == 'G' || upper == 'T') &&
        ++usable >= required) {
      return true;
    }
  }
  return false;
}

template <std::size_t KmerLength>
auto encode_kmer(const std::string &seq, std::size_t start) -> std::uint64_t {
  std::uint64_t code = 0;
  for (std::size_t index = 0; index < KmerLength; ++index) {
    const char base = seq.at(start + index);
    std::uint64_t base_value = 0;
    switch (base) {
    case 'A':
    case 'a':
      base_value = 0;
      break;
    case 'C':
    case 'c':
      base_value = 1;
      break;
    case 'G':
    case 'g':
      base_value = 2;
      break;
    case 'T':
    case 't':
      base_value = 3;
      break;
    default:
      return static_cast<std::uint64_t>(-1); // N or invalid
    }
    code = (code << 2U) | base_value;
  }
  return code;
}

auto note_barcode_observation(AssayDetectionStats &stats,
                              const std::string &seq) -> void {
  constexpr std::size_t kPrefixLength = 16;
  constexpr std::size_t kMinReadLength = 26;
  constexpr std::size_t kMaxReadLength = 32;
  if (seq.size() < kMinReadLength || seq.size() > kMaxReadLength) {
    return;
  }
  const auto prefix = encode_kmer<kPrefixLength>(seq, 0);
  if (prefix == std::numeric_limits<std::uint64_t>::max()) {
    return;
  }
  std::uint64_t suffix = 1;
  for (std::size_t i = kPrefixLength; i < seq.size(); ++i) {
    suffix <<= 2U;
    switch (dna_ascii_upper(seq.at(i))) {
    case 'A':
      break;
    case 'C':
      suffix |= 1U;
      break;
    case 'G':
      suffix |= 2U;
      break;
    case 'T':
      suffix |= 3U;
      break;
    default:
      return;
    }
  }
  stats.r1_barcode_observations.emplace_back(prefix, suffix);
}

template <std::size_t KmerLength>
auto reverse_complement_code(std::uint64_t code) -> std::uint64_t {
  std::uint64_t reverse_code = 0;
  for (std::size_t index = 0; index < KmerLength; ++index) {
    const std::uint64_t base_value = (code >> (index * 2U)) & 3U;
    reverse_code = (reverse_code << 2U) | (3U - base_value);
  }
  return reverse_code;
}

template <std::size_t KmerLength>
auto canonical_kmer(std::uint64_t code) -> std::uint64_t {
  const std::uint64_t reverse_code = reverse_complement_code<KmerLength>(code);
  return code < reverse_code ? code : reverse_code;
}

template <std::size_t KmerLength>
auto low_complexity_kmer(std::uint64_t code) -> bool {
  static const auto entropy_terms = [] {
    std::array<double, KmerLength + 1> terms{};
    for (std::size_t i = 1; i <= KmerLength; ++i) {
      const double fraction = static_cast<double>(i) / KmerLength;
      terms.at(i) = -fraction * std::log2(fraction);
    }
    return terms;
  }();
  std::array<std::size_t, 4> counts{};
  for (std::size_t i = 0; i < KmerLength; ++i) {
    ++counts.at(static_cast<std::size_t>(code & 3U));
    code >>= 2U;
  }
  const double entropy = std::accumulate(
      counts.begin(), counts.end(), 0.0, [&](double total, std::size_t count) {
        return total + entropy_terms.at(count);
      });
  return entropy < kMinKmerEntropy;
}

auto parse_junction_transcript(const std::string &header) -> std::uint64_t {
  constexpr std::string_view prefix = ">RNA_JUNCTION_";
  const auto end = header.find('_', prefix.size());
  if (end == std::string::npos) {
    throw std::runtime_error("Invalid RNA junction reference header.");
  }
  const auto index_text = header.substr(prefix.size(), end - prefix.size());
  std::size_t parsed = 0;
  const auto transcript = std::stoul(index_text, &parsed);
  constexpr auto kTranscriptBits =
      static_cast<std::uint64_t>(std::numeric_limits<std::uint64_t>::digits);
  if (parsed != index_text.size() || transcript >= kTranscriptBits) {
    throw std::runtime_error("Invalid RNA junction transcript index.");
  }
  return std::uint64_t{1} << transcript;
}

auto has_non_acgtn_symbol_for_sampling(const std::string &read) -> bool {
  // Mirrors preprocessing: only upper-case ACGTN can use the short-read path.
  return std::ranges::any_of(read, [](char base) -> bool {
    if (base == '\r' || base == '\n') {
      return false;
    }
    return base != 'A' && base != 'C' && base != 'G' && base != 'T' &&
           base != 'N';
  });
}

auto remove_sample_cr(std::string &line, bool &stream_saw_crlf) -> void {
  if (!line.empty() && line.back() == '\r') {
    stream_saw_crlf = true;
    line.pop_back();
  }
}

// As remove_sample_cr, also counting the line's ending towards the default the
// archive will use for this stream.
auto take_sample_line_ending(const std::istream &stream, std::string &line,
                             bool &stream_saw_crlf, line_form_counts *forms)
    -> void {
  if (forms != nullptr && !stream.eof()) {
    if (!line.empty() && line.back() == '\r') {
      ++forms->crlf;
    } else {
      ++forms->lf;
    }
  }
  remove_sample_cr(line, stream_saw_crlf);
}

// True only when the lane path opens and yields at least one non-empty line.
// A non-empty path string alone must not force sc-* (missing/empty/unreadable).
auto readable_grouped_lane_present(const std::string &path) -> bool {
  if (path.empty()) {
    return false;
  }
  gzip_istream stream(path);
  if (!stream.is_open()) {
    return false;
  }
  std::string line;
  return static_cast<bool>(std::getline(stream, line)) && !line.empty();
}

// Peek R1 content so AssayDetector::detect works for FASTA without an explicit
// fasta_input flag (compression already passes the real flag to analyze_*).
auto peek_r1_is_fasta(const std::string &r1_path) -> bool {
  if (r1_path.empty()) {
    return false;
  }
  gzip_istream stream(r1_path);
  if (!stream.is_open()) {
    return false;
  }
  std::string line;
  bool saw_crlf = false;
  while (std::getline(stream, line)) {
    remove_sample_cr(line, saw_crlf);
    if (line.empty()) {
      continue;
    }
    return line.front() == '>';
  }
  return false;
}

auto effective_sampled_length(const std::string &seq) -> std::uint32_t {
  const std::uint32_t effective_len = static_cast<std::uint32_t>(
      (std::min)(seq.size(), static_cast<std::size_t>(
                                 std::numeric_limits<std::uint32_t>::max())));
  if (effective_len == 0) {
    return 0;
  }
  const std::uint8_t atac_info =
      detect_atac_adapter_tail_info(seq, effective_len);
  const std::uint32_t atac_strip = static_cast<unsigned>(atac_info) >> 1U;
  if (atac_strip > 0 && atac_strip < effective_len) {
    return effective_len - atac_strip;
  }
  const std::uint16_t rna_info = detect_rna_tail_info(seq, effective_len);
  const std::uint32_t rna_strip = static_cast<unsigned>(rna_info) >> 1U;
  if (rna_strip > 0 && rna_strip < effective_len) {
    return effective_len - rna_strip;
  }
  return effective_len;
}

auto note_base_composition(AssayDetectionStats &stats, const std::string &seq,
                           bool read1) -> void {
  for (const char base : seq) {
    const char upper = dna_ascii_upper(base);
    if (upper == 'C') {
      ++(read1 ? stats.r1_C : stats.r2_C);
    } else if (upper == 'T') {
      ++(read1 ? stats.r1_T : stats.r2_T);
    } else if (upper == 'G') {
      ++(read1 ? stats.r1_G : stats.r2_G);
    } else if (upper == 'A') {
      ++(read1 ? stats.r1_A : stats.r2_A);
    }
  }
}

auto note_lane_markers(AssayDetectionStats &stats, const std::string &seq,
                       std::uint8_t lane) -> void {
  if (has_atac_adapter(seq)) {
    if (lane == kSampleLaneR1) {
      stats.atac_adapters_r1++;
    } else if (lane == kSampleLaneR2) {
      stats.atac_adapters_r2++;
    } else {
      stats.atac_adapters_r3++;
    }
  } else if (stats.internal_atac_reads.at(lane).size() <
                 kMaxInternalAtacReadHashes &&
             has_full_atac_motif(seq)) {
    std::string normalized = seq;
    std::ranges::transform(normalized, normalized.begin(), dna_ascii_upper);
    const auto hash = std::hash<std::string>{}(normalized);
    auto &reads = stats.internal_atac_reads.at(lane);
    if (std::ranges::find(reads, hash) == reads.end()) {
      reads.push_back(hash);
    }
  }
  if (has_poly_a_tail(seq)) {
    if (lane == kSampleLaneR1) {
      stats.poly_a_tails_r1++;
    } else if (lane == kSampleLaneR2) {
      stats.poly_a_tails_r2++;
    } else {
      stats.poly_a_tails_r3++;
    }
  }
}

struct sampled_fastq_record {
  std::string header;
  std::string sequence;
};

auto read_fastq_record(std::istream &stream, sampled_fastq_record &record,
                       bool &stream_saw_crlf, line_form_counts *forms,
                       const char *invalid_message) -> bool {
  std::string plus_line;
  std::string quality_line;
  if (!std::getline(stream, record.header)) {
    return false;
  }
  take_sample_line_ending(stream, record.header, stream_saw_crlf, forms);
  if (record.header.empty() && input_exhausted(stream)) {
    return false;
  }
  const auto next_line = [&](std::string &line) -> bool {
    if (!std::getline(stream, line)) {
      return false;
    }
    take_sample_line_ending(stream, line, stream_saw_crlf, forms);
    return true;
  };
  if (!next_line(record.sequence) || !next_line(plus_line) ||
      !next_line(quality_line)) {
    throw std::runtime_error(invalid_message);
  }
  if (forms != nullptr) {
    if (plus_line == "+") {
      ++forms->bare_plus;
    } else if (plus_repeats_header(plus_line, record.header)) {
      ++forms->repeated_plus;
    }
  }
  return true;
}

auto read_fasta_record(std::istream &stream, std::string &pending_header,
                       std::string &header, std::string &seq,
                       bool &stream_saw_crlf, line_form_counts *forms) -> bool {
  header.clear();
  seq.clear();
  std::string line;
  if (!pending_header.empty()) {
    header = pending_header;
    pending_header.clear();
  } else {
    while (std::getline(stream, line)) {
      take_sample_line_ending(stream, line, stream_saw_crlf, forms);
      if (!line.empty() && line.front() == '>') {
        header = line;
        break;
      }
    }
  }
  if (header.empty()) {
    return false;
  }
  while (std::getline(stream, line)) {
    take_sample_line_ending(stream, line, stream_saw_crlf, forms);
    if (!line.empty() && line.front() == '>') {
      pending_header = line;
      break;
    }
    seq += line;
  }
  return true;
}

auto has_barcode_like_r1(const AssayDetectionStats &stats) -> bool {
  constexpr std::size_t kMinObservations = 1000;
  constexpr std::size_t kMinDistinctPrefixes = 100;
  constexpr std::size_t kMinDiversePrefixes = 50;
  constexpr double kMinEligibleFraction = 0.8;
  constexpr double kMinDiverseReadFraction = 0.25;
  const auto &observations = stats.r1_barcode_observations;
  const std::size_t sampled =
      std::min(stats.r1_lengths.size(),
               static_cast<std::size_t>(kDefaultSampleFragments));
  if (observations.size() < kMinObservations || sampled == 0 ||
      static_cast<double>(observations.size()) / static_cast<double>(sampled) <
          kMinEligibleFraction) {
    return false;
  }

  struct PrefixGroup {
    std::uint64_t first_suffix;
    std::size_t reads;
    bool diverse;
  };
  std::unordered_map<std::uint64_t, PrefixGroup> groups;
  for (const auto &[prefix, suffix] : observations) {
    const auto [it, inserted] =
        groups.try_emplace(prefix, PrefixGroup{
                                       .first_suffix = suffix,
                                       .reads = 1,
                                       .diverse = false,
                                   });
    if (!inserted) {
      ++it->second.reads;
      it->second.diverse =
          it->second.diverse || it->second.first_suffix != suffix;
    }
  }
  if (groups.size() < kMinDistinctPrefixes) {
    return false;
  }
  std::size_t diverse_groups = 0;
  std::size_t diverse_reads = 0;
  for (const auto &entry : groups) {
    const auto &group = entry.second;
    if (group.diverse) {
      ++diverse_groups;
      diverse_reads += group.reads;
    }
  }
  return diverse_groups >= kMinDiversePrefixes &&
         static_cast<double>(diverse_reads) /
                 static_cast<double>(observations.size()) >=
             kMinDiverseReadFraction;
}

auto mark_unparsed(AssayDetector::StartupAnalysisResult &result) -> void {
  result.assay_result.assay = "dna";
  result.assay_result.confidence = "low (no reads parsed)";
}

} // namespace

auto pick_specialty_assay(double bisulfite_score, double atac_score,
                          double rna_score, double min_score) -> const char * {
  struct Candidate {
    const char *name;
    double score;
    int tie_rank; // lower wins on equal score
  };
  const auto [bisulfite, atac, rna, minimum] =
      std::make_tuple(bisulfite_score, atac_score, rna_score, min_score);
  const std::array<Candidate, 3> candidates{
      {
          Candidate{.name = "atac", .score = atac, .tie_rank = 0},
          Candidate{.name = "rna", .score = rna, .tie_rank = 1},
          Candidate{.name = "bisulfite", .score = bisulfite, .tie_rank = 2},
      },
  };

  const Candidate *best = nullptr;
  for (const Candidate &candidate : candidates) {
    if (candidate.score < minimum) {
      continue;
    }
    if (best == nullptr || candidate.score > best->score ||
        (candidate.score == best->score &&
         candidate.tie_rank < best->tie_rank)) {
      best = &candidate;
    }
  }
  return best != nullptr ? best->name : nullptr;
}

auto detect_single_cell_layout(const AssayDetectionStats &stats,
                               bool explicit_sc_layout)
    -> SingleCellDetectionEvidence {
  SingleCellDetectionEvidence result;
  result.is_single_cell = explicit_sc_layout;

  if (explicit_sc_layout) {
    result.evidence.emplace_back("explicit lanes");
    result.indicator_count++;
  }

  if (stats.total_reads == 0) {
    return result;
  }

  constexpr double kSingleCellTagFraction = 0.5;
  const double cb_tag_frac = static_cast<double>(stats.headers_with_cb_tag) /
                             static_cast<double>(stats.total_reads);
  if (cb_tag_frac > kSingleCellTagFraction) {
    result.is_single_cell = true;
    result.indicator_count++;
    result.evidence.emplace_back("CB tags");
  }

  const double umi_tag_frac = static_cast<double>(stats.headers_with_umi_tag) /
                              static_cast<double>(stats.total_reads);
  if (umi_tag_frac > kSingleCellTagFraction) {
    result.is_single_cell = true;
    result.indicator_count++;
    result.evidence.emplace_back("UMI tags");
  }

  if (has_barcode_like_r1(stats)) {
    result.is_single_cell = true;
    result.indicator_count++;
    result.evidence.emplace_back("barcode-like R1 prefixes");
  }

  if (!stats.r1_lengths.empty() && !stats.r2_lengths.empty()) {
    std::vector<int> r1_copy = stats.r1_lengths;
    std::vector<int> r2_copy = stats.r2_lengths;
    std::nth_element(r1_copy.begin(),
                     r1_copy.begin() +
                         static_cast<std::ptrdiff_t>(r1_copy.size() / 2),
                     r1_copy.end());
    std::nth_element(r2_copy.begin(),
                     r2_copy.begin() +
                         static_cast<std::ptrdiff_t>(r2_copy.size() / 2),
                     r2_copy.end());
    const int med_r1 = r1_copy.at(r1_copy.size() / 2);
    const int med_r2 = r2_copy.at(r2_copy.size() / 2);

    constexpr int kBarcodeLikeMaxLength = 45;
    constexpr int kMinBarcodeReadLengthDifference = 30;
    if (med_r1 <= kBarcodeLikeMaxLength &&
        (med_r2 - med_r1) >= kMinBarcodeReadLengthDifference) {
      result.is_single_cell = true;
      result.indicator_count++;
      result.evidence.emplace_back("read length asymmetry");
    }
  }

  return result;
}

auto AssayDetector::add_junction_reference(const std::string &sequence,
                                           std::uint64_t transcript) -> void {
  if (sequence.length() != kJunctionKmerLength) {
    throw std::runtime_error("Invalid RNA junction reference sequence.");
  }
  const auto code = encode_kmer<kJunctionKmerLength>(sequence, 0);
  if (code == std::numeric_limits<std::uint64_t>::max()) {
    throw std::runtime_error("Invalid RNA junction reference bases.");
  }
  const auto canonical = canonical_kmer<kJunctionKmerLength>(code);
  if (low_complexity_kmer<kJunctionKmerLength>(canonical)) {
    return;
  }
  const auto [it, inserted] =
      junction_kmer_index_.emplace(canonical, transcript);
  if (!inserted && it->second != transcript) {
    throw std::runtime_error("Ambiguous RNA junction reference k-mer.");
  }
}

auto AssayDetector::load_reference() -> void {
  if (reference_loaded_ || reference_load_attempted_) {
    return;
  }
  reference_load_attempted_ = true;

  const std::span<const unsigned char> compressed = embedded_reference();
  const std::size_t uncompressed_size = embedded_reference_uncompressed_size();
  std::string raw(uncompressed_size, '\0');
  z_stream stream{};
  // Adding 16 selects the gzip wrapper, the only one CMake can generate.
  int zlib_rc = inflateInit2(&stream, 16 + MAX_WBITS);
  if (zlib_rc == Z_OK) {
    // zlib's legacy stream API does not express its read-only input.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
    stream.next_in = const_cast<Bytef *>(compressed.data());
    stream.avail_in = static_cast<uInt>(compressed.size());
    // zlib writes bytes into the string's contiguous character buffer.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    stream.next_out = reinterpret_cast<Bytef *>(raw.data());
    stream.avail_out = static_cast<uInt>(raw.size());
    zlib_rc = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
  }
  if (zlib_rc != Z_STREAM_END || stream.total_out != uncompressed_size) {
    throw std::runtime_error("Assay reference inflate failed (zlib rc=" +
                             std::to_string(zlib_rc) + ")");
  }

  std::istringstream in(std::move(raw));
  std::string line;
  BlockID current_block = BlockID::NONE;
  std::string current_seq;
  std::uint64_t current_junction_transcript = 0;
  constexpr auto kmer_length = static_cast<std::size_t>(kKmerSize);

  const auto insert_kmer = [&](std::uint64_t canonical, BlockID block) -> void {
    // Avoid last-wins collisions that blur exon/promoter/intron scores:
    // specialty labels that disagree become AMBIGUOUS (ignored at score time);
    // backbone never overwrites specialty; specialty may replace backbone.
    const auto found = kmer_index_.find(canonical);
    if (found == kmer_index_.end()) {
      kmer_index_.emplace(canonical, block);
      return;
    }
    if (found->second == block || found->second == BlockID::AMBIGUOUS) {
      return;
    }
    if (found->second == BlockID::GENOME_BACKBONE) {
      if (block != BlockID::GENOME_BACKBONE) {
        found->second = block;
      }
      return;
    }
    if (block == BlockID::GENOME_BACKBONE) {
      return;
    }
    found->second = BlockID::AMBIGUOUS;
  };

  const auto process_seq = [&]() -> void {
    if (current_block == BlockID::RNA_JUNCTION) {
      add_junction_reference(current_seq, current_junction_transcript);
      return;
    }
    if (current_seq.length() >= kmer_length && current_block != BlockID::NONE) {
      for (std::size_t offset = 0; offset <= current_seq.length() - kmer_length;
           offset += kReferenceKmerStep) {
        const std::uint64_t code =
            encode_kmer<kmer_length>(current_seq, offset);
        if (code != std::numeric_limits<std::uint64_t>::max() &&
            !low_complexity_kmer<kmer_length>(code)) {
          insert_kmer(canonical_kmer<kmer_length>(code), current_block);
        }
      }
    }
  };

  while (std::getline(in, line)) {
    if (line.empty()) {
      continue;
    }
    if (line.at(0) == '>') {
      process_seq();
      current_seq.clear();
      if (line.starts_with(">RNA_JUNCTION_")) {
        current_junction_transcript = parse_junction_transcript(line);
        current_block = BlockID::RNA_JUNCTION;
      } else if (text_contains(line, "RNA_EXON")) {
        current_block = BlockID::RNA_EXON;
      } else if (text_contains(line, "ATAC_PROMOTER")) {
        current_block = BlockID::ATAC_PROMOTER;
      } else if (text_contains(line, "DNA_INTRON_CTRL")) {
        current_block = BlockID::INTRON_CTRL;
      } else if (text_contains(line, "GENOME_BACKBONE")) {
        current_block = BlockID::GENOME_BACKBONE;
      } else {
        current_block = BlockID::NONE;
      }
    } else {
      current_seq += line;
    }
  }
  process_seq();
  reference_loaded_ = true;
}

auto AssayDetector::note_kmer_hits(AssayDetectionStats &stats,
                                   const std::string &seq, std::uint8_t lane,
                                   bool dense_short_reads) -> void {
  constexpr auto kmer_length = static_cast<std::size_t>(kKmerSize);
  if (!reference_loaded_ || seq.length() < kmer_length) {
    return;
  }
  const bool dense = dense_short_reads && seq.length() > kmer_length &&
                     seq.length() < kmer_length + kReadKmerStep;
  bool sampled = false;
  bool rna_hit = false;
  bool atac_hit = false;
  bool intron_hit = false;
  const std::size_t step = dense ? 1 : kReadKmerStep;
  for (std::size_t offset = 0; offset <= seq.length() - kmer_length;
       offset += step) {
    const std::uint64_t code = encode_kmer<kmer_length>(seq, offset);
    if (code == std::numeric_limits<std::uint64_t>::max()) {
      continue;
    }
    const std::uint64_t canonical = canonical_kmer<kmer_length>(code);
    sampled = true;
    if (!dense) {
      stats.total_sampled_kmers++;
    }
    const auto found = kmer_index_.find(canonical);
    if (found == kmer_index_.end()) {
      continue;
    }
    switch (found->second) {
    case BlockID::RNA_EXON:
      if (dense) {
        rna_hit = true;
      } else {
        ++stats.rna_hits;
      }
      break;
    case BlockID::ATAC_PROMOTER:
      if (dense) {
        atac_hit = true;
      } else {
        ++stats.atac_hits;
      }
      break;
    case BlockID::INTRON_CTRL:
      if (dense) {
        intron_hit = true;
      } else {
        ++stats.intron_hits;
      }
      break;
    default:
      // GENOME_BACKBONE / AMBIGUOUS / NONE: no specialty credit
      break;
    }
  }
  if (dense) {
    stats.total_sampled_kmers += sampled ? 1 : 0;
    stats.rna_hits += rna_hit ? 1 : 0;
    stats.atac_hits += atac_hit ? 1 : 0;
    stats.intron_hits += intron_hit ? 1 : 0;
  }
  if (seq.length() < kJunctionKmerLength) {
    return;
  }
  std::uint64_t matched_transcripts = 0;
  for (std::size_t offset = 0; offset <= seq.length() - kJunctionKmerLength;
       offset += kReadKmerStep) {
    const auto code = encode_kmer<kJunctionKmerLength>(seq, offset);
    if (code == std::numeric_limits<std::uint64_t>::max()) {
      continue;
    }
    const auto found =
        junction_kmer_index_.find(canonical_kmer<kJunctionKmerLength>(code));
    if (found != junction_kmer_index_.end()) {
      matched_transcripts |= found->second;
    }
  }
  if (matched_transcripts == 0) {
    return;
  }
  stats.rna_junction_transcripts |= matched_transcripts;
  stats.rna_junction_transcripts_by_lane.at(lane) |= matched_transcripts;
  if (lane == kSampleLaneR1) {
    ++stats.rna_junction_reads_r1;
  } else if (lane == kSampleLaneR2) {
    ++stats.rna_junction_reads_r2;
  } else {
    ++stats.rna_junction_reads_r3;
  }
}

auto AssayDetector::record_startup_sequence(AssayDetectionStats &stats,
                                            input_detection_summary &summary,
                                            const std::string &header,
                                            const std::string &seq,
                                            std::uint8_t lane,
                                            bool dense_short_reads) -> void {
  const auto fields = std::make_tuple(std::cref(header), std::cref(seq));
  const std::string &header_text = std::get<0>(fields);
  const std::string &sequence = std::get<1>(fields);

  // Long-mode routing uses max_read_length. Prefer the post-strip estimate
  // (Tn5 / poly-A tails that strip would remove) so a just-over-511 read that
  // would shrink under assay strip does not force long mode from sampling
  // alone. If strip never arms, preprocess retry still catches oversize.
  const std::uint32_t effective_len = effective_sampled_length(sequence);
  if (effective_len > 0) {
    summary.max_read_length = std::max(summary.max_read_length, effective_len);
  }
  if (!summary.contains_non_acgtn_symbols &&
      has_non_acgtn_symbol_for_sampling(sequence)) {
    summary.contains_non_acgtn_symbols = true;
  }

  // R3 is chemistry-only: adapters/poly-A/kmers influence base assay, but
  // barcode-ish I1/I2 are not sampled here, and R3 must not pollute PE
  // bisulfite composition, R1/R2 length asymmetry, or CB/UMI tag fractions
  // (R3 is not counted in total_reads).
  if (lane != kSampleLaneR3) {
    if (text_contains(header_text, "CB:Z:")) {
      stats.headers_with_cb_tag++;
    }
    if (text_contains(header_text, "UB:Z:") ||
        text_contains(header_text, "UR:Z:") ||
        text_contains(header_text, "UMI:")) {
      stats.headers_with_umi_tag++;
    }
  }

  if (lane == kSampleLaneR1) {
    stats.r1_lengths.push_back(static_cast<int>(sequence.length()));
    if (summary.sampled_fragments < kDefaultSampleFragments) {
      note_barcode_observation(stats, sequence);
    }
  } else if (lane == kSampleLaneR2) {
    stats.r2_lengths.push_back(static_cast<int>(sequence.length()));
  } else {
    stats.r3_lengths.push_back(static_cast<int>(sequence.length()));
  }

  if (lane != kSampleLaneR3) {
    note_base_composition(stats, sequence, lane == kSampleLaneR1);
  }
  note_lane_markers(stats, sequence, lane);
  note_kmer_hits(stats, sequence, lane, dense_short_reads);
}

auto AssayDetector::sample_fastq_mates(
    const std::string &read1_path, const std::string &read2_path,
    bool paired_end, bool adaptive_sampling, bool window_fallback,
    bool sample_to_limit, bool dense_short_reads, bool &stopped_for_target,
    std::vector<AssayDetectionStats> &windows, StartupAnalysisResult &result)
    -> bool {
  const auto inputs =
      std::make_tuple(std::cref(read1_path), std::cref(read2_path));
  const std::string &input1 = std::get<0>(inputs);
  const std::string &input2 = std::get<1>(inputs);
  gzip_istream r1_stream(input1);
  if (!r1_stream.is_open()) {
    mark_unparsed(result);
    return false;
  }
  gzip_istream r2_stream;
  if (paired_end) {
    r2_stream.open(input2);
    if (!r2_stream.is_open()) {
      mark_unparsed(result);
      return false;
    }
  }

  const std::uint64_t limit =
      adaptive_sampling ? kMaxSampleFragments : kDefaultSampleFragments;
  std::uint64_t usable_fragments = 0;
  for (std::uint64_t sampled = 0; sampled < limit; ++sampled) {
    sampled_fastq_record record_1;
    if (!read_fastq_record(r1_stream, record_1,
                           result.input_summary.use_crlf_by_stream.at(0),
                           &result.input_summary.sampled_forms.at(0),
                           "Invalid FASTQ while sampling startup reads.")) {
      break;
    }
    if (window_fallback && sampled > 0 &&
        sampled % kAssayWindowFragments == 0) {
      windows.emplace_back();
    }
    AssayDetectionStats &stats = windows.back();
    record_startup_sequence(stats, result.input_summary, record_1.header,
                            record_1.sequence, kSampleLaneR1,
                            dense_short_reads);

    bool usable =
        adaptive_sampling && has_usable_sample_bases(record_1.sequence);
    if (paired_end) {
      sampled_fastq_record record_2;
      if (!read_fastq_record(r2_stream, record_2,
                             result.input_summary.use_crlf_by_stream.at(1),
                             &result.input_summary.sampled_forms.at(1),
                             "Invalid FASTQ while sampling startup reads.")) {
        throw std::runtime_error(
            "Paired-end input truncated during startup sampling.");
      }
      record_startup_sequence(stats, result.input_summary, record_2.header,
                              record_2.sequence, kSampleLaneR2,
                              dense_short_reads);
      note_bisulfite_pair(stats, record_1.sequence, record_2.sequence);
      usable = usable || (adaptive_sampling &&
                          has_usable_sample_bases(record_2.sequence));
    }

    stats.total_reads++;
    result.input_summary.sampled_fragments++;
    usable_fragments += usable ? 1 : 0;
    if (!sample_to_limit && sampled + 1 >= kDefaultSampleFragments &&
        usable_fragments >= kDefaultSampleFragments) {
      stopped_for_target = true;
      break;
    }
  }
  return true;
}

auto AssayDetector::sample_fasta_mates(
    const std::string &read1_path, const std::string &read2_path,
    bool paired_end, bool adaptive_sampling, bool window_fallback,
    bool sample_to_limit, bool dense_short_reads, bool &stopped_for_target,
    std::vector<AssayDetectionStats> &windows, StartupAnalysisResult &result)
    -> bool {
  const auto inputs =
      std::make_tuple(std::cref(read1_path), std::cref(read2_path));
  const std::string &input1 = std::get<0>(inputs);
  const std::string &input2 = std::get<1>(inputs);
  gzip_istream r1_stream(input1);
  if (!r1_stream.is_open()) {
    mark_unparsed(result);
    return false;
  }
  gzip_istream r2_stream;
  if (paired_end) {
    r2_stream.open(input2);
    if (!r2_stream.is_open()) {
      mark_unparsed(result);
      return false;
    }
  }

  std::string pending_header_1;
  std::string pending_header_2;
  const std::uint64_t limit =
      adaptive_sampling ? kMaxSampleFragments : kDefaultSampleFragments;
  std::uint64_t usable_fragments = 0;
  for (std::uint64_t sampled = 0; sampled < limit; ++sampled) {
    std::string header_1;
    std::string seq_1;
    if (!read_fasta_record(r1_stream, pending_header_1, header_1, seq_1,
                           result.input_summary.use_crlf_by_stream.at(0),
                           &result.input_summary.sampled_forms.at(0))) {
      break;
    }
    if (window_fallback && sampled > 0 &&
        sampled % kAssayWindowFragments == 0) {
      windows.emplace_back();
    }
    AssayDetectionStats &stats = windows.back();
    record_startup_sequence(stats, result.input_summary, header_1, seq_1,
                            kSampleLaneR1, dense_short_reads);

    bool usable = adaptive_sampling && has_usable_sample_bases(seq_1);
    if (paired_end) {
      std::string header_2;
      std::string seq_2;
      if (!read_fasta_record(r2_stream, pending_header_2, header_2, seq_2,
                             result.input_summary.use_crlf_by_stream.at(1),
                             &result.input_summary.sampled_forms.at(1))) {
        throw std::runtime_error(
            "Paired-end FASTA input truncated during startup sampling.");
      }
      record_startup_sequence(stats, result.input_summary, header_2, seq_2,
                              kSampleLaneR2, dense_short_reads);
      note_bisulfite_pair(stats, seq_1, seq_2);
      usable = usable || (adaptive_sampling && has_usable_sample_bases(seq_2));
    }

    stats.total_reads++;
    result.input_summary.sampled_fragments++;
    usable_fragments += usable ? 1 : 0;
    if (!sample_to_limit && sampled + 1 >= kDefaultSampleFragments &&
        usable_fragments >= kDefaultSampleFragments) {
      stopped_for_target = true;
      break;
    }
  }
  return true;
}

auto AssayDetector::sample_grouped_r3(const std::string &read3_path,
                                      bool fasta_input, bool window_fallback,
                                      bool dense_short_reads,
                                      std::vector<AssayDetectionStats> &windows,
                                      StartupAnalysisResult &result) -> void {
  // Multiome R3 carries genomic chemistry (e.g. ATAC adapters) that R1/R2 may
  // lack; sample it for assay signals. I1/I2 stay layout-only (barcodes).
  if (!readable_grouped_lane_present(read3_path)) {
    return;
  }
  gzip_istream r3_stream(read3_path);
  if (!r3_stream.is_open()) {
    return;
  }
  bool r3_crlf = false;
  const std::uint64_t limit =
      std::max(kDefaultSampleFragments, result.input_summary.sampled_fragments);
  if (!fasta_input) {
    for (std::uint64_t sampled = 0; sampled < limit; ++sampled) {
      sampled_fastq_record record;
      if (!read_fastq_record(
              r3_stream, record, r3_crlf, nullptr,
              "Invalid FASTQ while sampling grouped R3 reads.")) {
        break;
      }
      const auto index = window_fallback ? sampled / kAssayWindowFragments : 0;
      record_startup_sequence(
          windows.at(static_cast<std::size_t>(index)), result.input_summary,
          record.header, record.sequence, kSampleLaneR3, dense_short_reads);
    }
    return;
  }

  std::string pending_header;
  for (std::uint64_t sampled = 0; sampled < limit; ++sampled) {
    std::string header;
    std::string seq;
    if (!read_fasta_record(r3_stream, pending_header, header, seq, r3_crlf,
                           nullptr)) {
      break;
    }
    const auto index = window_fallback ? sampled / kAssayWindowFragments : 0;
    record_startup_sequence(windows.at(static_cast<std::size_t>(index)),
                            result.input_summary, header, seq, kSampleLaneR3,
                            dense_short_reads);
  }
}

auto AssayDetector::analyze_startup_sample(
    const std::string &r1_path, const std::string &r2_path,
    const std::string &r3_path, const std::string &i1_path,
    const std::string &i2_path, const bool paired_end, const bool fasta_input,
    const bool adaptive_sampling, const bool window_fallback)
    -> AssayDetector::StartupAnalysisResult {
  const auto lane_paths = std::make_tuple(
      std::cref(r1_path), std::cref(r2_path), std::cref(r3_path),
      std::cref(i1_path), std::cref(i2_path));
  const std::string &read1_path = std::get<0>(lane_paths);
  const std::string &read2_path = std::get<1>(lane_paths);
  const std::string &read3_path = std::get<2>(lane_paths);
  const std::string &index1_path = std::get<3>(lane_paths);
  const std::string &index2_path = std::get<4>(lane_paths);

  const bool explicit_sc = readable_grouped_lane_present(read3_path) ||
                           readable_grouped_lane_present(index1_path) ||
                           readable_grouped_lane_present(index2_path);

  load_reference();

  StartupAnalysisResult result;
  const bool collect_windows = adaptive_sampling && window_fallback;
  std::vector<AssayDetectionStats> windows(1);
  bool stopped_for_target = false;
  const auto sample = [&](bool sample_to_limit, bool dense_short_reads) {
    return fasta_input
               ? sample_fasta_mates(read1_path, read2_path, paired_end,
                                    adaptive_sampling, collect_windows,
                                    sample_to_limit, dense_short_reads,
                                    stopped_for_target, windows, result)
               : sample_fastq_mates(read1_path, read2_path, paired_end,
                                    adaptive_sampling, collect_windows,
                                    sample_to_limit, dense_short_reads,
                                    stopped_for_target, windows, result);
  };
  if (!sample(false, false)) {
    return result;
  }
  sample_grouped_r3(read3_path, fasta_input, collect_windows, false, windows,
                    result);
  AssayDetectionStats stats = merge_sample_stats(windows);
  result.assay_result = evaluate_stages(stats, explicit_sc);
  const bool extend_sample =
      collect_windows && stopped_for_target &&
      result.input_summary.sampled_fragments < kMaxSampleFragments;
  const auto has_short_reads = [](const std::vector<int> &lengths) {
    return std::ranges::any_of(lengths, [](int length) {
      return length > kKmerSize &&
             length < kKmerSize + static_cast<int>(kReadKmerStep);
    });
  };
  const bool dense_retry =
      adaptive_sampling && reference_loaded_ &&
      (has_short_reads(stats.r1_lengths) || has_short_reads(stats.r2_lengths) ||
       has_short_reads(stats.r3_lengths));
  if (result.assay_result.assay == "dna" && (extend_sample || dense_retry)) {
    result = {};
    windows.clear();
    windows.emplace_back();
    stopped_for_target = false;
    if (!sample(extend_sample, true)) {
      throw std::runtime_error(
          "Unable to reopen input for extended assay sampling.");
    }
    sample_grouped_r3(read3_path, fasta_input, collect_windows, true, windows,
                      result);
    stats = merge_sample_stats(windows);
    result.assay_result = evaluate_stages(stats, explicit_sc);
  }
  if (!collect_windows ||
      result.input_summary.sampled_fragments != kMaxSampleFragments ||
      result.assay_result.assay != "dna") {
    return result;
  }

  constexpr std::array<std::string_view, 3> assays{"bisulfite", "atac", "rna"};
  std::array<std::size_t, assays.size()> votes{};
  for (const auto &window : windows) {
    const auto window_result = evaluate_stages(window, false);
    std::string_view assay = window_result.assay;
    if (assay.starts_with("sc-")) {
      assay.remove_prefix(3);
    }
    for (std::size_t i = 0; i < assays.size(); ++i) {
      if (assay == assays.at(i)) {
        ++votes.at(i);
      }
    }
  }

  const auto best = *std::ranges::max_element(votes);
  if (best == 0) {
    return result;
  }
  const std::string vote_summary =
      "25,000-fragment window votes: bisulfite=" + std::to_string(votes.at(0)) +
      ", atac=" + std::to_string(votes.at(1)) +
      ", rna=" + std::to_string(votes.at(2));
  if (std::ranges::count(votes, best) != 1) {
    result.assay_result.confidence =
        "low (conflicting " + vote_summary + "; default)";
    return result;
  }
  const auto winner =
      static_cast<std::size_t>(std::ranges::find(votes, best) - votes.begin());
  const bool single_cell =
      detect_single_cell_layout(stats, explicit_sc).is_single_cell;
  result.assay_result.assay =
      (single_cell ? "sc-" : "") + std::string(assays.at(winner));
  result.assay_result.confidence = "low (" + vote_summary + ")";
  return result;
}

auto AssayDetector::detect_sample(SpringReader &reads, SpringReader *read3,
                                  bool explicit_sc_layout) -> DetectionResult {
  load_reference();
  AssayDetectionStats stats;
  input_detection_summary summary;
  ReadRecord first;
  if (reads.paired_end()) {
    ReadRecord second;
    while (reads.next(first, second)) {
      record_startup_sequence(stats, summary, first.id, first.sequence,
                              kSampleLaneR1, true);
      record_startup_sequence(stats, summary, second.id, second.sequence,
                              kSampleLaneR2, true);
      note_bisulfite_pair(stats, first.sequence, second.sequence);
      ++stats.total_reads;
    }
  } else {
    while (reads.next(first)) {
      record_startup_sequence(stats, summary, first.id, first.sequence,
                              kSampleLaneR1, true);
      ++stats.total_reads;
    }
  }
  if (stats.total_reads == 0) {
    throw std::runtime_error("Cannot detect an assay from an empty archive.");
  }
  if (read3 != nullptr) {
    while (read3->next(first)) {
      record_startup_sequence(stats, summary, first.id, first.sequence,
                              kSampleLaneR3, true);
    }
  }
  return evaluate_stages(stats, explicit_sc_layout);
}

auto AssayDetector::evaluate_stages(const AssayDetectionStats &stats,
                                    bool explicit_sc_layout) const
    -> AssayDetector::DetectionResult {
  DetectionResult res;
  if (stats.total_reads == 0) {
    res.assay = "dna";
    res.confidence = "low (no reads parsed)";
    return res;
  }

  const BisulfiteDetectionScore bisulfite = score_bisulfite_assay(stats);
  const AssayScoreBreakdown atac = score_atac_assay(stats, reference_loaded_);
  constexpr int kBisulfiteScoreToSuppressPolyA = 30;
  const AssayScoreBreakdown rna = score_rna_assay(
      stats, reference_loaded_,
      bisulfite.breakdown.score > kBisulfiteScoreToSuppressPolyA);

  res.c_ratio = bisulfite.c_ratio;
  res.g_ratio = bisulfite.g_ratio;
  res.depleted_base_by_stream.at(0) = bisulfite.depleted_base_by_stream.at(0);
  res.depleted_base_by_stream.at(1) = bisulfite.depleted_base_by_stream.at(1);

  const double bisulfite_score = bisulfite.breakdown.score;
  const double atac_score = atac.score;
  const double rna_score = rna.score;

  std::vector<std::string> evidence;

  std::string base_assay;
  std::string confidence_level;

  const char *specialty =
      pick_specialty_assay(bisulfite_score, atac_score, rna_score);
  if (specialty == nullptr) {
    base_assay = "dna";
    confidence_level = "low";
    evidence.emplace_back("default");
    evidence.insert(evidence.end(), atac.evidence.begin(), atac.evidence.end());
  } else if (std::string_view(specialty) == "bisulfite") {
    base_assay = "bisulfite";
    constexpr double kHighBisulfiteScore = 70.0;
    confidence_level =
        (bisulfite_score >= kHighBisulfiteScore) ? "high" : "medium";
    evidence = bisulfite.breakdown.evidence;
  } else if (std::string_view(specialty) == "atac") {
    base_assay = "atac";
    constexpr double kHighAtacScore = 70.0;
    confidence_level = (atac_score >= kHighAtacScore) ? "high" : "medium";
    evidence = atac.evidence;
  } else {
    base_assay = "rna";
    constexpr double kHighRnaScore = 60.0;
    const bool weak_only = rna.evidence.size() == 1 &&
                           rna.evidence.front() == kWeakCombinedRnaEvidence;
    confidence_level = (rna_score >= kHighRnaScore) ? "high" : "medium";
    if (weak_only) {
      confidence_level = "low";
    }
    evidence = rna.evidence;
  }

  SingleCellDetectionEvidence sc_layout =
      detect_single_cell_layout(stats, explicit_sc_layout);

  // Only rna/atac/bisulfite have sc-* CLI/transform counterparts. Prefixing
  // dna would invent "sc-dna", which is not a -y choice and arms nothing.
  const bool promote_to_sc = sc_layout.is_single_cell &&
                             (base_assay == "rna" || base_assay == "atac" ||
                              base_assay == "bisulfite");
  res.assay = promote_to_sc ? ("sc-" + base_assay) : base_assay;

  // Build confidence string
  std::string confidence_detail;
  for (std::size_t index = 0; index < evidence.size(); ++index) {
    if (index > 0) {
      confidence_detail += ", ";
    }
    confidence_detail += evidence.at(index);
  }

  if (promote_to_sc && sc_layout.indicator_count > 0) {
    confidence_detail += "; sc: ";
    for (std::size_t index = 0; index < sc_layout.evidence.size(); ++index) {
      if (index > 0) {
        confidence_detail += ", ";
      }
      confidence_detail += sc_layout.evidence.at(index);
    }
  }

  if (base_assay == "dna" &&
      std::ranges::find(sc_layout.evidence, "barcode-like R1 prefixes") !=
          sc_layout.evidence.end()) {
    confidence_detail += "; sc layout candidate: barcode-like R1 prefixes";
  }

  res.confidence = confidence_level + " (" + confidence_detail + ")";

  return res;
}

auto AssayDetector::detect(const std::string &r1_path,
                           const std::string &r2_path,
                           const std::string &r3_path,
                           const std::string &i1_path,
                           const std::string &i2_path)
    -> AssayDetector::DetectionResult {
  const bool fasta_input = peek_r1_is_fasta(r1_path);
  return analyze_startup_sample(r1_path, r2_path, r3_path, i1_path, i2_path,
                                !r2_path.empty(), fasta_input)
      .assay_result;
}

} // namespace spring
