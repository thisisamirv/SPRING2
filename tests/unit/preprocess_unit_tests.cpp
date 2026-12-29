// Merged unit tests. Sources: preprocess_artifacts_unit_tests.cpp,
// gzip_preprocess_progress_unit_tests.cpp
#include "../support/doctest/doctest.h"
#include "input_preparation.h"
#include "io_utils.h"
#include "preprocess_artifacts.h"
#include "progress.h"
#include "startup_input_sampling.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <system_error>
#include <vector>

// --- from preprocess_artifacts_unit_tests.cpp ---

using spring::append_encoded_dna_bits;
using spring::append_encoded_dna_n_bits;
using spring::build_raw_string_block_bytes;
using spring::compression_params;
using spring::extract_gzip_detailed_info;
using spring::gzip_compress_string;
using spring::preprocess;
using spring::ProgressBar;

TEST_CASE("append_encoded_dna_bits uppercases lowercase ACGT") {
  std::string upper_buf;
  std::string lower_buf;
  append_encoded_dna_bits(upper_buf, "ACGT");
  append_encoded_dna_bits(lower_buf, "acgt");
  CHECK(upper_buf == lower_buf);
  CHECK(upper_buf.size() == sizeof(uint16_t) + 1);
}

TEST_CASE("append_encoded_dna_n_bits uppercases lowercase and encodes N") {
  std::string upper_buf;
  std::string lower_buf;
  append_encoded_dna_n_bits(upper_buf, "ACGTN");
  append_encoded_dna_n_bits(lower_buf, "acgtn");
  CHECK(upper_buf == lower_buf);
}

TEST_CASE("DNA packing preserves mixed case and incomplete byte groups") {
  const std::string clean = "aCgTaCg";
  const std::array<unsigned char, 2> clean_bytes{0xD8, 0xD8};
  for (std::size_t length = 0; length <= clean.size(); ++length) {
    std::string packed;
    append_encoded_dna_bits(packed, clean.substr(0, length));
    REQUIRE(packed.size() == sizeof(uint16_t) + ((length + 3U) / 4U));
    for (std::size_t index = 0; index < (length + 3U) / 4U; ++index) {
      const auto bases = std::min<std::size_t>(4U, length - (4U * index));
      const auto mask = (1U << (2U * bases)) - 1U;
      CHECK(static_cast<unsigned char>(packed.at(sizeof(uint16_t) + index)) ==
            (clean_bytes.at(index) & mask));
    }
  }

  std::string n_packed;
  append_encoded_dna_n_bits(n_packed, "aCgTn");
  REQUIRE(n_packed.size() == sizeof(uint16_t) + 3U);
  CHECK(static_cast<unsigned char>(n_packed.at(sizeof(uint16_t))) == 0x20);
  CHECK(static_cast<unsigned char>(n_packed.at(sizeof(uint16_t) + 1U)) == 0x31);
  CHECK(static_cast<unsigned char>(n_packed.at(sizeof(uint16_t) + 2U)) == 0x04);
}

TEST_CASE("append_encoded_dna_bits rejects non-ACGT") {
  std::string buf;
  CHECK_THROWS_AS(append_encoded_dna_bits(buf, "ACGN"), std::runtime_error);
  CHECK_THROWS_AS(append_encoded_dna_bits(buf, std::string(1, '\x80')),
                  std::runtime_error);
}

TEST_CASE("append_encoded_dna_n_bits rejects invalid bases") {
  std::string buf;
  CHECK_THROWS_AS(append_encoded_dna_n_bits(buf, "ACGX"), std::runtime_error);
  CHECK_THROWS_AS(append_encoded_dna_n_bits(buf, std::string(1, '\xff')),
                  std::runtime_error);
}

TEST_CASE("append_encoded_dna_bits rejects oversized reads") {
  std::string buf;
  constexpr size_t kOversizedReadLength = 65536;
  const std::string too_long(kOversizedReadLength, 'A');
  CHECK_THROWS_AS(append_encoded_dna_bits(buf, too_long), std::runtime_error);
  CHECK_THROWS_AS(append_encoded_dna_n_bits(buf, too_long), std::runtime_error);
}

