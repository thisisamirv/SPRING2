// Merged smoke CLI / determinism tests.
#include "application_runner.h"
#include "environment.h"
#include "file_assertions.h"
#include "platform.h"
#include "test_environment.h"
#include "test_paths.h"
#include "test_workspace.h"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

// --- from cli_mode_smoke_tests.cpp ---

using test_support::expect_files_identical;
using test_support::expect_line_count_match;
using test_support::expect_sorted_match;
using test_support::expect_text_match;
using test_support::TestWorkspace;
using test_support::application::asset_path;
using test_support::application::run_preview_capture;
using test_support::application::run_spring;
using test_support::application::run_spring_capture;
using test_support::application::run_spring_exit_code;
using test_support::application::smoke_compress_threads;
using test_support::application::smoke_decompress_threads;

namespace {

TEST_CASE("Platform environment helper restores values") {
  const std::string name = "SPRING2_SMOKE_PLATFORM_HELPER_TEST_" +
                           std::to_string(spring::platform::process_id());
  const auto original = spring::read_environment_variable(name);
  {
    const test_support::ScopedProcessEnvVar outer(name.c_str(), "outer");
    const auto outer_value = spring::read_environment_variable(name);
    REQUIRE(outer_value.has_value());
    CHECK(outer_value.value_or("") == "outer");
    {
      const test_support::ScopedProcessEnvVar inner(name.c_str(), nullptr);
      CHECK_FALSE(spring::read_environment_variable(name).has_value());
      CHECK(spring::platform::set_environment(name.c_str(), nullptr));
    }
    CHECK(spring::read_environment_variable(name) == outer_value);
    CHECK(spring::platform::set_environment(name.c_str(), ""));
    const auto empty_value = spring::read_environment_variable(name);
    REQUIRE(empty_value.has_value());
    CHECK(empty_value.value_or("not empty").empty());
  }
  CHECK(spring::read_environment_variable(name) == original);
  CHECK_FALSE(spring::platform::set_environment("", "value"));
  CHECK_FALSE(spring::platform::set_environment(nullptr, "value"));
}

TEST_CASE("Platform process helper reports launch errors") {
  const auto empty = spring::platform::run_process({}, nullptr);
  CHECK(empty.status != 0);
  CHECK_FALSE(empty.launch_error.empty());

  const TestWorkspace workspace("missing_process");
  const std::filesystem::path capture = workspace.path("capture.log");
  const auto missing = spring::platform::run_process(
      {workspace.path("missing-executable")}, &capture);
  CHECK(missing.status != 0);
  CHECK_FALSE(missing.launch_error.empty());
}

TEST_CASE("Platform volume keys match across directories on one filesystem") {
  const TestWorkspace workspace("platform_volume_key");
  const std::filesystem::path nested = workspace.path("nested");
  REQUIRE(std::filesystem::create_directory(nested));
  const auto key =
      spring::platform::filesystem_volume_key(nested.parent_path());
  CHECK_FALSE(key.empty());
  CHECK(spring::platform::filesystem_volume_key(nested) == key);
}

TEST_CASE("Platform private directory creation preserves existing paths") {
  const TestWorkspace workspace("private_directory");
  const std::filesystem::path directory = workspace.path("private");
  const auto created = spring::platform::create_private_directory(directory);
  REQUIRE(created.created);
  CHECK_FALSE(created.permission_failed);
  CHECK_FALSE(created.error);
  CHECK(std::filesystem::is_directory(directory));
  const auto initial_permissions =
      std::filesystem::status(directory).permissions();
  const auto marker = directory / "marker";
  {
    std::ofstream output(marker);
    output << "keep";
    REQUIRE(output.good());
  }
#ifndef _WIN32
  CHECK((initial_permissions & (std::filesystem::perms::group_all |
                                std::filesystem::perms::others_all)) ==
        std::filesystem::perms::none);
#endif
  const auto existing = spring::platform::create_private_directory(directory);
  CHECK_FALSE(existing.created);
  CHECK_FALSE(existing.permission_failed);
  CHECK_FALSE((existing.error && existing.error != std::errc::file_exists));
  CHECK(std::filesystem::exists(marker));
  CHECK(std::filesystem::status(directory).permissions() ==
        initial_permissions);
  const auto missing = spring::platform::create_private_directory(
      directory / "missing-parent" / "child");
  CHECK_FALSE(missing.created);
  CHECK(static_cast<bool>(missing.error));
}

TEST_CASE("Platform process status normalization preserves failures") {
  constexpr int kExitCode = 7;
  CHECK(spring::platform::normalize_process_status(-1) == -1);
#ifdef _WIN32
  CHECK(spring::platform::normalize_process_status(kExitCode) == kExitCode);
#else
  constexpr unsigned int kExitStatusShift = 8;
  constexpr int kSignalStatus = 9;
  CHECK(spring::platform::normalize_process_status(static_cast<int>(
            static_cast<unsigned int>(kExitCode) << kExitStatusShift)) ==
        kExitCode);
  CHECK(spring::platform::normalize_process_status(kSignalStatus) ==
        kSignalStatus);
#endif
}

TEST_CASE("Smoke multi-threaded single-end round-trip") {
  const TestWorkspace workspace("threaded_single_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
      "-t",
      std::to_string(smoke_compress_threads()),
  });
  run_spring({
      "-d",
      "-i",
      archive,
      "-o",
      output,
      "-t",
      std::to_string(smoke_decompress_threads()),
  });
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke multi-threaded paired-end round-trip") {
  const TestWorkspace workspace("threaded_paired_roundtrip");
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
      "-t",
      std::to_string(smoke_compress_threads()),
  });
  run_spring({
      "-d",
      "-i",
      archive,
      "-o",
      output_prefix,
      "-t",
      std::to_string(smoke_decompress_threads()),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_8.fastq"),
  });
}

