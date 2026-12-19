// Merged unit tests. Sources: preprocess_artifacts_unit_tests.cpp,
// gzip_preprocess_progress_unit_tests.cpp
#include "../support/doctest.h"
#include "input_preparation.h"
#include "io_utils.h"
#include "preprocess_artifacts.h"
#include "progress.h"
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
  const std::string too_long(static_cast<size_t>(65536), 'A');
  CHECK_THROWS_AS(append_encoded_dna_bits(buf, too_long), std::runtime_error);
  CHECK_THROWS_AS(append_encoded_dna_n_bits(buf, too_long), std::runtime_error);
}

TEST_CASE("build_raw_string_block_bytes rejects length past string size") {
  std::array<std::string, 1> values{"ACGT"};
  std::array<uint32_t, 1> lengths{8};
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
  std::string fastq;
  fastq.reserve(static_cast<size_t>(read_count) * 32);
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

  cp.read_info.assay = "dna";
  cp.read_info.assay_confidence = "low";
  cp.read_info.note.clear();

  return cp;
}

TEST_CASE("Split-block parallel preprocessing matches serial output") {
  const std::filesystem::path test_dir = make_test_directory();
  const std::filesystem::path mate1 = test_dir / "mate1.fastq.gz";
  const std::filesystem::path mate2 = test_dir / "mate2.fastq.gz";
  int read_count = 3;
  int thread_count = 2;
  bool bin_quality = false;
  bool mismatch_last_id = false;
  bool grouped_index_id = false;
  SUBCASE("partial block") {}
  SUBCASE("full block with quality binning") {
    read_count = 4;
    bin_quality = true;
  }
  SUBCASE("partial block with mismatched mate IDs and extra worker") {
    thread_count = 3;
    mismatch_last_id = true;
  }
  SUBCASE("two full blocks with two spare workers") {
    read_count = 8;
    thread_count = 4;
  }
  SUBCASE("partial third block with one spare worker and quality binning") {
    read_count = 9;
    thread_count = 4;
    bin_quality = true;
    mismatch_last_id = true;
  }
  SUBCASE("partial final step after a full step") {
    read_count = 23;
    thread_count = 4;
    bin_quality = true;
    mismatch_last_id = true;
  }
  SUBCASE("deferred paired index IDs across split blocks") {
    read_count = 7;
    thread_count = 4;
    grouped_index_id = true;
  }
  write_gzip_fastq(mate1, read_count, false, grouped_index_id);
  write_gzip_fastq(mate2, read_count, mismatch_last_id, grouped_index_id);
  {
    const scoped_current_path cwd_guard(test_dir);
    compression_params serial_cp = make_test_params();
    serial_cp.encoding.paired_end = true;
    serial_cp.encoding.preserve_order = true;
    serial_cp.encoding.num_reads_per_block = 4;
    serial_cp.quality.ill_bin_flag = bin_quality;
    if (grouped_index_id) {
      serial_cp.read_info.assay = "sc-rna";
      serial_cp.read_info.note = "index-group";
    }
    compression_params parallel_cp = serial_cp;
    parallel_cp.encoding.num_thr = thread_count;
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
    CHECK(parallel_cp.read_info.paired_id_match == !mismatch_last_id);
    CHECK(parallel_cp.read_info.paired_id_code ==
          serial_cp.read_info.paired_id_code);
    CHECK(parallel_cp.encoding.index_id_suffix_reconstructed ==
          serial_cp.encoding.index_id_suffix_reconstructed);
    if (grouped_index_id) {
      CHECK(parallel_cp.encoding.index_id_suffix_reconstructed);
    }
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
  const std::filesystem::path test_dir = make_test_directory();
  const std::filesystem::path gzip_path = test_dir / "probe.fastq.gz";
  write_gzip_fastq(gzip_path, 1);

  std::array<unsigned char, 10> header{};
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
  CHECK(flg == header.at(3));
  CHECK(xfl == header.at(8));
  CHECK(os == header.at(9));
  const uint32_t expected_mtime = static_cast<uint32_t>(header.at(4)) |
                                  (static_cast<uint32_t>(header.at(5)) << 8U) |
                                  (static_cast<uint32_t>(header.at(6)) << 16U) |
                                  (static_cast<uint32_t>(header.at(7)) << 24U);
  CHECK(mtime == expected_mtime);

  std::filesystem::remove_all(test_dir);
}

} // namespace
