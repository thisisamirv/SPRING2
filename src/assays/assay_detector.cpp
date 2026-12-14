// Implements assay detection heuristics and startup sampling used for
// automatic assay classification during compression.

#include "assay_detector.h"
#include "assay_atac.h"
#include "assay_bisulfite.h"
#include "assay_rna.h"
#include "dna_utils.h"
#include "io_utils.h"
#include "progress.h"
#include <algorithm>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include <zlib.h>

namespace spring {

namespace {

// Encode 17-mer to a 34-bit integer
uint64_t encode_kmer(const std::string &seq, size_t start, int k) {
  uint64_t code = 0;
  for (int i = 0; i < k; ++i) {
    char c = seq[start + i];
    uint64_t val = 0;
    switch (c) {
    case 'A':
    case 'a':
      val = 0;
      break;
    case 'C':
    case 'c':
      val = 1;
      break;
    case 'G':
    case 'g':
      val = 2;
      break;
    case 'T':
    case 't':
      val = 3;
      break;
    default:
      return static_cast<uint64_t>(-1); // N or invalid
    }
    code = (code << 2) | val;
  }
  return code;
}

uint64_t reverse_complement_code(uint64_t code, int k) {
  uint64_t rc = 0;
  for (int i = 0; i < k; ++i) {
    uint64_t val = (code >> (i * 2)) & 3;
    rc = (rc << 2) | (3 - val);
  }
  return rc;
}

uint64_t canonical_kmer(uint64_t code, int k) {
  uint64_t rc = reverse_complement_code(code, k);
  return code < rc ? code : rc;
}

bool has_non_acgtn_symbol_for_sampling(const std::string &read) {
  return std::ranges::any_of(read, [](char base) {
    if (base == '\r' || base == '\n' || base == ' ')
      return false;
    const char upper = dna_ascii_upper(base);
    return upper != 'A' && upper != 'C' && upper != 'G' && upper != 'T' &&
           upper != 'N';
  });
}

void remove_sample_cr(std::string &line, bool &stream_saw_crlf) {
  if (!line.empty() && line.back() == '\r') {
    stream_saw_crlf = true;
    line.pop_back();
  }
}

// True only when the lane path opens and yields at least one non-empty line.
// A non-empty path string alone must not force sc-* (missing/empty/unreadable).
bool readable_grouped_lane_present(const std::string &path) {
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
bool peek_r1_is_fasta(const std::string &r1_path) {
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

} // namespace

const char *pick_specialty_assay(double bisulfite_score, double atac_score,
                                 double rna_score, double min_score) {
  struct Candidate {
    const char *name;
    double score;
    int tie_rank; // lower wins on equal score
  };
  const Candidate candidates[] = {
      {"atac", atac_score, 0},
      {"rna", rna_score, 1},
      {"bisulfite", bisulfite_score, 2},
  };

  const Candidate *best = nullptr;
  for (const Candidate &candidate : candidates) {
    if (candidate.score < min_score) {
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

SingleCellDetectionEvidence
detect_single_cell_layout(const AssayDetectionStats &stats,
                          bool explicit_sc_layout) {
  SingleCellDetectionEvidence result;
  result.is_single_cell = explicit_sc_layout;

  if (explicit_sc_layout) {
    result.evidence.emplace_back("explicit lanes");
    result.indicator_count++;
  }

  if (stats.total_reads == 0) {
    return result;
  }

  const double cb_tag_frac =
      static_cast<double>(stats.headers_with_cb_tag) / stats.total_reads;
  if (cb_tag_frac > 0.5) {
    result.is_single_cell = true;
    result.indicator_count++;
    result.evidence.emplace_back("CB tags");
  }

  const double umi_tag_frac =
      static_cast<double>(stats.headers_with_umi_tag) / stats.total_reads;
  if (umi_tag_frac > 0.5) {
    result.is_single_cell = true;
    result.indicator_count++;
    result.evidence.emplace_back("UMI tags");
  }

  if (!stats.r1_lengths.empty() && !stats.r2_lengths.empty()) {
    std::vector<int> r1_copy = stats.r1_lengths;
    std::vector<int> r2_copy = stats.r2_lengths;
    std::nth_element(r1_copy.begin(), r1_copy.begin() + r1_copy.size() / 2,
                     r1_copy.end());
    std::nth_element(r2_copy.begin(), r2_copy.begin() + r2_copy.size() / 2,
                     r2_copy.end());
    const int med_r1 = r1_copy[r1_copy.size() / 2];
    const int med_r2 = r2_copy[r2_copy.size() / 2];

    if (med_r1 <= 45 && (med_r2 - med_r1) >= 30) {
      result.is_single_cell = true;
      result.indicator_count++;
      result.evidence.emplace_back("read length asymmetry");
    }
  }

  return result;
}

// Declared in generated/reference_data.cpp
extern const unsigned char kEmbeddedReference[];
extern const std::size_t kEmbeddedReferenceCompressedSize;
extern const std::size_t kEmbeddedReferenceUncompressedSize;

void AssayDetector::load_reference() {
  if (reference_loaded_ || reference_load_attempted_)
    return;
  reference_load_attempted_ = true;

  std::string raw(kEmbeddedReferenceUncompressedSize, '\0');
  uLongf dest_len = static_cast<uLongf>(kEmbeddedReferenceUncompressedSize);
  const int zlib_rc = uncompress(
      reinterpret_cast<Bytef *>(raw.data()), &dest_len, kEmbeddedReference,
      static_cast<uLong>(kEmbeddedReferenceCompressedSize));
  if (zlib_rc != Z_OK) {
    SPRING_LOG_INFO(
        "Assay reference inflate failed (zlib rc=" + std::to_string(zlib_rc) +
        "); continuing with composition/adapter signals only");
    return;
  }
  raw.resize(dest_len);

  std::istringstream in(std::move(raw));
  std::string line;
  BlockID current_block = BlockID::NONE;
  std::string current_seq;

  auto insert_kmer = [&](uint64_t can, BlockID block) {
    // Avoid last-wins collisions that blur exon/promoter/intron scores:
    // specialty labels that disagree become AMBIGUOUS (ignored at score time);
    // backbone never overwrites specialty; specialty may replace backbone.
    const auto it = kmer_index_.find(can);
    if (it == kmer_index_.end()) {
      kmer_index_.emplace(can, block);
      return;
    }
    if (it->second == block || it->second == BlockID::AMBIGUOUS) {
      return;
    }
    if (it->second == BlockID::GENOME_BACKBONE) {
      if (block != BlockID::GENOME_BACKBONE) {
        it->second = block;
      }
      return;
    }
    if (block == BlockID::GENOME_BACKBONE) {
      return;
    }
    it->second = BlockID::AMBIGUOUS;
  };

  auto process_seq = [&]() {
    if (current_seq.length() >= kKmerSize && current_block != BlockID::NONE) {
      for (size_t i = 0; i <= current_seq.length() - kKmerSize; i += 5) {
        uint64_t code = encode_kmer(current_seq, i, kKmerSize);
        if (code != std::numeric_limits<uint64_t>::max()) {
          insert_kmer(canonical_kmer(code, kKmerSize), current_block);
        }
      }
    }
  };

  while (std::getline(in, line)) {
    if (line.empty())
      continue;
    if (line[0] == '>') {
      process_seq();
      current_seq.clear();
      if (line.find("RNA_EXON") != std::string::npos)
        current_block = BlockID::RNA_EXON;
      else if (line.find("ATAC_PROMOTER") != std::string::npos)
        current_block = BlockID::ATAC_PROMOTER;
      else if (line.find("DNA_INTRON_CTRL") != std::string::npos)
        current_block = BlockID::INTRON_CTRL;
      else if (line.find("GENOME_BACKBONE") != std::string::npos)
        current_block = BlockID::GENOME_BACKBONE;
      else
        current_block = BlockID::NONE;
    } else {
      current_seq += line;
    }
  }
  process_seq();
  reference_loaded_ = true;
}

AssayDetector::StartupAnalysisResult AssayDetector::analyze_startup_sample(
    const std::string &r1_path, const std::string &r2_path,
    const std::string &r3_path, const std::string &i1_path,
    const std::string &i2_path, const bool paired_end, const bool fasta_input) {
  const bool explicit_sc = readable_grouped_lane_present(r3_path) ||
                           readable_grouped_lane_present(i1_path) ||
                           readable_grouped_lane_present(i2_path);

  load_reference();

  StartupAnalysisResult result;
  AssayDetectionStats stats;

  enum class SampleLane { R1, R2, R3 };

  auto record_sequence = [&](const std::string &header, const std::string &seq,
                             SampleLane lane) {
    // Long-mode routing uses max_read_length. Prefer the post-strip estimate
    // (Tn5 / poly-A tails that strip would remove) so a just-over-511 read that
    // would shrink under assay strip does not force long mode from sampling
    // alone. If strip never arms, preprocess retry still catches oversize.
    uint32_t effective_len = static_cast<uint32_t>(
        (std::min)(seq.size(),
                   static_cast<size_t>(std::numeric_limits<uint32_t>::max())));
    if (effective_len > 0) {
      const uint8_t atac_info =
          detect_atac_adapter_tail_info(seq, effective_len);
      const uint32_t atac_strip = atac_info >> 1;
      if (atac_strip > 0 && atac_strip < effective_len) {
        effective_len -= atac_strip;
      } else {
        const uint16_t rna_info = detect_rna_tail_info(seq, effective_len);
        const uint32_t rna_strip = static_cast<uint32_t>(rna_info) >> 1;
        if (rna_strip > 0 && rna_strip < effective_len) {
          effective_len -= rna_strip;
        }
      }
    }
    result.input_summary.max_read_length =
        std::max(result.input_summary.max_read_length, effective_len);
    if (!result.input_summary.contains_non_acgtn_symbols &&
        has_non_acgtn_symbol_for_sampling(seq)) {
      result.input_summary.contains_non_acgtn_symbols = true;
    }

    // R3 is chemistry-only: adapters/poly-A/kmers influence base assay, but
    // barcode-ish I1/I2 are not sampled here, and R3 must not pollute PE
    // bisulfite composition, R1/R2 length asymmetry, or CB/UMI tag fractions
    // (R3 is not counted in total_reads).
    if (lane != SampleLane::R3) {
      if (header.find("CB:Z:") != std::string::npos) {
        stats.headers_with_cb_tag++;
      }
      if (header.find("UB:Z:") != std::string::npos ||
          header.find("UR:Z:") != std::string::npos ||
          header.find("UMI:") != std::string::npos) {
        stats.headers_with_umi_tag++;
      }
    }

    if (lane == SampleLane::R1) {
      stats.r1_lengths.push_back(static_cast<int>(seq.length()));
    } else if (lane == SampleLane::R2) {
      stats.r2_lengths.push_back(static_cast<int>(seq.length()));
    } else {
      stats.r3_lengths.push_back(static_cast<int>(seq.length()));
    }

    if (lane != SampleLane::R3) {
      for (const char c : seq) {
        const char upper = dna_ascii_upper(c);
        if (lane == SampleLane::R1) {
          if (upper == 'C')
            stats.r1_C++;
          else if (upper == 'T')
            stats.r1_T++;
          else if (upper == 'G')
            stats.r1_G++;
          else if (upper == 'A')
            stats.r1_A++;
        } else {
          if (upper == 'C')
            stats.r2_C++;
          else if (upper == 'T')
            stats.r2_T++;
          else if (upper == 'G')
            stats.r2_G++;
          else if (upper == 'A')
            stats.r2_A++;
        }
      }
    }

    if (has_atac_adapter(seq)) {
      if (lane == SampleLane::R1) {
        stats.atac_adapters_r1++;
      } else if (lane == SampleLane::R2) {
        stats.atac_adapters_r2++;
      } else {
        stats.atac_adapters_r3++;
      }
    }
    if (has_poly_a_tail(seq)) {
      if (lane == SampleLane::R1) {
        stats.poly_a_tails_r1++;
      } else if (lane == SampleLane::R2) {
        stats.poly_a_tails_r2++;
      } else {
        stats.poly_a_tails_r3++;
      }
    }

    if (reference_loaded_ && seq.length() >= kKmerSize) {
      for (size_t i = 0; i <= seq.length() - kKmerSize; i += 10) {
        const uint64_t code = encode_kmer(seq, i, kKmerSize);
        if (code == std::numeric_limits<uint64_t>::max()) {
          continue;
        }
        const uint64_t can = canonical_kmer(code, kKmerSize);
        stats.total_sampled_kmers++;
        const auto it = kmer_index_.find(can);
        if (it == kmer_index_.end()) {
          continue;
        }
        switch (it->second) {
        case BlockID::RNA_EXON:
          stats.rna_hits++;
          break;
        case BlockID::ATAC_PROMOTER:
          stats.atac_hits++;
          break;
        case BlockID::INTRON_CTRL:
          stats.intron_hits++;
          break;
        default:
          // GENOME_BACKBONE / AMBIGUOUS / NONE: no specialty credit
          break;
        }
      }
    }
  };

  if (!fasta_input) {
    gzip_istream r1_stream(r1_path);
    if (!r1_stream.is_open()) {
      result.assay_result.assay = "dna";
      result.assay_result.confidence = "low (no reads parsed)";
      return result;
    }
    gzip_istream r2_stream;
    if (paired_end) {
      r2_stream.open(r2_path);
      if (!r2_stream.is_open()) {
        result.assay_result.assay = "dna";
        result.assay_result.confidence = "low (no reads parsed)";
        return result;
      }
    }

    auto read_fastq_record = [](std::istream &stream, std::string &header,
                                std::string &seq, bool &stream_saw_crlf) {
      std::string plus_line;
      std::string quality_line;
      if (!std::getline(stream, header)) {
        return false;
      }
      if (!std::getline(stream, seq) || !std::getline(stream, plus_line) ||
          !std::getline(stream, quality_line)) {
        throw std::runtime_error("Invalid FASTQ while sampling startup reads.");
      }
      remove_sample_cr(header, stream_saw_crlf);
      remove_sample_cr(seq, stream_saw_crlf);
      remove_sample_cr(plus_line, stream_saw_crlf);
      remove_sample_cr(quality_line, stream_saw_crlf);
      return true;
    };

    for (int sampled = 0; sampled < kMaxReadsToScan; ++sampled) {
      std::string header_1;
      std::string seq_1;
      if (!read_fastq_record(r1_stream, header_1, seq_1,
                             result.input_summary.use_crlf_by_stream[0])) {
        break;
      }
      record_sequence(header_1, seq_1, SampleLane::R1);

      if (paired_end) {
        std::string header_2;
        std::string seq_2;
        if (!read_fastq_record(r2_stream, header_2, seq_2,
                               result.input_summary.use_crlf_by_stream[1])) {
          throw std::runtime_error(
              "Paired-end input truncated during startup sampling.");
        }
        record_sequence(header_2, seq_2, SampleLane::R2);
      }

      stats.total_reads++;
      result.input_summary.sampled_fragments++;
    }
  } else {
    gzip_istream r1_stream(r1_path);
    if (!r1_stream.is_open()) {
      result.assay_result.assay = "dna";
      result.assay_result.confidence = "low (no reads parsed)";
      return result;
    }
    gzip_istream r2_stream;
    if (paired_end) {
      r2_stream.open(r2_path);
      if (!r2_stream.is_open()) {
        result.assay_result.assay = "dna";
        result.assay_result.confidence = "low (no reads parsed)";
        return result;
      }
    }

    auto read_fasta_record =
        [](std::istream &stream, std::string &pending_header,
           std::string &header, std::string &seq, bool &stream_saw_crlf) {
          header.clear();
          seq.clear();
          std::string line;
          if (!pending_header.empty()) {
            header = pending_header;
            pending_header.clear();
          } else {
            while (std::getline(stream, line)) {
              remove_sample_cr(line, stream_saw_crlf);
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
            remove_sample_cr(line, stream_saw_crlf);
            if (!line.empty() && line.front() == '>') {
              pending_header = line;
              break;
            }
            seq += line;
          }
          return true;
        };

    std::string pending_header_1;
    std::string pending_header_2;
    for (int sampled = 0; sampled < kMaxReadsToScan; ++sampled) {
      std::string header_1;
      std::string seq_1;
      if (!read_fasta_record(r1_stream, pending_header_1, header_1, seq_1,
                             result.input_summary.use_crlf_by_stream[0])) {
        break;
      }
      record_sequence(header_1, seq_1, SampleLane::R1);

      if (paired_end) {
        std::string header_2;
        std::string seq_2;
        if (!read_fasta_record(r2_stream, pending_header_2, header_2, seq_2,
                               result.input_summary.use_crlf_by_stream[1])) {
          throw std::runtime_error(
              "Paired-end FASTA input truncated during startup sampling.");
        }
        record_sequence(header_2, seq_2, SampleLane::R2);
      }

      stats.total_reads++;
      result.input_summary.sampled_fragments++;
    }
  }

  // Multiome R3 carries genomic chemistry (e.g. ATAC adapters) that R1/R2 may
  // lack; sample it for assay signals. I1/I2 stay layout-only (barcodes).
  if (readable_grouped_lane_present(r3_path)) {
    gzip_istream r3_stream(r3_path);
    if (r3_stream.is_open()) {
      bool r3_crlf = false;
      if (!fasta_input) {
        auto read_fastq_record = [](std::istream &stream, std::string &header,
                                    std::string &seq, bool &stream_saw_crlf) {
          std::string plus_line;
          std::string quality_line;
          if (!std::getline(stream, header)) {
            return false;
          }
          if (!std::getline(stream, seq) || !std::getline(stream, plus_line) ||
              !std::getline(stream, quality_line)) {
            throw std::runtime_error(
                "Invalid FASTQ while sampling grouped R3 reads.");
          }
          remove_sample_cr(header, stream_saw_crlf);
          remove_sample_cr(seq, stream_saw_crlf);
          remove_sample_cr(plus_line, stream_saw_crlf);
          remove_sample_cr(quality_line, stream_saw_crlf);
          return true;
        };
        for (int sampled = 0; sampled < kMaxReadsToScan; ++sampled) {
          std::string header;
          std::string seq;
          if (!read_fastq_record(r3_stream, header, seq, r3_crlf)) {
            break;
          }
          record_sequence(header, seq, SampleLane::R3);
        }
      } else {
        auto read_fasta_record =
            [](std::istream &stream, std::string &pending_header,
               std::string &header, std::string &seq, bool &stream_saw_crlf) {
              header.clear();
              seq.clear();
              std::string line;
              if (!pending_header.empty()) {
                header = pending_header;
                pending_header.clear();
              } else {
                while (std::getline(stream, line)) {
                  remove_sample_cr(line, stream_saw_crlf);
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
                remove_sample_cr(line, stream_saw_crlf);
                if (!line.empty() && line.front() == '>') {
                  pending_header = line;
                  break;
                }
                seq += line;
              }
              return true;
            };
        std::string pending_header;
        for (int sampled = 0; sampled < kMaxReadsToScan; ++sampled) {
          std::string header;
          std::string seq;
          if (!read_fasta_record(r3_stream, pending_header, header, seq,
                                 r3_crlf)) {
            break;
          }
          record_sequence(header, seq, SampleLane::R3);
        }
      }
    }
  }

  result.assay_result = evaluate_stages(stats, explicit_sc);
  return result;
}

AssayDetector::DetectionResult
AssayDetector::evaluate_stages(const AssayDetectionStats &stats,
                               bool explicit_sc_layout) {
  DetectionResult res;
  if (stats.total_reads == 0) {
    res.assay = "dna";
    res.confidence = "low (no reads parsed)";
    return res;
  }

  const BisulfiteDetectionScore bisulfite = score_bisulfite_assay(stats);
  const AssayScoreBreakdown atac = score_atac_assay(stats, reference_loaded_);
  const AssayScoreBreakdown rna =
      score_rna_assay(stats, reference_loaded_, bisulfite.breakdown.score > 30);

  res.c_ratio = bisulfite.c_ratio;
  res.g_ratio = bisulfite.g_ratio;
  res.depleted_base_by_stream[0] = bisulfite.depleted_base_by_stream[0];
  res.depleted_base_by_stream[1] = bisulfite.depleted_base_by_stream[1];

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
  } else if (std::string_view(specialty) == "bisulfite") {
    base_assay = "bisulfite";
    confidence_level = (bisulfite_score >= 70.0) ? "high" : "medium";
    evidence = bisulfite.breakdown.evidence;
  } else if (std::string_view(specialty) == "atac") {
    base_assay = "atac";
    confidence_level = (atac_score >= 70.0) ? "high" : "medium";
    evidence = atac.evidence;
  } else {
    base_assay = "rna";
    confidence_level = (rna_score >= 60.0) ? "high" : "medium";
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
  for (size_t i = 0; i < evidence.size(); ++i) {
    if (i > 0)
      confidence_detail += ", ";
    confidence_detail += evidence[i];
  }

  if (promote_to_sc && sc_layout.indicator_count > 0) {
    confidence_detail += "; sc: ";
    for (size_t i = 0; i < sc_layout.evidence.size(); ++i) {
      if (i > 0)
        confidence_detail += ", ";
      confidence_detail += sc_layout.evidence[i];
    }
  }

  res.confidence = confidence_level + " (" + confidence_detail + ")";

  return res;
}

AssayDetector::DetectionResult
AssayDetector::detect(const std::string &r1_path, const std::string &r2_path,
                      const std::string &r3_path, const std::string &i1_path,
                      const std::string &i2_path) {
  const bool fasta_input = peek_r1_is_fasta(r1_path);
  return analyze_startup_sample(r1_path, r2_path, r3_path, i1_path, i2_path,
                                !r2_path.empty(), fasta_input)
      .assay_result;
}

} // namespace spring