TEST_CASE("Smoke sorted output single-end round-trip") {
  const TestWorkspace workspace("sorted_single_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring(
      {"-c", "--R1", asset_path("fixture_4.fastq"), "-o", archive, "-s", "o"});
  run_spring({"-d", "-i", archive, "-o", output});
  expect_sorted_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke sorted output paired-end round-trip") {
  const TestWorkspace workspace("sorted_paired_roundtrip");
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
      "-s",
      "o",
      "-t",
      std::to_string(smoke_compress_threads()),
  });
  run_spring({
      "-d",
      "-i",
      archive,
      "-o",
      output_prefix,
      "-t",
      std::to_string(smoke_decompress_threads()),
  });
  expect_sorted_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_sorted_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_8.fastq"),
  });
}

TEST_CASE("Smoke memory capping round-trip") {
  const TestWorkspace workspace("memory_capping_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-m",
      "0.1",
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-m", "0.1", "-d", "-i", archive, "-o", output});
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE(
    "Smoke disk-path paired round-trip (external MPHF / thread capping)") {
  // Forces disk-backed compression path via -m 0.1 on paired-end input,
  // exercising the external-MPHF / thread-capping decision block for both R1
  // and R2 streams.
  const TestWorkspace workspace("disk_path_paired_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output_prefix = workspace.path("tmp");

  run_spring({
      "-m",
      "0.1",
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "--R2",
      asset_path("fixture_8.fastq"),
      "-o",
      archive,
  });
  run_spring({"-m", "0.1", "-d", "-i", archive, "-o", output_prefix});
  expect_text_match({
      .actual = workspace.path("tmp.R1"),
      .expected = asset_path("fixture_4.fastq"),
  });
  expect_text_match({
      .actual = workspace.path("tmp.R2"),
      .expected = asset_path("fixture_8.fastq"),
  });
}

TEST_CASE("Smoke disk-path quality/ID reorder round-trip (order-stripped "
          "streaming)") {
  // Forces disk-backed compression with -m 0.1 and strips read order (-s o)
  // so that quality and ID streams must be reordered via the disk-backed
  // streaming path (reorder_compress_quality_id from file).
  const TestWorkspace workspace("disk_path_sorted_roundtrip");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-m",
      "0.1",
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-s",
      "o",
      "-o",
      archive,
  });
  run_spring({"-m", "0.1", "-d", "-i", archive, "-o", output});
  expect_sorted_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke preview preserves archive notes and filenames") {
  const TestWorkspace workspace("preview_validation");
  const auto archive = workspace.path("archive.sp");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-n",
      "SMOKE_TEST_NOTE",
      "-o",
      archive,
  });
  const std::string preview = run_preview_capture(archive);
  CHECK(preview.find("SMOKE_TEST_NOTE") != std::string::npos);
  CHECK(preview.find("fixture_4.fastq") != std::string::npos);
}

TEST_CASE("Smoke lossy ill_bin preserves record count") {
  const TestWorkspace workspace("lossy_ill_bin");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "-q",
      "ill_bin",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_line_count_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke lossy binary preserves record count") {
  const TestWorkspace workspace("lossy_binary");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "-q",
      "binary",
      "30",
      "40",
      "10",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_line_count_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke -q lossless leaves following -o path for output") {
  // Regression: greedy -q used to swallow the next non-option token, so
  // `-q lossless -o archive.sp` was fine but a misplaced path after lossless
  // must not be treated as a quality argument.
  const TestWorkspace workspace("qmod_fixed_arity");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-q",
      "lossless",
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke stripping ids preserves record count") {
  const TestWorkspace workspace("strip_ids");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "-s",
      "i",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_line_count_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke stripping quality preserves record count") {
  const TestWorkspace workspace("strip_quality");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "-s",
      "q",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-i", archive, "-o", output});
  expect_line_count_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke decompress with --audit runs audit then restores") {
  const TestWorkspace workspace("decompress_with_audit");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("tmp.fastq");

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
  });
  run_spring({"-d", "-a", "-i", archive, "-o", output});
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
}