TEST_CASE("build_raw_string_block_bytes rejects length past string size") {
  std::array<std::string, 1> values{"ACGT"};
  constexpr uint32_t kExcessiveLength = 8;
  std::array<uint32_t, 1> lengths{kExcessiveLength};
  CHECK_THROWS_AS(
      build_raw_string_block_bytes(values.data(), 1, lengths.data()),
      std::runtime_error);
}

TEST_CASE("build_raw_string_block_bytes copies prefix by length") {
  std::array<std::string, 3> values{"ACGTAAAA", "ignored", "TT"};
  std::array<uint32_t, 3> lengths{4, 0, 2};
  const std::vector<char> bytes =
      build_raw_string_block_bytes(values.data(), 3, lengths.data());
  CHECK(std::string(bytes.begin(), bytes.end()) == "ACGTTT");
}

// --- from gzip_preprocess_progress_unit_tests.cpp ---

namespace {

class scoped_current_path {
public:
  explicit scoped_current_path(const std::filesystem::path &path)
      : original_path_(std::filesystem::current_path()) {
    std::filesystem::current_path(path);
  }

  scoped_current_path(const scoped_current_path &) = delete;
  auto operator=(const scoped_current_path &) -> scoped_current_path & = delete;
  scoped_current_path(scoped_current_path &&) = delete;
  auto operator=(scoped_current_path &&) -> scoped_current_path & = delete;

  ~scoped_current_path() {
    std::error_code error_code;
    std::filesystem::current_path(original_path_, error_code);
  }

private:
  std::filesystem::path original_path_;
};

class stream_redirect {
public:
  explicit stream_redirect(std::ostream &stream)
      : stream_(stream), original_buffer_(stream_.rdbuf(buffer_.rdbuf())) {}

  stream_redirect(const stream_redirect &) = delete;
  auto operator=(const stream_redirect &) -> stream_redirect & = delete;
  stream_redirect(stream_redirect &&) = delete;
  auto operator=(stream_redirect &&) -> stream_redirect & = delete;

  ~stream_redirect() {
    try {
      stream_.rdbuf(original_buffer_);
    } catch (const std::ios_base::failure &failure) {
      static_cast<void>(failure.what());
    }
  }

