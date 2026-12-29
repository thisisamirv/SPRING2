#include "assay_reference.h"
#include "platform.h"
#include "sha256.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

auto bytes(const std::string &hex) -> std::string {
  std::string result;
  for (std::size_t index = 0; index < hex.size(); index += 2) {
    result.push_back(
        static_cast<char>(std::stoi(hex.substr(index, 2), nullptr, 16)));
  }
  return result;
}

void write(const fs::path &path, const std::string &contents) {
  std::ofstream output(path, std::ios::binary);
  output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
  output.close();
  require(static_cast<bool>(output), "Cannot write test file.");
}

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  require(input.is_open(), "Cannot read test file.");
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

auto junction_count(const std::string &reference) -> std::size_t {
  std::size_t count = 0;
  for (std::size_t pos = 0;
       (pos = reference.find(">RNA_JUNCTION_", pos)) != std::string::npos;
       ++pos) {
    ++count;
  }
  return count;
}

void test_reference() {
  const auto root =
      fs::temp_directory_path() /
      ("spring-assay-test-" + std::to_string(spring::platform::process_id()));
  require(fs::create_directory(root), "Test directory already exists.");
  const auto genome = root / "genome.gz";
  const auto annotation = root / "annotation.gz";
  const auto capture = root / "capture.txt";
  const auto output = root / "reference.fa";
  const auto genome_bytes = bytes(
      "1f8b08000000000002ffb34bce28325448492d4e2eca2c28c9cccfe3722412385305"
      "b81309d02c4797e6b203fac3888bdab6e2072144022e007c08bb4265010000");
  const auto annotation_bytes = bytes(
      "1f8b08000000000002ff4bce2832e42c492d2ee14cadc8cfe334e43431e0d4e3d406"
      "e292a2c4bce2e4a2cc8292f8cc1405a500ff60256bae6434e586869c86a684741861"
      "5aa08ba9dccfd51d8b72b80538750000310df98bc2000000");
  write(genome, genome_bytes);
  write(annotation, annotation_bytes);
  const assay_reference::Config config{{"POS", "NEG"}, {"region::chr1:0-5(-)"}};
  const auto single = assay_reference::build(genome, annotation, config, 1);
  const auto parallel = assay_reference::build(genome, annotation, config, 2);
  require(single == parallel, "Parallel screening changed reference output.");
  require(
      spring::sha256_to_hex(spring::sha256_bytes(single)) ==
          "5c055b1a832789789c4424c5347f1b4ee33c97d826875f37598ca814d8c38b0e",
      "Reference differs from original Python builder.");
  require(single.find(">RNA_EXON_NEG\n" + std::string(40, 'G') +
                      std::string(40, 'A') + "\n") != std::string::npos,
          "Negative-strand historical exon ordering changed.");

  const std::string base_genome =
      ">chr1\n" + std::string(40, 'A') + std::string(70, 'C') +
      std::string(40, 'G') + "\n>chr2\n" + std::string(40, 'C') +
      std::string(70, 'G') + std::string(40, 'T') + "\n";
  write(genome, base_genome);
  const auto unscreened = assay_reference::build(genome, annotation, config, 1);
  require(unscreened != single, "Genomic junction candidate was not screened.");
  write(genome, base_genome + ">chr3\n" + std::string(16, 'C') +
                    std::string(15, 'T') + "\n");
  require(
      junction_count(assay_reference::build(genome, annotation, config, 1)) +
              1 ==
          junction_count(unscreened),
      "Reverse-complement genomic candidate was not screened.");
  write(genome, base_genome + ">chr3\n" + std::string(15, 'A') + "\n>chr4\n" +
                    std::string(16, 'G') + "\n");
  require(assay_reference::build(genome, annotation, config, 2) == unscreened,
          "A k-mer was incorrectly joined across contigs.");
  write(genome, base_genome + ">chr3\n" +
                    std::string(4U * 1024U * 1024U - 55, 'C') +
                    std::string(40, 'G') + std::string(15, 'A') + "\n" +
                    std::string(16, 'G') + "\n");
  require(assay_reference::build(genome, annotation, config, 2) == single,
          "A k-mer crossing the screening chunk boundary was missed.");

  write(genome, genome_bytes.substr(0, genome_bytes.size() - 3));
  bool truncated = false;
  try {
    static_cast<void>(assay_reference::build(genome, annotation, config, 1));
  } catch (const std::runtime_error &) {
    truncated = true;
  }
  require(truncated, "Truncated gzip input was accepted.");
  write(genome, genome_bytes);
  bool missing_exons = false;
  try {
    static_cast<void>(
        assay_reference::build(genome, annotation, {{"MISSING"}, {}}, 1));
  } catch (const std::runtime_error &) {
    missing_exons = true;
  }
  require(missing_exons, "Missing transcript exons were accepted.");

  const auto failed = spring::platform::run_process(
      {SPRING_ASSAY_TEST_TOOL, "--genome", genome.string(), "--annotation",
       annotation.string(), "--output", output.string()},
      &capture);
  require(failed.launch_error.empty() && failed.status != 0,
          "Incorrect input checksum was accepted.");
  require(!fs::exists(output), "Failed validation created an output.");
#ifdef _WIN32
  const auto unicode_genome = root / L"\u2603.gz";
  write(unicode_genome, genome_bytes);
  require(assay_reference::build(unicode_genome, annotation, config, 1) ==
              single,
          "Cannot decompress an input with a Unicode Windows path.");
  const auto utf8_path = unicode_genome.u8string();
  const auto unicode_result = spring::platform::run_process(
      {SPRING_ASSAY_TEST_TOOL, "--genome",
       std::string(utf8_path.begin(), utf8_path.end()), "--annotation",
       annotation.string(), "--output", output.string()},
      &capture);
  require(unicode_result.launch_error.empty() && unicode_result.status != 0 &&
              read(capture).find("SHA-256 mismatch") != std::string::npos,
          "Cannot read an input with a Unicode Windows path.");
  fs::remove(unicode_genome);
#endif
  write(output, "keep");
  const auto exists = spring::platform::run_process(
      {SPRING_ASSAY_TEST_TOOL, "--genome", genome.string(), "--annotation",
       annotation.string(), "--output", output.string()},
      &capture);
  require(exists.launch_error.empty() && exists.status != 0 &&
              read(output) == "keep",
          "Existing output was not preserved.");
  fs::remove(genome);
  fs::remove(annotation);
  fs::remove(capture);
  fs::remove(output);
  require(fs::remove(root), "Cannot remove test directory.");
}
} // namespace

auto main() -> int {
  try {
    test_reference();
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
