// Application command and output-path unit tests.
#include "../../src/archive/bundle_manifest.h"
#include "../support/doctest/doctest.h"
#include "app/command_api.h"
#include "app/command_internal.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <ios>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

// Application command and path-validation cases.

using spring::compress;
using spring::CompressOptions;
using spring::detect_input_format_from_content;
using spring::input_record_format;

namespace {

struct temp_file_spec {
  std::string name;
  std::string contents;
};

auto write_temp_file(const temp_file_spec &spec) -> std::filesystem::path {
  const auto path =
      std::filesystem::temp_directory_path() / ("spring2_app_" + spec.name);
  const auto open_mode =
      static_cast<std::ios::openmode>(static_cast<unsigned>(std::ios::binary) |
                                      static_cast<unsigned>(std::ios::trunc));
  std::ofstream out(path, open_mode);
  out << spec.contents;
  out.close();
  return path;
}

} // namespace

TEST_CASE("detect_input_format_from_content rejects truncated @ FASTQ") {
  const auto path =
      write_temp_file({.name = "trunc.fastq", .contents = "@read1\nACGT\n"});
  bool detected = false;
  CHECK_THROWS_AS(detect_input_format_from_content(path.string(), detected),
                  std::runtime_error);
  std::filesystem::remove(path);

  const auto ok = write_temp_file(
      {.name = "ok.fastq", .contents = "@read1\nACGT\n+\nIIII\n"});
  CHECK(detect_input_format_from_content(ok.string(), detected) ==
        input_record_format::fastq);
  CHECK(detected);
  std::filesystem::remove(ok);

  const auto fasta =
      write_temp_file({.name = "ok.fasta", .contents = ">read1\nACGT\n"});
  CHECK(detect_input_format_from_content(fasta.string(), detected) ==
        input_record_format::fasta);
  std::filesystem::remove(fasta);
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

  constexpr int kInvalidCompressionLevel = 10;
  options.compression_level = kInvalidCompressionLevel;
  CHECK_THROWS_AS(compress(options), std::runtime_error);
}

TEST_CASE("default archive names keep dotted sample names") {
  CHECK(spring::default_archive_name_from_input("dir/run.A.fq") == "run.A.sp");
  CHECK(spring::default_archive_name_from_input("reads.fastq.gz") ==
        "reads.sp");
  CHECK(spring::default_archive_name_from_input("sample.R1.FASTQ") ==
        "sample.R1.sp");
  CHECK(spring::default_archive_name_from_input("reads.txt") == "reads.sp");
}

TEST_CASE("compression target must not alias an input through a link") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() /
      ("spring2_wf_alias_" + std::to_string(tick));
  std::filesystem::create_directories(dir);
  const std::string input = (dir / "reads.fq").string();
  {
    std::ofstream out(input, std::ios::binary);
    out << "@r\nACGT\n+\nIIII\n";
  }
  const std::string alias = (dir / "alias.sp").string();
  std::error_code link_error;
  std::filesystem::create_hard_link(input, alias, link_error);

  CHECK_THROWS_AS(spring::validate_compression_target({input}, input),
                  std::runtime_error);
  if (!link_error) {
    CHECK_THROWS_AS(spring::validate_compression_target({input}, alias),
                    std::runtime_error);
  }
  CHECK_NOTHROW(spring::validate_compression_target(
      {input}, (dir / "fresh.sp").string()));
  std::filesystem::remove_all(dir);
}

TEST_CASE("grouped default outputs never leave the working directory") {
  spring::bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.r1_name = "../escaped_r1.fq";
  manifest.r2_name = "/abs/path/r2.fq";
  const auto outputs = spring::build_default_grouped_output_paths(manifest);
  REQUIRE(outputs.size() == 2);
  for (const std::string &output : outputs) {
    CAPTURE(output);
    CHECK(std::filesystem::path(output).parent_path().empty());
  }
}

TEST_CASE("paired default decompression names stay distinct") {
  const auto io = spring::resolve_decompression_io(
      {"pair.sp"}, {}, /*paired_end=*/true, false, false, false, "dir1/s.fq",
      "dir2/s.fq", /*fasta_mode=*/false);
  CHECK(io.output_path_1 != io.output_path_2);
}
