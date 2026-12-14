// Unit tests for workflow hardening: format sniffing and bitset dispatch.

#include "../support/doctest.h"

#include "compression_dispatch.h"
#include "workflow_api.h"
#include "workflow_internal.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace spring;

namespace {

std::filesystem::path write_temp_file(const std::string &name,
                                      const std::string &contents) {
  const auto path =
      std::filesystem::temp_directory_path() / ("spring2_wf_" + name);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << contents;
  out.close();
  return path;
}

} // namespace

TEST_CASE("detect_input_format_from_content rejects truncated @ FASTQ") {
  const auto path = write_temp_file("trunc.fastq", "@read1\nACGT\n");
  bool detected = false;
  CHECK_THROWS_AS(detect_input_format_from_content(path.string(), detected),
                  std::runtime_error);
  std::filesystem::remove(path);

  const auto ok = write_temp_file("ok.fastq", "@read1\nACGT\n+\nIIII\n");
  CHECK(detect_input_format_from_content(ok.string(), detected) ==
        input_record_format::fastq);
  CHECK(detected);
  std::filesystem::remove(ok);

  const auto fasta = write_temp_file("ok.fasta", ">read1\nACGT\n");
  CHECK(detect_input_format_from_content(fasta.string(), detected) ==
        input_record_format::fasta);
  std::filesystem::remove(fasta);
}

TEST_CASE("rounded_bitset_size rejects zero encoded bits") {
  CHECK_THROWS_AS((void)rounded_bitset_size(0), std::runtime_error);
  CHECK(rounded_bitset_size(1) == 64);
  CHECK(rounded_bitset_size(64) == 64);
  CHECK(rounded_bitset_size(65) == 128);
}

TEST_CASE("compress rejects non-positive threads and out-of-range levels") {
  CompressOptions options;
  options.input_paths = {"missing.fastq"};
  options.output_paths = {"out.sp"};
  options.num_threads = 0;
  CHECK_THROWS_AS(compress(options), std::runtime_error);

  options.num_threads = 1;
  options.compression_level = 0;
  CHECK_THROWS_AS(compress(options), std::runtime_error);

  options.compression_level = 10;
  CHECK_THROWS_AS(compress(options), std::runtime_error);
}
