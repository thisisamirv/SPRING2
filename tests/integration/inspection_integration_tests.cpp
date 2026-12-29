#include "archive/fs_utils.h"
#include "archive/inspection/archive_audit.h"
#include "archive/inspection/archive_preview.h"
#include "archive/inspection/sra_metadata.h"
#include "common/params.h"
#include "common/version.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "integration_test_support.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace fs = std::filesystem;
using integration_test_support::asset_path;
using integration_test_support::check_bytes_equal;
using integration_test_support::create_atac_like_fastq;
using integration_test_support::create_custom_fastq;
using integration_test_support::create_dummy_fastq;
using integration_test_support::memory_tar_sources;
using integration_test_support::q;
using integration_test_support::read_file_binary;
using integration_test_support::run_spring;
using integration_test_support::ScopedDirectoryCleanup;
using integration_test_support::spring_exe;
using integration_test_support::system_status;
using spring::compression_params;
using spring::ReadRecord;
using spring::SpringReader;
using spring::SpringReaderLane;

namespace {

TEST_CASE("Preview includes requested SRA metadata in text and JSON") {
  constexpr std::size_t kExperimentTitleField = 5;
  const auto archive = test_support::mint_asset_path("1.4.0/dna_se_fastq.sp");
  spring::sra_metadata metadata(2);
  metadata.at(0).at(0) = "SRR390728";
  metadata.at(0).at(kExperimentTitleField) = "A \"quoted\" title";
  metadata.at(1).at(0) = "SRR123";
  std::ostringstream json;
  spring::preview_json(archive, json, nullptr, &metadata);
  CHECK(json.str().find("\"sra_metadata\": [") != std::string::npos);
  CHECK(json.str().find("\"run_accession\": \"SRR390728\"") !=
        std::string::npos);
  CHECK(json.str().find("\"run_accession\": \"SRR123\"") != std::string::npos);
  CHECK(json.str().find("A \\\"quoted\\\" title") != std::string::npos);

  const std::ostringstream output;
  auto *original = std::cout.rdbuf(output.rdbuf());
  try {
    spring::preview(archive, nullptr, &metadata);
  } catch (...) {
    std::cout.rdbuf(original);
    throw;
  }
  std::cout.rdbuf(original);
  CHECK(output.str().find("--------------------------------\nRun Accession:  "
                          "      SRR390728\n") != std::string::npos);
  CHECK(output.str().find("Experiment Title:     A \"quoted\" title\n") !=
        std::string::npos);
  CHECK(output.str().find("Species:\n") != std::string::npos);

  std::ostringstream ordinary;
  spring::preview_json(archive, ordinary);
  CHECK(ordinary.str().find("\"sra_metadata\"") == std::string::npos);
}

TEST_CASE("Metadata fetching requires preview and a recorded accession") {
  const fs::path dir = "preview_fetch_metadata_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string log = (dir / "error.txt").string();
  const auto archive = test_support::mint_asset_path("1.4.0/dna_se_fastq.sp");
  for (const std::string flag : {"--fetch-metadata", "-fm"}) {
    CHECK(system_status(spring_exe() + " --preview " + flag + " " + q(archive) +
                        " > " + q(log) + " 2>&1") != 0);
    CHECK(read_file_binary(log).find("requires an SRA number") !=
          std::string::npos);
    CHECK(system_status(spring_exe() + " --decompress " + flag + " -i " +
                        q(archive) + " > " + q(log) + " 2>&1") != 0);
    CHECK(read_file_binary(log).find("requires preview mode") !=
          std::string::npos);
    CHECK(system_status(spring_exe() + " --preview --audit " + flag + " " +
                        q(archive) + " > " + q(log) + " 2>&1") != 0);
    CHECK(read_file_binary(log).find("without --audit") != std::string::npos);
  }
}

TEST_CASE("Assay-like reads use generic compression without transforms") {
  const fs::path dir = "generic_assay_reads_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "reads.sp").string();
  const std::string output = (dir / "restored.fastq").string();
  {
    std::ofstream file(input, std::ios::binary);
    REQUIRE(file.is_open());
    const std::array<std::string, 3> sequences{
        "CGTCGTACGTACGTACGTACGTACGAAAAAAAAAAAAAAAAAAAAAAAAAAAA",
        "ACGTACGTACGTACGTACGTACGTACGTCTGTCTCTTATACACATCT",
        "TTTATTGTTTTGTTATTGTTTTGTTATTGTTTTGTTATTGTTTTGTT",
    };
    constexpr int kRecordCount = 300;
    for (int i = 0; i < kRecordCount; ++i) {
      const auto &sequence =
          sequences.at(static_cast<size_t>(i) % sequences.size());
      file << "@read" << i << '\n'
           << sequence << "\n+\n"
           << std::string(sequence.size(), 'I') << '\n';
    }
    REQUIRE(file.good());
  }
  for (const std::string route : {"memory", "disk"}) {
    run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
               " -t 1 --compression-route " + route);
    const auto members = spring::read_all_files_from_tar_memory(archive);
    spring::compression_params cp{};
    std::istringstream input_params(members.at("cp.bin"), std::ios::binary);
    spring::read_compression_params(input_params, cp);
    CHECK(cp.read_info.compressor_version == spring::VERSION);
    CHECK(cp.read_info.assay.empty());
    CHECK(cp.read_info.assay_confidence.empty());
    CHECK_FALSE(cp.encoding.poly_at_stripped);
    CHECK_FALSE(cp.encoding.atac_adapter_stripped);
    CHECK_FALSE(cp.encoding.cb_prefix_stripped);
    CHECK_FALSE(cp.encoding.bisulfite_ternary);
    CHECK_FALSE(cp.encoding.index_id_suffix_reconstructed);
    for (const auto &[name, unused] : members) {
      static_cast<void>(unused);
      CHECK(name.find("rna_") == std::string::npos);
      CHECK(name.find("atac_adapter_") == std::string::npos);
      CHECK(name.find("cb_prefix.") == std::string::npos);
      CHECK(name.find("tail_sparse_") == std::string::npos);
    }
    run_spring(spring_exe() + " -d -uz -i " + q(archive) + " -o " + q(output) +
               " -t 1");
    check_bytes_equal(read_file_binary(output), read_file_binary(input),
                      "generic assay-like input round-trip");
  }
}