TEST_CASE("Smoke preview --audit verifies an archive without writing output") {
  const TestWorkspace workspace("preview_audit_verified");
  const auto archive = workspace.path("archive.sp");

  run_spring({"-c", "--R1", asset_path("fixture_4.fastq"), "-o", archive});

  const auto text = run_spring_capture({"--preview", "--audit", archive});
  CHECK(text.status == 0);
  CHECK(text.output.find("Result: VERIFIED") != std::string::npos);

  const auto json = run_spring_capture({"-p", "-a", "--json", archive});
  CHECK(json.status == 0);
  CHECK(json.output.rfind("{\n", 0) == 0);
  CHECK(json.output.find("\"command\": \"audit\"") != std::string::npos);
  CHECK(json.output.find("\"status\": \"verified\"") != std::string::npos);
}

TEST_CASE("Smoke audit honors the thread count in each CLI mode") {
  const TestWorkspace workspace("audit_threads");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("restored.fastq");
  const auto compression = run_spring_capture({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      archive,
      "-a",
      "-t",
      "3",
      "-v",
      "debug",
  });
  REQUIRE(compression.status == 0);
  CHECK(compression.output.find("Audit decode thread limit: 3") !=
        std::string::npos);

  for (const auto *threads : {"1", "3"}) {
    const auto preview =
        run_spring_capture({"-p", "-a", archive, "-t", threads, "-v", "debug"});
    REQUIRE(preview.status == 0);
    CHECK(preview.output.find(std::string("Audit decode thread limit: ") +
                              threads) != std::string::npos);
    CHECK(preview.output.find("Result: VERIFIED") != std::string::npos);
  }
  const auto json_one =
      run_spring_capture({"-p", "-a", archive, "-t", "1", "--json"});
  const auto json_three =
      run_spring_capture({"-p", "-a", archive, "-t", "3", "--json"});
  REQUIRE(json_one.status == 0);
  REQUIRE(json_three.status == 0);
  CHECK(json_one.output == json_three.output);

  const auto decompression = run_spring_capture(
      {"-d", "-a", "-i", archive, "-o", output, "-t", "2", "-v", "debug"});
  REQUIRE(decompression.status == 0);
  CHECK(decompression.output.find("Audit decode thread limit: 2") !=
        std::string::npos);
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});

  const auto capped = run_spring_capture({
      "-d",
      "-a",
      "-i",
      archive,
      "-o",
      workspace.path("capped.fastq"),
      "-t",
      "3",
      "-m",
      "1",
      "-v",
      "debug",
  });
  REQUIRE(capped.status == 0);
  CHECK(capped.output.find("Audit decode thread limit: 1") !=
        std::string::npos);

  const auto grouped = run_spring_capture({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "--R2",
      asset_path("fixture_4.fastq"),
      "--R3",
      asset_path("fixture_4.fastq"),
      "-o",
      workspace.path("grouped.sp"),
      "-a",
      "-t",
      "2",
      "-v",
      "debug",
  });
  REQUIRE(grouped.status == 0);
  CHECK(grouped.output.find("Audit decode thread limit: 2") !=
        std::string::npos);
  CHECK(grouped.output.find("Audit finished: all grouped archive members "
                            "processed.") != std::string::npos);
}

TEST_CASE("Smoke audit skips archives without record digests") {
  const TestWorkspace workspace("audit_without_digests");
  const auto archive = test_support::mint_asset_path("legacy/se_fasta.spring");

  const auto text = run_spring_capture({"--preview", "--audit", archive});
  CHECK(text.status == 0);
  CHECK(text.output.find("Result: SKIPPED") != std::string::npos);
  CHECK(text.output.find("no stored digests") != std::string::npos);

  const auto json = run_spring_capture({"-p", "-a", "--json", archive});
  CHECK(json.status == 0);
  CHECK(json.output.find("\"status\": \"skipped\"") != std::string::npos);
  CHECK(json.output.find("\"reason\": \"no_stored_digests\"") !=
        std::string::npos);

  const auto restored = workspace.path("restored.fasta");
  const auto decompressed =
      run_spring_capture({"-d", "-a", "-i", archive, "-o", restored});
  CHECK(decompressed.status == 0);
  CHECK(decompressed.output.find("digest check skipped: no stored digests") !=
        std::string::npos);
  expect_text_match(
      {.actual = restored, .expected = asset_path("fixture_2.fasta")});
}

