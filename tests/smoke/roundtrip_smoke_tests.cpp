// Merged smoke round-trip tests.
#include "application_runner.h"
#include "file_assertions.h"
#include "test_environment.h"
#include "test_file_io.h"
#include "test_workspace.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <stdexcept>
#include <string>
#include <string_view>

// --- from basic_roundtrip_smoke_tests.cpp ---

using test_support::expect_gzip_output_matches;
using test_support::expect_text_match;
using test_support::normalize_text;
using test_support::TestWorkspace;
using test_support::application::asset_path;
using test_support::application::run_spring;

namespace {

TEST_CASE("Smoke text normalization preserves bare carriage returns") {
  CHECK(normalize_text("first\r\nsecond\rthird\n") == "first\nsecond\rthird\n");
}

TEST_CASE("Shared gzip reader handles concatenated members and corruption") {
  const TestWorkspace workspace("shared_gzip_reader");
  const std::string first =
      test_support::read_file_binary(asset_path("fixture_5.fastq.gz"));
  const std::string second =
      test_support::read_file_binary(asset_path("fixture_9.fastq.gz"));
  const std::string expected =
      test_support::read_file_binary(asset_path("fixture_4.fastq")) +
      test_support::read_file_binary(asset_path("fixture_8.fastq"));
  const auto concatenated = workspace.path("concatenated.gz");
  {
    std::ofstream output(concatenated, std::ios::binary);
    REQUIRE(output.is_open());
    output << first;
    output.put('\0');
    output << second;
    output.put('\0');
    output.close();
    REQUIRE(output.good());
  }
  CHECK(test_support::read_gzip_file_binary(concatenated) == expected);

  REQUIRE(!first.empty());
  const auto truncated = workspace.path("truncated.gz");
  {
    std::ofstream output(truncated, std::ios::binary);
    REQUIRE(output.is_open());
    output.write(first.data(), static_cast<std::streamsize>(first.size() - 1));
    output.close();
    REQUIRE(output.good());
  }
  CHECK_THROWS_AS(test_support::read_gzip_file_binary(truncated),
                  std::runtime_error);
}

TEST_CASE("Smoke fastq round-trip") {
  const TestWorkspace workspace("fastq_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke subprocess preserves paths with spaces and shell characters") {
  const TestWorkspace workspace("argv_special_paths");
  const auto input = workspace.path("input with spaces ' & shell.fastq");
  const auto archive = workspace.path("archive with spaces ' & shell.sp");
  const auto output = workspace.path("output with spaces ' & shell.fastq");

  std::filesystem::copy_file(asset_path("fixture_4.fastq"), input);
  run_spring({"-c", "--R1", input, "-o", archive});
  run_spring({"-d", "-i", archive, "-o", output});
  expect_text_match({.actual = output, .expected = input});
}

TEST_CASE("Smoke fasta round-trip") {
  const TestWorkspace workspace("fasta_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fasta");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_2.fasta"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_2.fasta")});
}

TEST_CASE("Smoke paired fastq round-trip") {
  const TestWorkspace workspace("paired_fastq_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "--R2",
      asset_path("fixture_8.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_8.fastq"),
  });
}

TEST_CASE("Smoke paired fasta round-trip") {
  const TestWorkspace workspace("paired_fasta_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_2.fasta"),
      "--R2",
      asset_path("fixture_6.fasta"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_2.fasta"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_6.fasta"),
  });
}

TEST_CASE("Smoke long-read round-trip") {
  const TestWorkspace workspace("long_read_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_1.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_1.fastq")});
}

} // namespace

// --- from grouped_roundtrip_smoke_tests.cpp ---

namespace {

TEST_CASE("Smoke paired reads plus single index lane round-trip") {
  const TestWorkspace workspace("paired_with_i1_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "--R2",
      asset_path("fixture_8.fastq"),
      "--I1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_8.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I1"),
      .expected = asset_path("fixture_4.fastq"),
  });
}

TEST_CASE("Smoke paired reads plus paired index lanes round-trip") {
  const TestWorkspace workspace("paired_with_i1_i2_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "--R2",
      asset_path("fixture_8.fastq"),
      "--I1",
      asset_path("fixture_4.fastq"),
      "--I2",
      asset_path("fixture_8.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_8.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I2"),
      .expected = asset_path("fixture_8.fastq"),
  });
}

