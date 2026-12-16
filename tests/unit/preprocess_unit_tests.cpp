// Merged unit tests. Sources: preprocess_artifacts_unit_tests.cpp,
// gzip_preprocess_progress_unit_tests.cpp
#include "../support/doctest.h"
#include "input_preparation.h"
#include "io_utils.h"
#include "preprocess_artifacts.h"
#include "progress.h"
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <system_error>
#include <vector>

// --- from preprocess_artifacts_unit_tests.cpp ---

using namespace spring;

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
  std::string values[1] = {"ACGT"};
  uint32_t lengths[1] = {8};
  CHECK_THROWS_AS(build_raw_string_block_bytes(values, 1, lengths),
                  std::runtime_error);
}

TEST_CASE("build_raw_string_block_bytes copies prefix by length") {
  std::string values[2] = {"ACGTAAAA", "TT"};
  uint32_t lengths[2] = {4, 2};
  const std::vector<char> bytes =
      build_raw_string_block_bytes(values, 2, lengths);
  CHECK(std::string(bytes.begin(), bytes.end()) == "ACGTTT");
}

// --- from gzip_preprocess_progress_unit_tests.cpp ---

using namespace spring;

namespace {

class scoped_current_path {
public:
  explicit scoped_current_path(const std::filesystem::path &path)
      : original_path_(std::filesystem::current_path()) {
    std::filesystem::current_path(path);
  }

  ~scoped_current_path() {
    std::error_code ec;
    std::filesystem::current_path(original_path_, ec);
  }

private:
  std::filesystem::path original_path_;
};

class stream_redirect {
public:
  explicit stream_redirect(std::ostream &stream) : stream_(stream) {
    original_buffer_ = stream_.rdbuf(buffer_.rdbuf());
  }

  ~stream_redirect() { stream_.rdbuf(original_buffer_); }

  [[nodiscard]] std::string str() const { return buffer_.str(); }

private:
  std::ostream &stream_;
  std::ostringstream buffer_;
  std::streambuf *original_buffer_ = nullptr;
};

std::filesystem::path make_test_directory() {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    ("spring2-gzip-progress-" + std::to_string(tick));
  std::filesystem::create_directories(path);
  return path;
}

void write_gzip_fastq(const std::filesystem::path &path, int read_count) {
  gzip_ostream output(path.string(), 1);
  REQUIRE(output.is_open());

  std::string fastq;
  fastq.reserve(static_cast<size_t>(read_count) * 32);
  for (int i = 0; i < read_count; ++i) {
    fastq.append("@read_");
    fastq.append(std::to_string(i));
    fastq.push_back('\n');
    fastq.append("ACGTACGT\n");
    fastq.append("+\n");
    fastq.append("IIIIIIII\n");
  }

  output.write(fastq.data(), static_cast<std::streamsize>(fastq.size()));
  output.close();
}

compression_params make_test_params() {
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

std::vector<int> extract_percentages(const std::string &progress_output) {
  std::vector<int> percentages;
  size_t pos = 0;
  while ((pos = progress_output.find('%', pos)) != std::string::npos) {
    size_t start = pos;
    while (start > 0 && ((progress_output[start - 1] >= '0' &&
                          progress_output[start - 1] <= '9') ||
                         progress_output[start - 1] == '-')) {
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
    stream_redirect captured_stdout(std::cout);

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

  unsigned char header[10] = {};
  {
    std::ifstream raw(gzip_path, std::ios::binary);
    REQUIRE(static_cast<bool>(raw.read(reinterpret_cast<char *>(header), 10)));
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
  CHECK(flg == header[3]);
  CHECK(xfl == header[8]);
  CHECK(os == header[9]);
  const uint32_t expected_mtime = static_cast<uint32_t>(header[4]) |
                                  (static_cast<uint32_t>(header[5]) << 8) |
                                  (static_cast<uint32_t>(header[6]) << 16) |
                                  (static_cast<uint32_t>(header[7]) << 24);
  CHECK(mtime == expected_mtime);

  std::filesystem::remove_all(test_dir);
}

} // namespace