TEST_CASE("Smoke preview --audit reports failure on a corrupted archive") {
  const TestWorkspace workspace("preview_audit_corrupt");
  const auto archive = workspace.path("archive.sp");
  run_spring({"-c", "--R1", asset_path("fixture_4.fastq"), "-o", archive});

  {
    // Overwrite one byte inside the first member payload (cp.bin).
    std::string bytes;
    {
      std::ifstream in(archive, std::ios::binary);
      REQUIRE(in.is_open());
      bytes.assign(std::istreambuf_iterator<char>(in),
                   std::istreambuf_iterator<char>());
    }
    constexpr std::size_t kCpPayloadOffset = 512 + 8;
    REQUIRE(bytes.size() > kCpPayloadOffset);
    bytes.at(kCpPayloadOffset) = bytes.at(kCpPayloadOffset) == 'X' ? 'Y' : 'X';
    std::ofstream out(archive, std::ios::binary);
    REQUIRE(out.is_open());
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  }

  const auto text = run_spring_capture({"-p", "-a", archive});
  CHECK(text.status == 1);
  CHECK(text.output.find("FAILED") != std::string::npos);

  const auto json = run_spring_capture({"-p", "-a", "--json", archive});
  CHECK(json.status == 1);
  CHECK(json.output.find("\"status\": \"failed\"") != std::string::npos);
}

TEST_CASE("Smoke preview --json emits a single JSON document") {
  const TestWorkspace workspace("preview_json");
  const auto archive = workspace.path("archive.sp");
  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-n",
      "JSON_NOTE",
      "-o",
      archive,
  });

  const auto result = run_spring_capture({"-p", "--json", archive});
  CHECK(result.status == 0);
  CHECK(result.output.rfind("{\n", 0) == 0);
  CHECK(result.output.find("\"command\": \"preview\"") != std::string::npos);
  CHECK(result.output.find("\"schema_version\": 2") != std::string::npos);
  CHECK(result.output.find("\"assay\"") == std::string::npos);
  CHECK(result.output.find("\"SRR554369\"") != std::string::npos);
  CHECK(result.output.find("JSON_NOTE") != std::string::npos);
  CHECK(result.output.find("\"archive_format_version\": 3") !=
        std::string::npos);
}

TEST_CASE("Smoke omits SRR metadata when no valid accession exists") {
  const TestWorkspace workspace("sra_absent");
  const auto input = workspace.path("input.fastq");
  const auto archive = workspace.path("archive.sp");
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    out << "@read_SRR42.1\nACGTACGT\n+\nIIIIIIII\n"
           "@SRR123bad.1\nACGTACGT\n+\nIIIIIIII\n";
  }
  const auto compressed =
      run_spring_capture({"-c", "--R1", input, "-o", archive, "-t", "1"});
  REQUIRE(compressed.status == 0);
  CHECK(compressed.output.find("Detected SRA accession") == std::string::npos);
  const auto preview = run_spring_capture({"-p", archive});
  REQUIRE(preview.status == 0);
  CHECK(preview.output.find("Sequence Read Archive") == std::string::npos);
  const auto json = run_spring_capture({"-p", "--json", archive});
  REQUIRE(json.status == 0);
  CHECK(json.output.find("\"sra_accessions\"") == std::string::npos);
}

TEST_CASE("Smoke accession updates handle missing and stripped IDs") {
  const TestWorkspace workspace("update_sra_absent");
  const auto input = workspace.path("input.fastq");
  const auto archive = workspace.path("archive.sp");
  const auto unchanged = workspace.path("unchanged.sp");
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    out << "@read1\nACGTACGT\n+\nIIIIIIII\n";
  }
  run_spring({"-c", "--R1", input, "-o", archive, "-t", "1"});
  const auto scan = run_spring_capture(
      {"--update", "-an", "-i", archive, "-o", unchanged, "-t", "1"});
  REQUIRE(scan.status == 0);
  CHECK(scan.output.find("No new SRA accessions found") != std::string::npos);
  expect_files_identical(archive, unchanged);
  const auto current = run_spring_capture(
      {"--update", "--format", "-an", "-i", archive, "-t", "1"});
  CHECK(current.status != 0);
  CHECK(current.output.find("No other requested archive settings require "
                            "changes.") != std::string::npos);

  const auto stripped = workspace.path("stripped.sp");
  run_spring({"-c", "--R1", input, "-o", stripped, "--strip", "i", "-t", "1"});
  const auto missing_ids =
      run_spring_capture({"--update", "--accession-number", "-i", stripped});
  CHECK(missing_ids.status == 0);
  CHECK(missing_ids.output.find("read IDs were not preserved") !=
        std::string::npos);
  CHECK(run_spring_exit_code({"--preview", "-an", archive}) != 0);
  CHECK(run_spring_exit_code({"--compress", "-an", "--R1", input}) != 0);
}