TEST_CASE("Smoke paired reads plus R3 round-trip") {
  const TestWorkspace workspace("paired_with_r3_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "--R2",
      asset_path("fixture_8.fastq"),
      "--R3",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_8.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R3"),
      .expected = asset_path("fixture_4.fastq"),
  });
}

TEST_CASE("Smoke paired reads plus R3 and paired index lanes round-trip") {
  const TestWorkspace workspace("paired_with_r3_i1_i2_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "--R2",
      asset_path("fixture_8.fastq"),
      "--R3",
      asset_path("fixture_4.fastq"),
      "--I1",
      asset_path("fixture_4.fastq"),
      "--I2",
      asset_path("fixture_8.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_8.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R3"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I2"),
      .expected = asset_path("fixture_8.fastq"),
  });
}

} // namespace

// --- from gzip_roundtrip_smoke_tests.cpp ---

namespace {

TEST_CASE("Smoke plain fastq decompresses to gzip output") {
  const TestWorkspace workspace("plain_fastq_to_gzip_output");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq.gz");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_gzip_output_matches(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke paired fastq gzipped input round-trip") {
  const TestWorkspace workspace("paired_fastq_gzip_input_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_5.fastq.gz"),
      "--R2",
      asset_path("fixture_9.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix, "-uz"});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_8.fastq"),
  });
}

TEST_CASE("Smoke paired fasta gzipped input round-trip") {
  const TestWorkspace workspace("paired_fasta_gzip_input_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_3.fasta.gz"),
      "--R2",
      asset_path("fixture_7.fasta.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix, "-uz"});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_2.fasta"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_6.fasta"),
  });
}

