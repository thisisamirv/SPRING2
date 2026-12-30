#include "fastq_fixtures.h"

#include "common/io_utils.h"
#include "common/stream_modes.h"
#include "doctest/doctest.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>
#include <string_view>

namespace test_support {
namespace {

constexpr std::array<char, 4> kBaseCycle{'A', 'C', 'G', 'T'};
constexpr uint32_t kLcgMultiplier = 1664525U;
constexpr uint32_t kLcgIncrement = 1013904223U;
constexpr unsigned kLcgBaseShift = 30U;
constexpr uint32_t kAtacLcgSeed = 0x9E3779B9U;
constexpr uint32_t kAtacLcgMix = 2654435761U;
constexpr uint32_t kSparseAtacLcgSeed = 0x7F4A7C15U;
constexpr uint32_t kSparseAtacLcgMix = 2246822519U;
auto cycle_base(int left, int right) -> char {
  const auto index = static_cast<std::size_t>(
      (left + right) % static_cast<int>(kBaseCycle.size()));
  return kBaseCycle.at(index);
}

auto next_lcg(uint32_t state) -> uint32_t {
  return (state * kLcgMultiplier) + kLcgIncrement;
}

auto lcg_base(uint32_t state) -> char {
  const auto index = static_cast<std::size_t>((state >> kLcgBaseShift) & 3U);
  return kBaseCycle.at(index);
}

} // namespace

void write_fastq_record(std::ofstream &output, const std::string &read_id,
                        const std::string &sequence, const std::string &quality,
                        bool quality_header_has_id, bool use_crlf) {
  const char *eol = use_crlf ? "\r\n" : "\n";
  output << read_id << eol;
  output << sequence << eol;
  output << '+';
  if (quality_header_has_id && !read_id.empty() && read_id.front() == '@') {
    output << read_id.substr(1);
  }
  output << eol;
  output << quality << eol;
}

void create_custom_fastq(const std::string &path, int num_records,
                         bool quality_header_has_id, bool use_crlf,
                         int read_len) {
  std::ofstream output(path, std::ios::binary);
  for (int record = 0; record < num_records; ++record) {
    std::string sequence;
    sequence.reserve(static_cast<std::size_t>(read_len));
    for (int base = 0; base < read_len; ++base) {
      sequence.push_back(cycle_base(record, base));
    }

    write_fastq_record(output, std::string("@custom_") + std::to_string(record),
                       sequence,
                       std::string(static_cast<std::size_t>(read_len), 'I'),
                       quality_header_has_id, use_crlf);
  }
}

void create_late_long_fastq(const LateLongFastq &options) {
  const auto &[path, short_records, total_records, short_len, long_len] =
      options;
  std::ofstream output(path, std::ios::binary);
  for (int record = 0; record < total_records; ++record) {
    const int read_len = record < short_records ? short_len : long_len;
    std::string sequence;
    sequence.reserve(static_cast<std::size_t>(read_len));
    for (int base = 0; base < read_len; ++base) {
      sequence.push_back(cycle_base(record, base));
    }
    write_fastq_record(
        output, std::string("@late_long_") + std::to_string(record), sequence,
        std::string(static_cast<std::size_t>(read_len), 'I'), false, false);
  }
}

void create_delayed_crlf_fastq(const DelayedCrlfFastq &options) {
  const auto &[path, total_records, lf_records, read_len] = options;
  std::ofstream output(path, std::ios::binary);
  for (int record = 0; record < total_records; ++record) {
    std::string sequence;
    sequence.reserve(static_cast<std::size_t>(read_len));
    for (int base = 0; base < read_len; ++base) {
      sequence.push_back(cycle_base(record, base));
    }
    write_fastq_record(
        output, std::string("@delayed_crlf_") + std::to_string(record),
        sequence, std::string(static_cast<std::size_t>(read_len), 'I'), false,
        record >= lf_records);
  }
}

void create_custom_paired_fastqs(const PairedFastqs &options) {
  const auto &[r1_path, r2_path, num_records, r1_quality_header_has_id,
               r2_quality_header_has_id, r1_use_crlf, r2_use_crlf] = options;
  std::ofstream r1(r1_path, std::ios::binary);
  std::ofstream r2(r2_path, std::ios::binary);
  constexpr int read_len = 90;

  for (int record = 0; record < num_records; ++record) {
    std::string seq1;
    std::string seq2;
    seq1.reserve(read_len);
    seq2.reserve(read_len);
    for (int base = 0; base < read_len; ++base) {
      seq1.push_back(cycle_base(record, base));
      seq2.push_back(cycle_base(record, base + 1));
    }

    write_fastq_record(
        r1, std::string("@pair_") + std::to_string(record) + "/1", seq1,
        std::string(read_len, 'I'), r1_quality_header_has_id, r1_use_crlf);
    write_fastq_record(
        r2, std::string("@pair_") + std::to_string(record) + "/2", seq2,
        std::string(read_len, 'J'), r2_quality_header_has_id, r2_use_crlf);
  }
}

void create_gzip_copy(const GzipCopy &options) {
  const auto &[input_path, output_path, level] = options;
  std::ifstream input(input_path, std::ios::binary);
  REQUIRE(input.is_open());

  std::ofstream output(output_path, spring::binary_open_mode());
  REQUIRE(output.is_open());

  const std::string contents((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());
  const std::string compressed = spring::gzip_compress_string(contents, level);
  output.write(compressed.data(),
               static_cast<std::streamsize>(compressed.size()));
}

void create_dummy_fastq(const std::string &path, int num_records) {
  std::ofstream ofs(path, std::ios::binary);
  constexpr int read_len = 80;
  for (int record = 0; record < num_records; ++record) {
    std::string read;
    read.reserve(read_len);
    for (int base = 0; base < read_len; ++base) {
      read.push_back(cycle_base(record, base));
    }

    ofs << "@read_" << record << "\n";
    ofs << read << "\n";
    ofs << "+\n";
    ofs << std::string(read_len, 'I') << "\n";
  }
}

void create_atac_like_fastq(const std::string &path, int num_records) {
  std::ofstream ofs(path, std::ios::binary);
  static constexpr std::string_view kAdapter = "CTGTCTCTTATACACATCT";
  constexpr int read_len = 80;
  constexpr int overlap = static_cast<int>(kAdapter.size());
  constexpr int kAmbiguousBasePeriod = 7;

  for (int record = 0; record < num_records; ++record) {
    const int insert_len = read_len - overlap;
    std::string read;
    read.reserve(read_len);
    uint32_t state =
        kAtacLcgSeed ^ (static_cast<uint32_t>(record) * kAtacLcgMix);
    for (int base = 0; base < insert_len; ++base) {
      state = next_lcg(state);
      read.push_back(lcg_base(state));
    }
    if (record % kAmbiguousBasePeriod == 0) {
      read.at(static_cast<std::size_t>((record / kAmbiguousBasePeriod) %
                                       insert_len)) = 'N';
    }
    read.append(kAdapter);

    ofs << "@atac_read_" << record << "\n";
    ofs << read << "\n";
    ofs << "+\n";
    ofs << std::string(static_cast<std::size_t>(read_len), 'I') << "\n";
  }
}

void create_sparse_atac_like_fastq(const std::string &path, int num_records) {
  std::ofstream ofs(path, std::ios::binary);
  static constexpr std::string_view kAdapter = "CTGTCTCTTATACACATCT";
  constexpr int read_len = 80;
  constexpr int overlap = 14;
  constexpr int kAdapterPeriod = 64;

  for (int record = 0; record < num_records; ++record) {
    std::string read;
    read.reserve(read_len);
    uint32_t state = kSparseAtacLcgSeed ^
                     (static_cast<uint32_t>(record) * kSparseAtacLcgMix);
    for (int base = 0; base < read_len; ++base) {
      state = next_lcg(state);
      read.push_back(lcg_base(state));
    }
    if (record % kAdapterPeriod == 0) {
      read.replace(static_cast<std::size_t>(read_len - overlap), overlap,
                   std::string(kAdapter.substr(0, overlap)));
    }

    ofs << "@sparse_atac_read_" << record << "\n";
    ofs << read << "\n";
    ofs << "+\n";
    ofs << std::string(static_cast<std::size_t>(read_len), 'I') << "\n";
  }
}

void create_grouped_sc_rna_like_fastqs(const GroupedRnaFastqs &options) {
  const auto &[r1_path, r2_path, i1_path, i2_path, num_records] = options;
  std::ofstream r1(r1_path, std::ios::binary);
  std::ofstream r2(r2_path, std::ios::binary);
  std::ofstream i1(i1_path, std::ios::binary);
  std::ofstream i2(i2_path, std::ios::binary);
  constexpr int read_len = 151;
  constexpr int barcode_len = 10;
  constexpr int poly_t_tail = 30;
  constexpr int poly_a_tail = 28;
  constexpr int kSecondMateBaseStride = 5;

  for (int record = 0; record < num_records; ++record) {
    std::string cb1(barcode_len, 'A');
    std::string cb2(barcode_len, 'C');
    for (int base = 0; base < barcode_len; ++base) {
      cb1.at(static_cast<std::size_t>(base)) = cycle_base(record, base);
      cb2.at(static_cast<std::size_t>(base)) = cycle_base(record / 4, base + 1);
    }

    std::string seq1;
    std::string seq2;
    seq1.reserve(read_len);
    seq2.reserve(read_len);
    for (int base = 0; base < read_len; ++base) {
      seq1.push_back(cycle_base(record, base * 3));
      seq2.push_back(cycle_base(record, (base * kSecondMateBaseStride) + 1));
    }
    seq1.replace(static_cast<std::size_t>(read_len - poly_t_tail), poly_t_tail,
                 std::string(poly_t_tail, 'T'));
    seq2.replace(static_cast<std::size_t>(read_len - poly_a_tail), poly_a_tail,
                 std::string(poly_a_tail, 'A'));

    std::string suffix = cb1;
    suffix.push_back('+');
    suffix += cb2;
    const std::string id1 =
        std::string("@scrna_") + std::to_string(record) + " 1:N:0:" + suffix;
    const std::string id2 =
        std::string("@scrna_") + std::to_string(record) + " 2:N:0:" + suffix;

    r1 << id1 << "\n"
       << seq1 << "\n+\n"
       << std::string(static_cast<std::size_t>(read_len), 'I') << "\n";
    r2 << id2 << "\n"
       << seq2 << "\n+\n"
       << std::string(static_cast<std::size_t>(read_len), 'I') << "\n";
    i1 << id1 << "\n"
       << cb1 << "\n+\n"
       << std::string(barcode_len, 'I') << "\n";
    i2 << id2 << "\n"
       << cb2 << "\n+\n"
       << std::string(barcode_len, 'I') << "\n";
  }
}

} // namespace test_support