TEST_CASE("Smoke SRR metadata survives stripped IDs and updates") {
  constexpr int kStartupSampleReads = 10000;
  const TestWorkspace workspace("sra_metadata");
  const auto input = workspace.path("input.fastq");
  const auto archive = workspace.path("archive.sp");
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    out << "@SRR390728.1 1/1\nACGTACGT\n+\nIIIIIIII\n";
    for (int i = 0; i < kStartupSampleReads; ++i) {
      out << "@read" << i << "\nACGTACGT\n+\nIIIIIIII\n";
    }
    out << "@SRR42.2 1/1\nACGTACGT\n+\nIIIIIIII\n"
           "@ERR046047.1 1/1\nACGTACGT\n+\nIIIIIIII\n"
           "@SRR123bad.3\nACGTACGT\n+\nIIIIIIII\n";
  }
  const auto compressed = run_spring_capture(
      {"-c", "--R1", input, "-o", archive, "-t", "1", "--strip", "i"});
  REQUIRE(compressed.status == 0);
  CHECK(compressed.output.find("Detected SRA accession: SRR390728") !=
        std::string::npos);
  CHECK(compressed.output.find("Detected SRA accession: SRR42") !=
        std::string::npos);
  const auto preview = run_spring_capture({"-p", archive});
  REQUIRE(preview.status == 0);
  CHECK(preview.output.find("SRR390728, SRR42") != std::string::npos);
  CHECK(preview.output.find("SRR123") == std::string::npos);
  const auto json = run_spring_capture({"-p", "--json", archive});
  REQUIRE(json.status == 0);
  CHECK(json.output.find("\"sra_accessions\"") != std::string::npos);
  CHECK(json.output.find("\"SRR390728\"") != std::string::npos);
  CHECK(json.output.find("\"SRR42\"") != std::string::npos);
  run_spring({"--update", "-i", archive, "--level", "3", "-t", "1"});
  const auto updated = run_spring_capture({"-p", archive});
  REQUIRE(updated.status == 0);
  CHECK(updated.output.find("ERR046047, SRR390728, SRR42") !=
        std::string::npos);
  const auto audit = run_spring_capture({"-p", "-a", archive, "-t", "1"});
  CHECK(audit.status == 0);
  CHECK(audit.output.find("VERIFIED") != std::string::npos);
}

TEST_CASE("Smoke grouped preview combines SRR metadata across lanes") {
  const TestWorkspace workspace("sra_grouped");
  const auto r1 = workspace.path("r1.fastq");
  const auto r2 = workspace.path("r2.fastq");
  const auto r3 = workspace.path("r3.fastq");
  const auto archive = workspace.path("grouped.sp");
  for (const auto &entry : std::vector<std::pair<std::string, std::string>>{
           {r1, "@SRR100.1 1/1"},
           {r2, "@SRR100.1 1/2"},
           {r3, "@SRR200.1 1/3"},
       }) {
    std::ofstream out(entry.first, std::ios::binary);
    REQUIRE(out.is_open());
    out << entry.second << "\nACGTACGT\n+\nIIIIIIII\n";
  }
  run_spring(
      {"-c", "--R1", r1, "--R2", r2, "--R3", r3, "-o", archive, "-t", "1"});
  const auto preview = run_spring_capture({"-p", archive});
  REQUIRE(preview.status == 0);
  CHECK(preview.output.find("SRR100, SRR200") != std::string::npos);
  const auto json = run_spring_capture({"-p", "--json", archive});
  REQUIRE(json.status == 0);
  CHECK(json.output.find("\"SRR100\"") != std::string::npos);
  CHECK(json.output.find("\"SRR200\"") != std::string::npos);
}

TEST_CASE("Smoke SRR metadata supports FASTA headers") {
  const TestWorkspace workspace("sra_fasta");
  const auto input = workspace.path("input.fasta");
  const auto archive = workspace.path("archive.sp");
  const auto restored = workspace.path("restored.fasta");
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    out << ">SRR700.12 description\nACGTACGT\n>other\nACGTACGT\n";
  }
  run_spring({"-c", "--R1", input, "-o", archive, "-t", "1"});
  const auto preview = run_spring_capture({"-p", archive});
  REQUIRE(preview.status == 0);
  CHECK(preview.output.find("Sequence Read Archive (SRA) Number: SRR700") !=
        std::string::npos);
  run_spring({"-d", "-i", archive, "-o", restored, "-t", "1"});
  expect_text_match({.actual = restored, .expected = input});
}

TEST_CASE("Smoke inspection modes report JSON errors and reject bad flags") {
  const TestWorkspace workspace("inspection_json_errors");
  const auto missing = workspace.path("missing.sp");
  const auto archive = workspace.path("archive.sp");
  run_spring({"-c", "--R1", asset_path("fixture_4.fastq"), "-o", archive});

  const auto error = run_spring_capture({"-p", "--json", missing});
  CHECK(error.status == 1);
  CHECK(error.output.find("\"schema_version\": 2") != std::string::npos);
  CHECK(error.output.find("\"status\": \"error\"") != std::string::npos);

  CHECK(run_spring_exit_code(
            {"-c", "--json", "--R1", asset_path("fixture_4.fastq")}) != 0);
  CHECK(run_spring_exit_code({"-T", archive}) != 0);
  CHECK(run_spring_exit_code({"--test", archive}) != 0);
  CHECK(run_spring_exit_code({"-p", "-d", archive}) != 0);
}

TEST_CASE("Smoke CLI rejects oversized and duplicate thread flags") {
  CHECK(run_spring_exit_code({"-c", "-t", "999999"}) != 0);
  CHECK(run_spring_exit_code({"-c", "-t", "2", "-t", "4", "--R1",
                              asset_path("fixture_4.fastq")}) != 0);
}