TEST_CASE("Smoke single gzipped fastq round-trip") {
  const TestWorkspace workspace("single_fastq_gzip_input_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_5.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output, "-uz"});
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke single gzipped fastq input to gzipped output") {
  const TestWorkspace workspace("single_fastq_gzip_to_gzip_output");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq.gz");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_5.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_gzip_output_matches(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke paired gzipped fastq input to gzipped outputs") {
  const TestWorkspace workspace("paired_fastq_gzip_to_gzip_outputs");
  const auto archive = workspace.path("archive.sp");
  const auto output_1 = workspace.path("tmp.R1.fastq.gz");
  const auto output_2 = workspace.path("tmp.R2.fastq.gz");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_5.fastq.gz"),
      "--R2",
      asset_path("fixture_9.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_1, output_2});
  expect_gzip_output_matches(
      {.actual = output_1, .expected = asset_path("fixture_4.fastq")});
  expect_gzip_output_matches(
      {.actual = output_2, .expected = asset_path("fixture_8.fastq")});
}

TEST_CASE("Smoke paired gzipped input restores .gz on generated prefix names") {
  const TestWorkspace workspace("paired_gzip_prefix_restores_gz");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_5.fastq.gz"),
      "--R2",
      asset_path("fixture_9.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_gzip_output_matches({
      .actual = workspace.path("tmp.R1.gz"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_gzip_output_matches({
      .actual = workspace.path("tmp.R2.gz"),
      .expected = asset_path("fixture_8.fastq"),
  });
}

TEST_CASE("Smoke single gzipped input restores default basename with .gz") {
  const TestWorkspace workspace("single_gzip_default_basename_gz");
  const auto archive = workspace.path("archive.sp");
  // Keep restore inside the workspace so a failed assert cannot leave
  // fixture_5.fastq.gz in the process cwd (or clobber data/fixtures).
  const auto restored = workspace.path("fixture_5.fastq.gz");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_5.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", restored});
  expect_gzip_output_matches(
      {.actual = restored, .expected = asset_path("fixture_4.fastq")});
}

// --- lossless handling of unusual-but-valid input ---

namespace {

constexpr uint32_t kLcgMultiplier = 1664525U;
constexpr uint32_t kLcgIncrement = 1013904223U;
constexpr uint32_t kLcgOutputShift = 24U;
constexpr std::size_t kFastaLineWidth = 60;
constexpr std::size_t kShortFastqReadLength = 70;
constexpr std::size_t kTinyFastqReadLength = 50;
constexpr std::size_t kLongFastaRecordLength = 1500;
constexpr int kLowercaseEvery = 3;

// Deterministic pseudo-random bases so the inputs are reproducible.
class BaseGenerator {
public:
  explicit BaseGenerator(const uint32_t seed) : state_(seed) {}

  auto next() -> uint32_t {
    state_ = (state_ * kLcgMultiplier) + kLcgIncrement;
    return state_;
  }

  auto bases(const std::size_t count) -> std::string {
    constexpr std::string_view kAlphabet = "ACGT";
    std::string result;
    result.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
      result.push_back(
          kAlphabet.at((next() >> kLcgOutputShift) % kAlphabet.size()));
    }
    return result;
  }

private:
  uint32_t state_;
};

struct TextFile {
  std::string path;
  std::string text;
};

void write_text(const TextFile &file) {
  std::ofstream out(file.path, std::ios::binary);
  out << file.text;
}

struct FastaShape {
  std::size_t records;
  std::size_t length;
  std::size_t empty_every;
};

auto wrapped_fasta(BaseGenerator &generator, const FastaShape &shape)
    -> std::string {
  std::string text;
  for (std::size_t record = 0; record < shape.records; ++record) {
    text += ">s" + std::to_string(record) + "\n";
    if (shape.empty_every != 0 && record % shape.empty_every == 0) {
      continue;
    }
    const std::string bases = generator.bases(shape.length);
    for (std::size_t start = 0; start < shape.length;
         start += kFastaLineWidth) {
      text += bases.substr(start, kFastaLineWidth) + "\n";
    }
  }
  return text;
}

struct FastqShape {
  int records;
  std::size_t length;
};

auto fastq_text(BaseGenerator &generator, const FastqShape &shape)
    -> std::string {
  std::string text;
  for (int record = 0; record < shape.records; ++record) {
    text += "@r" + std::to_string(record) + "\n" +
            generator.bases(shape.length) + "\n+\n" +
            std::string(shape.length, 'I') + "\n";
  }
  return text;
}

struct RoundTripCase {
  std::string workspace_name;
  std::string extension;
  std::string text;
};

void expect_exact_round_trip(const RoundTripCase &round_trip) {
  const TestWorkspace workspace(round_trip.workspace_name);
  const auto input = workspace.path("input." + round_trip.extension);
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("output." + round_trip.extension);
  write_text({.path = input, .text = round_trip.text});
  run_spring({"-c", "--R1", input, "-o", archive});
  run_spring({"-d", "-i", archive, "-o", output});
  test_support::expect_files_identical(output, input);
}

} // namespace

TEST_CASE("Smoke lower-case and mixed-case bases round-trip") {
  constexpr int kRecords = 400;
  constexpr unsigned int kSeed = 7;
  BaseGenerator generator(kSeed);
  std::string text;
  for (int record = 0; record < kRecords; ++record) {
    std::string bases = generator.bases(kShortFastqReadLength);
    if (record % kLowercaseEvery == 0) {
      std::ranges::transform(bases, bases.begin(), [](const char base) {
        return static_cast<char>(base - 'A' + 'a');
      });
    }
    text += "@r" + std::to_string(record) + "\n" + bases + "\n+\n" +
            std::string(kShortFastqReadLength, 'I') + "\n";
  }
  expect_exact_round_trip({
      .workspace_name = "lowercase_roundtrip",
      .extension = "fastq",
      .text = text,
  });
}

TEST_CASE("Smoke wrapped FASTA keeps its layout for long records") {
  constexpr std::size_t kRecords = 6;
  constexpr unsigned int kSeed = 11;
  BaseGenerator generator(kSeed);
  // Longer than the short-read limit, so the long-read path is used.
  const FastaShape shape{
      .records = kRecords,
      .length = kLongFastaRecordLength,
      .empty_every = 0,
  };
  expect_exact_round_trip({
      .workspace_name = "long_wrapped_fasta",
      .extension = "fasta",
      .text = wrapped_fasta(generator, shape),
  });
}

TEST_CASE("Smoke FASTA layouts exceed the 16-bit segment limit") {
  const TestWorkspace workspace("large_fasta_layout");
  const auto input = workspace.path("input.fasta");
  std::string text = ">short\nAC\nGT\n>limit\n";
  constexpr std::size_t kMaxSegmentCount = UINT16_MAX;
  constexpr std::size_t kEmptyLineIndex = 42;
  for (std::size_t i = 0; i < kMaxSegmentCount; ++i) {
    text += "ACGT\n";
  }
  text += ">over-limit\r\n";
  for (std::size_t i = 0; i <= kMaxSegmentCount; ++i) {
    text += i == kEmptyLineIndex ? "\r\n" : "TGCA\n";
  }
  write_text({.path = input, .text = text});

  for (const std::string route : {"memory", "disk"}) {
    const auto archive = workspace.path(route + ".sp");
    const auto output = workspace.path(route + ".fasta");
    run_spring({
        "-c",
        "--R1",
        input,
        "-o",
        archive,
        "-t",
        "1",
        "--compression-route",
        route,
    });
    const auto preview = test_support::application::run_spring_capture(
        {"--preview", "-i", archive, "--json"});
    REQUIRE(preview.status == 0);
    CHECK(preview.output.find("\"archive_format_version\": 3") !=
          std::string::npos);
    run_spring({"-d", "-i", archive, "-o", output, "-t", "1"});
    test_support::expect_files_identical(output, input);
  }
}

TEST_CASE("Smoke FASTA records without sequence lines are preserved") {
  constexpr std::size_t kRecords = 60;
  constexpr std::size_t kLength = 120;
  constexpr std::size_t kEmptyEvery = 4;
  constexpr unsigned int kSeed = 13;
  BaseGenerator generator(kSeed);
  const FastaShape shape{
      .records = kRecords,
      .length = kLength,
      .empty_every = kEmptyEvery,
  };
  expect_exact_round_trip({
      .workspace_name = "empty_fasta_records",
      .extension = "fasta",
      .text = wrapped_fasta(generator, shape),
  });
}

TEST_CASE("Smoke FASTQ with a trailing blank line round-trips exactly") {
  constexpr int kRecords = 100;
  constexpr unsigned int kSeed = 17;
  BaseGenerator generator(kSeed);
  const std::string text =
      fastq_text(generator, {
                                .records = kRecords,
                                .length = kTinyFastqReadLength,
                            });
  const TestWorkspace workspace("trailing_blank_line");
  const auto input = workspace.path("input.fastq");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("output.fastq");
  write_text({.path = input, .text = text + "\n"});
  run_spring({"-c", "--R1", input, "-o", archive});
  run_spring({"-d", "-i", archive, "-o", output});
  test_support::expect_files_identical(output, input);
}

TEST_CASE(
    "Smoke reads-only archive without order restores in any block count") {
  // -s o keeps no IDs, so there is one ID block per 256k reads; decoding must
  // not mistake the block count for the encoder thread count.
  constexpr std::size_t kGenomeLength = 20000;
  constexpr int kReads = 270000;
  constexpr unsigned kGenomeStartRandomShift = 8U;
  constexpr unsigned int kSeed = 19;
  BaseGenerator generator(kSeed);
  const std::string genome = generator.bases(kGenomeLength);
  const TestWorkspace workspace("strip_order_many_blocks");
  const auto input = workspace.path("input.fastq");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("output.fastq");
  {
    std::ofstream out(input, std::ios::binary);
    for (int record = 0; record < kReads; ++record) {
      const std::size_t start = (generator.next() >> kGenomeStartRandomShift) %
                                (genome.size() - kTinyFastqReadLength);
      out << "@r" << record << "\n"
          << genome.substr(start, kTinyFastqReadLength) << "\n+\n"
          << std::string(kTinyFastqReadLength, 'I') << "\n";
    }
  }
  run_spring({"-c", "--R1", input, "-o", archive, "-t", "1", "-s", "o"});
  run_spring({"-d", "-i", archive, "-o", output});
  CHECK(std::filesystem::file_size(output) > 0);
}

} // namespace