TEST_CASE("Assay inspection uses recorded metadata without decoding") {
  const fs::path dir = "recorded_assay_preview_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const auto original = spring::read_all_files_from_tar_memory(
      test_support::mint_asset_path("1.4.0/bisulfite_pe_fastq.sp"));
  const std::string archive = (dir / "metadata-only.sp").string();
  spring::create_tar_archive_from_sources(
      archive, memory_tar_sources({{"cp.bin", original.at("cp.bin")}}));
  const auto result = spring::inspect_archive_assay(archive, 1);
  CHECK(result.type == "bisulfite");
  CHECK(result.recorded);
}

TEST_CASE(
    "Preview reports archive format for historical and grouped archives") {
  const fs::path dir = "preview_archive_format_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string log = (dir / "preview.txt").string();
  const auto check_format = [&](const std::string &archive,
                                const std::string &format) {
    REQUIRE(system_status(spring_exe() + " --preview " + q(archive) + " > " +
                          q(log)) == 0);
    std::string output = read_file_binary(log);
    std::erase(output, '\r');
    CHECK(output.find("Archive Format:    " + format + "\n") !=
          std::string::npos);
  };
  const auto v1 = test_support::mint_asset_path("1.0.0/dna_se_fastq.sp");
  check_format(v1, "1");
  check_format(test_support::mint_asset_path("1.4.0/dna_se_fastq.sp"), "2");
  check_format(test_support::mint_asset_path("1.4.0/sc_atac.sp"), "2");
  check_format(test_support::mint_asset_path("legacy/se_fastq.spring"),
               "legacy");

  const auto members = spring::read_all_files_from_tar_memory(v1);
  const std::string &versioned_params = members.at("cp.bin");
  constexpr std::size_t kMetadataHeaderBytes = 2 * sizeof(std::uint32_t);
  REQUIRE(versioned_params.size() > kMetadataHeaderBytes);
  const std::string headerless = (dir / "headerless.sp").string();
  spring::create_tar_archive_from_sources(
      headerless,
      memory_tar_sources(
          {{"cp.bin", versioned_params.substr(kMetadataHeaderBytes)}}));
  check_format(headerless, "0");
}