TEST_CASE("Smoke update rejects conflicting modes and invalid options") {
  const TestWorkspace workspace("upgrade_invalid_options");
  const auto archive = workspace.path("source.sp");
  const auto output = workspace.path("output.sp");
  run_spring(
      {"-c", "--R1", asset_path("fixture_4.fastq"), "-o", archive, "-t", "1"});
  CHECK(run_spring_exit_code(
            {"--update", "--preview", "-i", archive, "-o", output}) != 0);
  CHECK(run_spring_exit_code({"--update", "-i", archive}) != 0);
  CHECK(run_spring_exit_code({"--upgrade", "-i", archive, "-o", output}) != 0);
  CHECK(run_spring_exit_code(
            {"--update", "-i", archive, "-o", output, "-m", "-1"}) != 0);
  CHECK(run_spring_exit_code(
            {"--update", "-i", archive, "-o", output, "-t", "0"}) != 0);
  CHECK(run_spring_exit_code({"--preview", "--format", "-i", archive}) != 0);
  CHECK(run_spring_exit_code({"--preview", "-f", "-i", archive}) != 0);
  CHECK(run_spring_exit_code({"-d", "-u", "-i", archive}) != 0);
}

TEST_CASE("Smoke update changes notes and compression settings") {
  const TestWorkspace workspace("update_options");
  const auto archive = workspace.path("source.sp");
  const auto output = workspace.path("updated.sp");
  run_spring(
      {"-c", "--R1", asset_path("fixture_4.fastq"), "-o", archive, "-t", "1"});
  run_spring({"-u", "-i", archive, "--note", "new note", "--audit", "-t", "1"});
  const auto preview = run_spring_capture({"--preview", "-i", archive});
  CHECK(preview.status == 0);
  CHECK(preview.output.find("new note") != std::string::npos);
  run_spring({
      "--update",  "-i",        archive,
      "-o",        output,      "--level",
      "3",         "--strip",   "o",
      "--qmod",    "binary",    "20",
      "30",        "5",         "--compression-route",
      "disk",      "--tmp-dir", workspace.path("work"),
      "--threads", "1",         "--memory",
      "2",         "--verbose",
  });
}

TEST_CASE("Smoke update rejects redundant format and applies other changes") {
  const TestWorkspace workspace("update_current_format");
  const auto input = workspace.path("input.fastq");
  const auto source = workspace.path("source.sp");
  const auto backup = workspace.path("backup.sp");
  {
    std::ofstream out(input, std::ios::binary);
    REQUIRE(out.is_open());
    out << "@read1\nACGTACGT\n+\nIIIIIIII\n";
  }
  run_spring({"-c", "--R1", input, "-o", source, "-n", "original", "-t", "1"});
  std::filesystem::copy_file(source, backup);
  const auto format_only =
      run_spring_capture({"--update", "--format", "-i", source});
  CHECK(format_only.status != 0);
  CHECK(format_only.output.find("already in the latest appropriate format") !=
        std::string::npos);
  CHECK(format_only.output.find("No other requested archive settings") ==
        std::string::npos);
  for (const auto &args : std::vector<std::vector<std::string>>{
           {"--update", "--format", "-i", source, "--note", "original"},
           {"--update", "--format", "-i", source, "--qmod", "lossless"},
           {"--update", "--format", "-i", source, "--level", "6"},
       }) {
    const auto result = run_spring_capture(args);
    CHECK(result.status != 0);
    CHECK(result.output.find("already in the latest appropriate format") !=
          std::string::npos);
    CHECK(result.output.find("No other requested archive settings require "
                             "changes.") != std::string::npos);
    expect_files_identical(source, backup);
  }

  const auto unordered = workspace.path("unordered.sp");
  run_spring({"-c", "--R1", input, "-o", unordered, "--strip", "o", "-t", "1"});
  const auto unordered_backup = workspace.path("unordered-backup.sp");
  std::filesystem::copy_file(unordered, unordered_backup);
  const auto no_order_change = run_spring_capture(
      {"--update", "--format", "-i", unordered, "--strip", "o", "-t", "1"});
  CHECK(no_order_change.status != 0);
  CHECK(no_order_change.output.find("Archive is already in the latest "
                                    "appropriate format.\n"
                                    "No other requested archive settings "
                                    "require changes.") != std::string::npos);
  expect_files_identical(unordered, unordered_backup);

  const auto stripped = workspace.path("stripped.sp");
  const auto update = run_spring_capture({
      "--update",
      "--format",
      "-i",
      source,
      "-o",
      stripped,
      "--strip",
      "i",
      "-t",
      "1",
  });
  REQUIRE(update.status == 0);
  CHECK(update.output.find("its format will not be updated") !=
        std::string::npos);
  CHECK(update.output.find("Continuing with other requested updates") !=
        std::string::npos);
  CHECK(update.output.find("No other requested archive settings") ==
        std::string::npos);
  const auto preview = run_spring_capture({"-p", stripped});
  REQUIRE(preview.status == 0);
  CHECK(preview.output.find("Archive Format:    3") != std::string::npos);
  CHECK(preview.output.find("Preserve IDs:      No") != std::string::npos);
  expect_files_identical(source, backup);

  const auto unchanged = workspace.path("unchanged.sp");
  const auto redundant = run_spring_capture({
      "--update",
      "--format",
      "-i",
      stripped,
      "-o",
      unchanged,
      "--strip",
      "i",
      "-t",
      "1",
  });
  CHECK(redundant.status != 0);
  CHECK(redundant.output.find("already in the latest appropriate format") !=
        std::string::npos);
  CHECK_FALSE(std::filesystem::exists(unchanged));

  const auto noted = workspace.path("noted.sp");
  const auto note_update = run_spring_capture({
      "--update",
      "--format",
      "-i",
      source,
      "-o",
      noted,
      "--note",
      "new note",
      "-t",
      "1",
  });
  REQUIRE(note_update.status == 0);
  CHECK(note_update.output.find("its format will not be updated") !=
        std::string::npos);
  CHECK(note_update.output.find("Update published:") != std::string::npos);
  const auto note_preview = run_spring_capture({"-p", noted});
  CHECK(note_preview.output.find("new note") != std::string::npos);
}

