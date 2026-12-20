// Merged smoke round-trip tests.
#include "smoke_test_support.h"

#include <filesystem>

// --- from basic_roundtrip_smoke_tests.cpp ---

using smoke_test_support::asset_path;
using smoke_test_support::expect_gzip_output_matches;
using smoke_test_support::expect_text_match;
using smoke_test_support::run_spring;
using smoke_test_support::SmokeWorkspace;

namespace {

TEST_CASE("Smoke fastq round-trip") {
  const SmokeWorkspace workspace("fastq_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_text_match({.actual = output, .expected = asset_path("test_1.fastq")});
}

TEST_CASE("Smoke subprocess preserves paths with spaces and shell characters") {
  const SmokeWorkspace workspace("argv_special_paths");
  const auto input = workspace.path("input with spaces ' & shell.fastq");
  const auto archive = workspace.path("archive with spaces ' & shell.sp");
  const auto output = workspace.path("output with spaces ' & shell.fastq");

  std::filesystem::copy_file(asset_path("test_1.fastq"), input);
  run_spring({"-c", "--R1", input, "-o", archive});
  run_spring({"-d", "-i", archive, "-o", output});
  expect_text_match({.actual = output, .expected = input});
}

TEST_CASE("Smoke fasta round-trip") {
  const SmokeWorkspace workspace("fasta_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fasta");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fasta"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_text_match({.actual = output, .expected = asset_path("test_1.fasta")});
}

TEST_CASE("Smoke paired fastq round-trip") {
  const SmokeWorkspace workspace("paired_fastq_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq"),
      "--R2",
      asset_path("test_2.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("test_2.fastq"),
  });
}

TEST_CASE("Smoke paired fasta round-trip") {
  const SmokeWorkspace workspace("paired_fasta_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fasta"),
      "--R2",
      asset_path("test_2.fasta"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("test_1.fasta"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("test_2.fasta"),
  });
}

TEST_CASE("Smoke long-read round-trip") {
  const SmokeWorkspace workspace("long_read_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "--R1",
      asset_path("sample.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_text_match({.actual = output, .expected = asset_path("sample.fastq")});
}

} // namespace

// --- from grouped_roundtrip_smoke_tests.cpp ---

namespace {

TEST_CASE("Smoke paired reads plus single index lane round-trip") {
  const SmokeWorkspace workspace("paired_with_i1_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq"),
      "--R2",
      asset_path("test_2.fastq"),
      "--I1",
      asset_path("test_1.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("test_2.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I1"),
      .expected = asset_path("test_1.fastq"),
  });
}

TEST_CASE("Smoke paired reads plus paired index lanes round-trip") {
  const SmokeWorkspace workspace("paired_with_i1_i2_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq"),
      "--R2",
      asset_path("test_2.fastq"),
      "--I1",
      asset_path("test_1.fastq"),
      "--I2",
      asset_path("test_2.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("test_2.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I1"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I2"),
      .expected = asset_path("test_2.fastq"),
  });
}

TEST_CASE("Smoke paired reads plus R3 round-trip") {
  const SmokeWorkspace workspace("paired_with_r3_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq"),
      "--R2",
      asset_path("test_2.fastq"),
      "--R3",
      asset_path("test_1.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("test_2.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R3"),
      .expected = asset_path("test_1.fastq"),
  });
}

TEST_CASE("Smoke paired reads plus R3 and paired index lanes round-trip") {
  const SmokeWorkspace workspace("paired_with_r3_i1_i2_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq"),
      "--R2",
      asset_path("test_2.fastq"),
      "--R3",
      asset_path("test_1.fastq"),
      "--I1",
      asset_path("test_1.fastq"),
      "--I2",
      asset_path("test_2.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("test_2.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R3"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I1"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.I2"),
      .expected = asset_path("test_2.fastq"),
  });
}

} // namespace

// --- from gzip_roundtrip_smoke_tests.cpp ---

namespace {

TEST_CASE("Smoke plain fastq decompresses to gzip output") {
  const SmokeWorkspace workspace("plain_fastq_to_gzip_output");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq.gz");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_gzip_output_matches(
      {.actual = output, .expected = asset_path("test_1.fastq")});
}

TEST_CASE("Smoke paired fastq gzipped input round-trip") {
  const SmokeWorkspace workspace("paired_fastq_gzip_input_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq.gz"),
      "--R2",
      asset_path("test_2.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix, "-u"});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("test_2.fastq"),
  });
}

TEST_CASE("Smoke paired fasta gzipped input round-trip") {
  const SmokeWorkspace workspace("paired_fasta_gzip_input_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fasta.gz"),
      "--R2",
      asset_path("test_2.fasta.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix, "-u"});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("test_1.fasta"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("test_2.fasta"),
  });
}

TEST_CASE("Smoke single gzipped fastq round-trip") {
  const SmokeWorkspace workspace("single_fastq_gzip_input_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output, "-u"});
  expect_text_match({.actual = output, .expected = asset_path("test_1.fastq")});
}

TEST_CASE("Smoke single gzipped fastq input to gzipped output") {
  const SmokeWorkspace workspace("single_fastq_gzip_to_gzip_output");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq.gz");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_gzip_output_matches(
      {.actual = output, .expected = asset_path("test_1.fastq")});
}

TEST_CASE("Smoke paired gzipped fastq input to gzipped outputs") {
  const SmokeWorkspace workspace("paired_fastq_gzip_to_gzip_outputs");
  const auto archive = workspace.path("archive.sp");
  const auto output_1 = workspace.path("tmp.R1.fastq.gz");
  const auto output_2 = workspace.path("tmp.R2.fastq.gz");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq.gz"),
      "--R2",
      asset_path("test_2.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_1, output_2});
  expect_gzip_output_matches(
      {.actual = output_1, .expected = asset_path("test_1.fastq")});
  expect_gzip_output_matches(
      {.actual = output_2, .expected = asset_path("test_2.fastq")});
}

TEST_CASE("Smoke paired gzipped input restores .gz on generated prefix names") {
  const SmokeWorkspace workspace("paired_gzip_prefix_restores_gz");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq.gz"),
      "--R2",
      asset_path("test_2.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output_prefix});
  expect_gzip_output_matches({
      .actual = workspace.path("tmp.R1.gz"),
      .expected = asset_path("test_1.fastq"),
  });
  expect_gzip_output_matches({
      .actual = workspace.path("tmp.R2.gz"),
      .expected = asset_path("test_2.fastq"),
  });
}

TEST_CASE("Smoke single gzipped input restores default basename with .gz") {
  const SmokeWorkspace workspace("single_gzip_default_basename_gz");
  const auto archive = workspace.path("archive.sp");
  // Keep restore inside the workspace so a failed assert cannot leave
  // test_1.fastq.gz in the process cwd (or clobber tests/data fixtures).
  const auto restored = workspace.path("test_1.fastq.gz");

  run_spring({
      "-c",
      "--R1",
      asset_path("test_1.fastq.gz"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", restored});
  expect_gzip_output_matches(
      {.actual = restored, .expected = asset_path("test_1.fastq")});
}

} // namespace