TEST_CASE("Assay preview detects a sample and can run a full audit") {
  constexpr int kLaneRecords = 300;
  const fs::path dir = "detected_assay_preview_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "reads.sp").string();
  const std::string log = (dir / "audit.json").string();
  const auto inspect = [&](const std::string &options,
                           const std::string &path) {
    REQUIRE(system_status(spring_exe() + " --preview " + options + " " +
                          q(path) + " -t 1 > " + q(log)) == 0);
    return read_file_binary(log);
  };
  create_atac_like_fastq(input, kLaneRecords);
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
             " -t 1");
  const auto result = spring::inspect_archive_assay(archive, 1);
  CHECK(result.type == "atac");
  CHECK_FALSE(result.recorded);
  CHECK_FALSE(result.confidence.empty());
  CHECK(inspect("", archive).find("Assay Type:") == std::string::npos);
  CHECK(inspect("--json", archive).find("\"assay\"") == std::string::npos);
  CHECK(inspect("--assay", archive).find("Assay Type:        atac (detected") !=
        std::string::npos);
  CHECK(inspect("--assay --json", archive).find("\"source\": \"detected\"") !=
        std::string::npos);
  CHECK(inspect("--audit --json", archive).find("\"assay\"") ==
        std::string::npos);
  auto modern_members = spring::read_all_files_from_tar_memory(archive);
  spring::compression_params modern_params{};
  std::istringstream modern_input(modern_members.at("cp.bin"),
                                  std::ios::binary);
  spring::read_compression_params(modern_input, modern_params);
  modern_params.read_info.assay = "dna";
  modern_params.read_info.assay_confidence = "high";
  std::ostringstream modern_output(std::ios::binary);
  spring::write_compression_params(modern_output, modern_params);
  modern_members.at("cp.bin") = modern_output.str();
  modern_members.erase("integrity.meta");
  const std::string modern_archive = (dir / "modern-metadata.sp").string();
  spring::create_tar_archive_from_sources(modern_archive,
                                          memory_tar_sources(modern_members));
  const auto modern = spring::inspect_archive_assay(modern_archive, 1);
  CHECK(modern.type == "atac");
  CHECK_FALSE(modern.recorded);
  REQUIRE(system_status(spring_exe() + " --preview --audit --assay --json " +
                        q(archive) + " -t 1 > " + q(log)) == 0);
  const std::string output = read_file_binary(log);
  CHECK(output.find("\"command\": \"audit\"") != std::string::npos);
  CHECK(output.find("\"status\": \"verified\"") != std::string::npos);
  CHECK(output.find("\"type\": \"atac\"") != std::string::npos);
  CHECK(output.find("\"source\": \"detected\"") != std::string::npos);

  const std::string read2 = (dir / "read2.fastq").string();
  const std::string read3 = (dir / "read3.fastq").string();
  const std::string index = (dir / "index.fastq").string();
  create_atac_like_fastq(read2, kLaneRecords);
  create_atac_like_fastq(read3, kLaneRecords);
  create_dummy_fastq(index, kLaneRecords);
  run_spring(spring_exe() + " -c --R1 " + q(input) + " --R2 " + q(read2) +
             " --R3 " + q(read3) + " --I1 " + q(index) + " -o " + q(archive) +
             " -t 1");
  const auto grouped = spring::inspect_archive_assay(archive, 1);
  CHECK(grouped.type == "sc-atac");
  CHECK_FALSE(grouped.recorded);
  CHECK(inspect("", archive).find("Assay Type:") == std::string::npos);
  CHECK(inspect("--json", archive).find("\"assay\"") == std::string::npos);
  CHECK(inspect("--assay", archive)
            .find("Assay Type:        sc-atac (detected") != std::string::npos);

  for (const std::string fixture : {"bisulfite_pe_fastq.sp", "sc_atac.sp"}) {
    const auto historical = test_support::mint_asset_path("1.4.0/" + fixture);
    const std::string expected =
        fixture == "sc_atac.sp" ? "sc-atac" : "bisulfite";
    CHECK(inspect("", historical).find("Assay Type:") == std::string::npos);
    CHECK(inspect("--json", historical).find("\"assay\"") == std::string::npos);
    CHECK(inspect("--assay", historical)
              .find("Assay Type:        " + expected + " (recorded") !=
          std::string::npos);
    const std::string json = inspect("--assay --json", historical);
    CHECK(json.find("\"type\": \"" + expected + "\"") != std::string::npos);
    CHECK(json.find("\"source\": \"recorded\"") != std::string::npos);
  }
}

TEST_CASE("First-block reader stops after one encoded block") {
  const fs::path dir = "first_block_reader_tmp";
  fs::create_directories(dir);
  const ScopedDirectoryCleanup cleanup(dir);
  const std::string input = (dir / "reads.fastq").string();
  const std::string archive = (dir / "reads.sp").string();
  for (const auto &[read_length, records, expected] : std::array{
           std::array{
               36,
               spring::NUM_READS_PER_BLOCK + 1,
               spring::NUM_READS_PER_BLOCK,
           },
           std::array{
               600,
               spring::NUM_READS_PER_BLOCK_LONG + 1,
               spring::NUM_READS_PER_BLOCK_LONG,
           },
       }) {
    create_custom_fastq(input, records, false, false, read_length);
    run_spring(spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) +
               " -t 2");
    SpringReader reader(archive, spring::SpringReaderLane::Reads, 1,
                        spring::SpringReaderScope::FirstBlock);
    spring::ReadRecord record;
    int count = 0;
    bool lengths_match = true;
    while (reader.next(record)) {
      lengths_match &=
          record.sequence.size() == static_cast<size_t>(read_length);
      ++count;
    }
    CHECK(count == expected);
    CHECK(lengths_match);
    CHECK_THROWS_AS(static_cast<void>(reader.verify_digests()),
                    std::runtime_error);
  }
}

} // namespace