TEST_CASE("Smoke format update preserves current format three and upgrades old "
          "archives") {
  const TestWorkspace workspace("update_format_versions");
  const auto fasta = workspace.path("input.fasta");
  const auto current = workspace.path("current.sp");
  const auto stripped = workspace.path("stripped.sp");
  {
    std::ofstream out(fasta, std::ios::binary);
    REQUIRE(out.is_open());
    out << ">read1\nACGTACGT\n";
  }
  run_spring({"-c", "--R1", fasta, "-o", current, "-t", "1"});
  const auto current_preview = run_spring_capture({"-p", current});
  REQUIRE(current_preview.output.find("Archive Format:    3") !=
          std::string::npos);
  const auto redundant =
      run_spring_capture({"--update", "--format", "-i", current, "-t", "1"});
  CHECK(redundant.status != 0);
  CHECK(redundant.output.find("already in the latest appropriate format") !=
        std::string::npos);
  const auto result = run_spring_capture({
      "--update",
      "--format",
      "-i",
      current,
      "-o",
      stripped,
      "--strip",
      "i",
      "-t",
      "1",
  });
  REQUIRE(result.status == 0);
  CHECK(result.output.find("its format will not be updated") !=
        std::string::npos);
  const auto updated_preview = run_spring_capture({"-p", stripped});
  CHECK(updated_preview.output.find("Archive Format:    3") !=
        std::string::npos);
  CHECK(updated_preview.output.find("Preserve IDs:      No") !=
        std::string::npos);

  const auto upgraded = workspace.path("upgraded.sp");
  const auto old = test_support::mint_asset_path("1.4.0/dna_se_fastq.sp");
  const auto upgrade =
      run_spring_capture({"-u", "-f", "-i", old, "-o", upgraded, "-t", "1"});
  REQUIRE(upgrade.status == 0);
  CHECK(upgrade.output.find("already in the latest appropriate format") ==
        std::string::npos);
  const auto upgraded_preview = run_spring_capture({"-p", upgraded});
  CHECK(upgraded_preview.output.find("Archive Version:   2.0.0") !=
        std::string::npos);
}

TEST_CASE("Smoke format update applies other changes to grouped archives") {
  const TestWorkspace workspace("update_format_grouped");
  const auto source = workspace.path("source.sp");
  const auto output = workspace.path("output.sp");
  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_11_R1.fastq.gz"),
      "--R2",
      asset_path("fixture_11_R2.fastq.gz"),
      "--I1",
      asset_path("fixture_11_I1.fastq.gz"),
      "-o",
      source,
      "-t",
      "1",
  });
  const auto result = run_spring_capture({
      "--update",
      "--format",
      "-i",
      source,
      "-o",
      output,
      "--strip",
      "i",
      "-t",
      "1",
  });
  REQUIRE(result.status == 0);
  CHECK(result.output.find("its format will not be updated") !=
        std::string::npos);
  const auto preview = run_spring_capture({"-p", output});
  REQUIRE(preview.status == 0);
  CHECK(preview.output.find("Preserve IDs:      No") != std::string::npos);
  const auto audit = run_spring_capture({"-p", "-a", output, "-t", "1"});
  CHECK(audit.status == 0);
  CHECK(audit.output.find("VERIFIED") != std::string::npos);
}