  [[nodiscard]] auto str() const -> std::string { return buffer_.str(); }

private:
  std::ostream &stream_;
  std::ostringstream buffer_;
  std::streambuf *original_buffer_ = nullptr;
};

auto make_test_directory() -> std::filesystem::path {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    ("spring2-gzip-progress-" + std::to_string(tick));
  std::filesystem::create_directories(path);
  return path;
}

auto write_gzip_fastq(const std::filesystem::path &path, int read_count,
                      bool mismatch_last_id = false,
                      bool grouped_index_id = false) -> void {
  constexpr std::size_t kEstimatedFastqBytesPerRead = 32;
  std::string fastq;
  fastq.reserve(static_cast<size_t>(read_count) * kEstimatedFastqBytesPerRead);
  for (int i = 0; i < read_count; ++i) {
    fastq.append(mismatch_last_id && i == read_count - 1 ? "@other_"
                                                         : "@read_");
    fastq.append(std::to_string(i));
    if (grouped_index_id) {
      fastq.append(":ACGTACGT+ACGTACGT");
    }
    fastq.push_back('\n');
    fastq.append("ACGTACGT\n");
    fastq.append("+\n");
    fastq.append("IIIIIIII\n");
  }

  const std::string compressed = gzip_compress_string(fastq, 1);
  std::ofstream output(path, std::ios::binary);
  REQUIRE(output.is_open());
  output.write(compressed.data(),
               static_cast<std::streamsize>(compressed.size()));
  output.close();
  REQUIRE(output.good());
}

auto make_test_params() -> compression_params {
  compression_params cp{};
  cp.encoding.paired_end = false;
  cp.encoding.preserve_order = false;
  cp.encoding.preserve_quality = true;
  cp.encoding.preserve_id = true;
  cp.encoding.long_flag = false;
  cp.encoding.num_thr = 1;
  cp.encoding.compression_level = 1;
  cp.encoding.num_reads_per_block = 1;
  cp.encoding.num_reads_per_block_long = 1;
  cp.encoding.fasta_mode = false;
  cp.encoding.use_crlf = false;

  cp.quality.ill_bin_flag = false;
  cp.quality.bin_thr_flag = false;
  cp.quality.bin_thr_thr = 0;
  cp.quality.bin_thr_high = 0;
  cp.quality.bin_thr_low = 0;

  cp.read_info.note.clear();

  return cp;
}

TEST_CASE("Startup sampling detects input properties without assay selection") {
  const auto dir = make_test_directory();
  const auto first = dir / "first.fastq";
  const auto second = dir / "second.fastq";
  {
    std::ofstream out(first, std::ios::binary);
    out << "@read/1\r\nACGT\r\n+read/1\r\nIIII\r\n";
  }
  {
    std::ofstream out(second, std::ios::binary);
    out << "@read/2\nacgt\n+\nIIII\n";
  }
  const auto sampled = spring::sample_startup_input(
      first.string(), second.string(), true, false);
  CHECK(sampled.sampled_fragments == 1);
  CHECK(sampled.max_read_length == 4);
  CHECK(sampled.contains_non_acgtn_symbols);
  CHECK(sampled.sampled_forms.at(0).prefers_crlf());
  CHECK(sampled.sampled_forms.at(0).prefers_repeated_plus());
  CHECK_FALSE(sampled.sampled_forms.at(1).prefers_crlf());

  const auto fasta = dir / "reads.fasta";
  {
    std::ofstream out(fasta, std::ios::binary);
    out << ">one\nACGT\nAC\n>two\nNNNN\n";
  }
  const auto wrapped =
      spring::sample_startup_input(fasta.string(), "", false, true);
  CHECK(wrapped.sampled_fragments == 2);
  CHECK(wrapped.max_read_length == 6);
  CHECK_FALSE(wrapped.contains_non_acgtn_symbols);
  std::filesystem::remove_all(dir);
}

constexpr int kInputBatchSize = 4096;
constexpr int kGrowthTestBlockSize = 3072;

struct paired_preprocess_case {
  int read_count = 3;
  int thread_count = 2;
  int block_size = 4;
  bool bin_quality = false;
  bool mismatch_last_id = false;
  bool grouped_index_id = false;
};

auto check_paired_digests(const compression_params &serial,
                          const compression_params &parallel) -> void {
  CHECK(std::ranges::equal(parallel.read_info.sequence_crc,
                           serial.read_info.sequence_crc));
  CHECK(std::ranges::equal(parallel.read_info.quality_crc,
                           serial.read_info.quality_crc));
  CHECK(std::ranges::equal(parallel.read_info.id_crc, serial.read_info.id_crc));
}

auto check_paired_preprocessing(const paired_preprocess_case &test) -> void {
  const std::filesystem::path test_dir = make_test_directory();
  const std::filesystem::path mate1 = test_dir / "mate1.fastq.gz";
  const std::filesystem::path mate2 = test_dir / "mate2.fastq.gz";
  write_gzip_fastq(mate1, test.read_count, false, test.grouped_index_id);
  write_gzip_fastq(mate2, test.read_count, test.mismatch_last_id,
                   test.grouped_index_id);
  {
    const scoped_current_path cwd_guard(test_dir);
    compression_params serial_cp = make_test_params();
    serial_cp.encoding.paired_end = true;
    serial_cp.encoding.preserve_order = true;
    serial_cp.encoding.num_reads_per_block = test.block_size;
    serial_cp.quality.ill_bin_flag = test.bin_quality;
    compression_params parallel_cp = serial_cp;
    parallel_cp.encoding.num_thr = test.thread_count;
    const auto serial =
        preprocess(mate1.string(), mate2.string(), serial_cp, false);
    const auto parallel =
        preprocess(mate1.string(), mate2.string(), parallel_cp, false);
    CHECK(parallel.archive_members == serial.archive_members);
    CHECK(parallel.reorder_inputs.clean_read_streams ==
          serial.reorder_inputs.clean_read_streams);
    CHECK(parallel.reorder_inputs.n_read_bytes ==
          serial.reorder_inputs.n_read_bytes);
    CHECK(parallel_cp.read_info.paired_id_match ==
          serial_cp.read_info.paired_id_match);
    CHECK(parallel_cp.read_info.paired_id_match == !test.mismatch_last_id);
    CHECK(parallel_cp.read_info.paired_id_code ==
          serial_cp.read_info.paired_id_code);
    check_paired_digests(serial_cp, parallel_cp);
    CHECK(parallel_cp.encoding.index_id_suffix_reconstructed ==
          serial_cp.encoding.index_id_suffix_reconstructed);
    CHECK_FALSE(parallel_cp.encoding.index_id_suffix_reconstructed);
  }
  std::filesystem::remove_all(test_dir);
}

TEST_CASE("Split-block parallel preprocessing matches serial output") {
  paired_preprocess_case test;
  const int block_size = test.block_size;
  SUBCASE("partial block") {}
  SUBCASE("full block with quality binning") {
    test.read_count = 4;
    test.bin_quality = true;
  }
  SUBCASE("partial block with mismatched mate IDs and extra worker") {
    test.thread_count = 3;
    test.mismatch_last_id = true;
  }
  SUBCASE("two full blocks with two spare workers") {
    test.read_count = 2 * block_size;
    test.thread_count = 4;
  }
  SUBCASE("partial third block with one spare worker and quality binning") {
    test.read_count = (2 * block_size) + 1;
    test.thread_count = 4;
    test.bin_quality = true;
    test.mismatch_last_id = true;
  }
  SUBCASE("partial final step after a full step") {
    constexpr int kPartialFinalStepReads = 23;
    test.read_count = kPartialFinalStepReads;
    test.thread_count = 4;
    test.bin_quality = true;
    test.mismatch_last_id = true;
  }
  SUBCASE("deferred paired index IDs across split blocks") {
    test.read_count = (2 * block_size) - 1;
    test.thread_count = 4;
    test.grouped_index_id = true;
  }
  check_paired_preprocessing(test);
}

TEST_CASE("Paired preprocessing preserves input growth boundaries") {
  paired_preprocess_case test;
  test.thread_count = 4;
  test.block_size = kGrowthTestBlockSize;
  SUBCASE("EOF immediately before a growth boundary") {
    test.read_count = kInputBatchSize - 1;
  }
  SUBCASE("EOF on a growth boundary") { test.read_count = kInputBatchSize; }
  SUBCASE("EOF immediately after a growth boundary") {
    test.read_count = kInputBatchSize + 1;
    test.mismatch_last_id = true;
  }
  SUBCASE("multiple grown steps with deferred paired index IDs") {
    test.read_count = (3 * kInputBatchSize) + 1;
    test.grouped_index_id = true;
  }
  check_paired_preprocessing(test);
}

TEST_CASE("Grown FASTA input preserves wrapped layouts") {
  const std::filesystem::path test_dir = make_test_directory();
  const std::filesystem::path input = test_dir / "reads.fasta";
  {
    std::ofstream output(input, std::ios::binary);
    REQUIRE(output.is_open());
    for (int i = 0; i < (2 * kInputBatchSize) + 1; ++i) {
      output << ">read_" << i << "\r\nACGT\r\n\r\nACGT\r\n";
    }
    REQUIRE(output.good());
  }
  bool long_mode = false;
  SUBCASE("short mode") {}
  SUBCASE("long mode") { long_mode = true; }
  {
    const scoped_current_path cwd_guard(test_dir);
    compression_params serial_cp = make_test_params();
    serial_cp.encoding.preserve_order = true;
    serial_cp.encoding.preserve_quality = false;
    serial_cp.encoding.fasta_mode = true;
    serial_cp.encoding.long_flag = long_mode;
    serial_cp.encoding.num_reads_per_block = kGrowthTestBlockSize;
    serial_cp.encoding.num_reads_per_block_long = kGrowthTestBlockSize;
    compression_params parallel_cp = serial_cp;
    parallel_cp.encoding.num_thr = 4;
    const auto serial = preprocess(input.string(), "", serial_cp, true);
    const auto parallel = preprocess(input.string(), "", parallel_cp, true);
    CHECK(parallel.archive_members == serial.archive_members);
    CHECK(parallel.reorder_inputs.clean_read_streams ==
          serial.reorder_inputs.clean_read_streams);
    CHECK(std::ranges::equal(parallel_cp.read_info.sequence_crc,
                             serial_cp.read_info.sequence_crc));
  }
  std::filesystem::remove_all(test_dir);
}

TEST_CASE("Grown paired input rejects unequal read counts") {
  const std::filesystem::path test_dir = make_test_directory();
  const std::filesystem::path mate1 = test_dir / "mate1.fastq.gz";
  const std::filesystem::path mate2 = test_dir / "mate2.fastq.gz";
  int first_count = kInputBatchSize - 1;
  int second_count = (2 * kInputBatchSize) + 1;
  SUBCASE("second mate is longer") {}
  SUBCASE("first mate is longer") { std::swap(first_count, second_count); }
  write_gzip_fastq(mate1, first_count);
  write_gzip_fastq(mate2, second_count);
  {
    const scoped_current_path cwd_guard(test_dir);
    compression_params cp = make_test_params();
    cp.encoding.paired_end = true;
    cp.encoding.preserve_order = true;
    cp.encoding.num_thr = 4;
    cp.encoding.num_reads_per_block = kGrowthTestBlockSize;
    CHECK_THROWS_WITH(preprocess(mate1.string(), mate2.string(), cp, false),
                      "Number of reads in paired files do not match.");
  }
  std::filesystem::remove_all(test_dir);
}

TEST_CASE("Empty input is rejected with lazy preprocessing buffers") {
  const std::filesystem::path test_dir = make_test_directory();
  const std::filesystem::path input = test_dir / "empty.fastq.gz";
  write_gzip_fastq(input, 0);
  bool paired = false;
  SUBCASE("single") {}
  SUBCASE("paired") { paired = true; }
  {
    const scoped_current_path cwd_guard(test_dir);
    compression_params cp = make_test_params();
    cp.encoding.paired_end = paired;
    cp.encoding.preserve_order = true;
    cp.encoding.num_thr = 4;
    cp.encoding.num_reads_per_block = kGrowthTestBlockSize;
    CHECK_THROWS_WITH(
        preprocess(input.string(), paired ? input.string() : "", cp, false),
        "No reads found.");
  }
  std::filesystem::remove_all(test_dir);
}

TEST_CASE("Invalid quality after an input growth boundary is rejected") {
  const std::filesystem::path test_dir = make_test_directory();
  const std::filesystem::path input = test_dir / "invalid.fastq";
  {
    std::ofstream output(input, std::ios::binary);
    REQUIRE(output.is_open());
    for (int i = 0; i < kInputBatchSize; ++i) {
      output << "@read_" << i << "\nACGT\n+\nIIII\n";
    }
    output << "@invalid\nACGT\n+\nIII\n";
    REQUIRE(output.good());
  }
  {
    const scoped_current_path cwd_guard(test_dir);
    compression_params cp = make_test_params();
    cp.encoding.num_thr = 4;
    cp.encoding.num_reads_per_block = kGrowthTestBlockSize;
    CHECK_THROWS_WITH(preprocess(input.string(), "", cp, false),
                      "Read length does not match quality length.");
  }
  std::filesystem::remove_all(test_dir);
}

auto extract_percentages(const std::string &progress_output)
    -> std::vector<int> {
  std::vector<int> percentages;
  size_t pos = 0;
  while ((pos = progress_output.find('%', pos)) != std::string::npos) {
    size_t start = pos;
    while (start > 0 && ((progress_output.at(start - 1) >= '0' &&
                          progress_output.at(start - 1) <= '9') ||
                         progress_output.at(start - 1) == '-')) {
      --start;
    }

    if (start < pos) {
      percentages.push_back(
          std::stoi(progress_output.substr(start, pos - start)));
    }
    ++pos;
  }
  return percentages;
}

TEST_CASE("Preprocess gzip progress stays within bounds") {
  const std::filesystem::path test_dir = make_test_directory();
  const std::filesystem::path gzip_fastq = test_dir / "reads.fastq.gz";
  write_gzip_fastq(gzip_fastq, 3);

  std::vector<int> percentages;
  {
    const scoped_current_path cwd_guard(test_dir);
    const stream_redirect captured_stdout(std::cout);

    compression_params cp = make_test_params();
    ProgressBar progress(true);
    progress.set_stage("Preprocessing", {.start_pct = 0.0F, .end_pct = 1.0F});

    preprocess(gzip_fastq.string(), "", cp, false, &progress, nullptr);
    progress.finalize();

    percentages = extract_percentages(captured_stdout.str());
  }

  CHECK_FALSE(percentages.empty());
  for (const int percent : percentages) {
    CHECK(percent >= 0);
    CHECK(percent <= 100);
  }

  std::filesystem::remove_all(test_dir);
}

TEST_CASE("extract_gzip_detailed_info copies flg/mtime/xfl/os from header") {
  constexpr std::size_t kGzipHeaderBytes = 10;
  constexpr std::size_t kGzipFlagsOffset = 3;
  constexpr std::size_t kGzipMtimeOffset = 4;
  constexpr std::size_t kGzipExtraFlagsOffset = 8;
  constexpr std::size_t kGzipOsOffset = 9;
  constexpr unsigned kBitsPerByte = 8;
  const std::filesystem::path test_dir = make_test_directory();
  const std::filesystem::path gzip_path = test_dir / "probe.fastq.gz";
  write_gzip_fastq(gzip_path, 1);

  std::array<unsigned char, kGzipHeaderBytes> header{};
  {
    std::array<char, header.size()> header_bytes{};
    std::ifstream raw(gzip_path, std::ios::binary);
    REQUIRE(static_cast<bool>(
        raw.read(header_bytes.data(),
                 static_cast<std::streamsize>(header_bytes.size()))));
    std::memcpy(header.data(), header_bytes.data(), header.size());
  }

  bool is_gzipped = false;
  bool is_bgzf = false;
  uint8_t flg = 0;
  uint32_t mtime = 0;
  uint8_t xfl = 0;
  uint8_t os = 0;
  std::string name;
  uint16_t bgzf_block_size = 0;
  uint64_t uncompressed_size = 0;
  uint64_t compressed_size = 0;
  uint32_t member_count = 0;

  extract_gzip_detailed_info(gzip_path.string(), is_gzipped, flg, mtime, xfl,
                             os, name, is_bgzf, bgzf_block_size,
                             uncompressed_size, compressed_size, member_count);

  REQUIRE(is_gzipped);
  CHECK(member_count >= 1);
  CHECK(flg == header.at(kGzipFlagsOffset));
  CHECK(xfl == header.at(kGzipExtraFlagsOffset));
  CHECK(os == header.at(kGzipOsOffset));
  const uint32_t expected_mtime =
      static_cast<uint32_t>(header.at(kGzipMtimeOffset)) |
      (static_cast<uint32_t>(header.at(kGzipMtimeOffset + 1)) << kBitsPerByte) |
      (static_cast<uint32_t>(header.at(kGzipMtimeOffset + 2))
       << (2U * kBitsPerByte)) |
      (static_cast<uint32_t>(header.at(kGzipMtimeOffset + 3))
       << (3U * kBitsPerByte));
  CHECK(mtime == expected_mtime);

  std::filesystem::remove_all(test_dir);
}

} // namespace