TEST_CASE("Smoke CLI limits assay detection to preview") {
  const TestWorkspace workspace("preview_only_assay");
  const auto archive = workspace.path("archive.sp");
  const auto output = workspace.path("restored.fastq");
  const std::string warning =
      "Warning: --assay is deprecated and has no effect during compression.";
  for (const auto *flag : {"--assay", "-y"}) {
    const auto target =
        std::string(flag) == "--assay" ? archive : workspace.path("short.sp");
    const auto compression = run_spring_capture({
        "-c",
        "--R1",
        asset_path("fixture_4.fastq"),
        "-o",
        target,
        "-t",
        "1",
        flag,
    });
    REQUIRE(compression.status == 0);
    CHECK(compression.output.find(warning) != std::string::npos);
  }
  const auto normal = run_spring_capture({
      "-c",
      "--R1",
      asset_path("fixture_4.fastq"),
      "-o",
      workspace.path("normal.sp"),
      "-t",
      "1",
  });
  REQUIRE(normal.status == 0);
  CHECK(normal.output.find(warning) == std::string::npos);
  expect_files_identical(archive, workspace.path("normal.sp"));
  expect_files_identical(workspace.path("short.sp"),
                         workspace.path("normal.sp"));
  const auto preview = run_spring_capture({"-p", "--assay", "--json", archive});
  REQUIRE(preview.status == 0);
  CHECK(preview.output.find("\"assay\"") != std::string::npos);
  CHECK(preview.output.find(warning) == std::string::npos);
  const auto decompression =
      run_spring_capture({"-d", "-i", archive, "-o", output, "--assay"});
  CHECK(decompression.status != 0);
  CHECK(decompression.output.find("--assay is not valid in decompress mode") !=
        std::string::npos);
  run_spring({"-d", "-i", archive, "-o", output, "-t", "1"});
  expect_text_match(
      {.actual = output, .expected = asset_path("fixture_4.fastq")});
  CHECK(run_spring_exit_code({"-c", "--R1", asset_path("fixture_4.fastq"),
                              "--cb-len", "16"}) != 0);
}

} // namespace

// --- from determinism_smoke_tests.cpp ---

namespace {

void compress_twice_expect_identical(
    const std::vector<std::string> &compress_args, const std::string &archive_a,
    const std::string &archive_b) {
  auto args_a = compress_args;
  args_a.insert(args_a.end(), {"-o", archive_a});
  auto args_b = compress_args;
  args_b.insert(args_b.end(), {"-o", archive_b});
  run_spring(args_a);
  run_spring(args_b);
  expect_files_identical(archive_a, archive_b);
}

TEST_CASE("Smoke single-thread compress is bit-identical (paired bisulfite)") {
  // fixture_10 exercises the short-read reorder/encode path.
  const TestWorkspace workspace("determinism_paired_t1");
  compress_twice_expect_identical(
      {
          "-c",
          "--R1",
          asset_path("fixture_10_R1.fastq.gz"),
          "--R2",
          asset_path("fixture_10_R2.fastq.gz"),
          "-t",
          "1",
      },
      workspace.path("a.sp"), workspace.path("b.sp"));
}

TEST_CASE("Smoke single-thread compress is bit-identical (single-end)") {
  const TestWorkspace workspace("determinism_single_t1");
  compress_twice_expect_identical(
      {"-c", "--R1", asset_path("fixture_4.fastq"), "-t", "1"},
      workspace.path("a.sp"), workspace.path("b.sp"));
}

TEST_CASE("Smoke long-read compress is bit-identical (single-thread)") {
  const TestWorkspace workspace("determinism_long_t1");
  compress_twice_expect_identical(
      {"-c", "--R1", asset_path("fixture_1.fastq"), "-t", "1"},
      workspace.path("a.sp"), workspace.path("b.sp"));
}

TEST_CASE("Smoke multi-thread round-trips like single-thread") {
  // Shared-dict -t > 1 is schedule-dependent (Spring v1 style), so MT archive
  // bytes need not match across runs or vs -t 1. Decompressed mates must match.
  const TestWorkspace workspace("determinism_mt_roundtrip_t1");
  const auto archive_t1 = workspace.path("t1.sp");
  const auto archive_mt = workspace.path("mt.sp");
  const auto out_t1 = workspace.path("t1_out");
  const auto out_mt = workspace.path("mt_out");
  const std::string threads = std::to_string(smoke_compress_threads());

  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_10_R1.fastq.gz"),
      "--R2",
      asset_path("fixture_10_R2.fastq.gz"),
      "-o",
      archive_t1,
      "-t",
      "1",
  });
  run_spring({
      "-c",
      "--R1",
      asset_path("fixture_10_R1.fastq.gz"),
      "--R2",
      asset_path("fixture_10_R2.fastq.gz"),
      "-o",
      archive_mt,
      "-t",
      threads,
  });

  run_spring({"-d", "-i", archive_t1, "-o", out_t1, "-uz"});
  run_spring({"-d", "-i", archive_mt, "-o", out_mt, "-uz"});
  expect_files_identical(workspace.path("t1_out.R1"),
                         workspace.path("mt_out.R1"));
  expect_files_identical(workspace.path("t1_out.R2"),
                         workspace.path("mt_out.R2"));
}

} // namespace
