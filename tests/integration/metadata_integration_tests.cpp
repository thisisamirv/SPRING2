#include "archive/archive_integrity.h"
#include "archive/fs_utils.h"
#include "archive/inspection/archive_preview.h"
#include "common/params.h"
#include "common/stream_modes.h"
#include "decompression/archive_record_reconstruction.h"
#include "integration_test_support.h"
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using integration_test_support::check_bytes_equal;
using integration_test_support::create_custom_paired_fastqs;
using integration_test_support::create_delayed_crlf_fastq;
using integration_test_support::create_dummy_fastq;
using integration_test_support::create_gzip_copy;
using integration_test_support::create_late_long_fastq;
using integration_test_support::q;
using integration_test_support::read_file_binary;
using integration_test_support::read_gzip_file_binary;
using integration_test_support::run_spring;
using integration_test_support::ScopedCoutCapture;
using integration_test_support::spring_exe;
using integration_test_support::system_status;
using spring::archive_integrity_manifest;
using spring::build_integrity_manifest_from_memory;
using spring::compression_params;
using spring::kIntegrityManifestName;
using spring::read_compression_params;
using spring::read_files_from_tar_memory;
using spring::serialize_integrity_manifest;
using spring::write_compression_params;

namespace {

TEST_CASE("Multi-thread compression compatibility") {
  const std::string test_dir = "thread_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  constexpr int kThreadCompatRecords = 1000;
  create_dummy_fastq(input_fastq, kThreadCompatRecords);

  for (const int compress_threads : {1, 4, 8}) {
    const std::string archive_sp =
        test_dir + "/test_t" + std::to_string(compress_threads) + ".sp";
    const std::string output_fastq =
        test_dir + "/output_t" + std::to_string(compress_threads) + ".fastq";

    const std::string compress_cmd = spring_exe() + " -c --R1 " +
                                     q(input_fastq) + " -o " + q(archive_sp) +
                                     " -t " + std::to_string(compress_threads);
    run_spring(compress_cmd);

    const std::string decompress_cmd = spring_exe() + " -d -i " +
                                       q(archive_sp) + " -o " +
                                       q(output_fastq) + " -t 1";
    run_spring(decompress_cmd);
  }

  fs::remove_all(test_dir);
}

TEST_CASE("Paired FASTQ preserves per-stream plus lines and line endings") {
  const std::string test_dir = "paired_fastq_metadata_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/paired_metadata.sp";
  const std::string out_r1 = test_dir + "/roundtrip_R1.fastq";
  const std::string out_r2 = test_dir + "/roundtrip_R2.fastq";

  constexpr int kPairedMetadataRecords = 1500;
  create_custom_paired_fastqs({
      .r1_path = r1_fastq,
      .r2_path = r2_fastq,
      .num_records = kPairedMetadataRecords,
      .r1_quality_header_has_id = false,
      .r2_quality_header_has_id = true,
      .r1_use_crlf = false,
      .r2_use_crlf = true,
  });

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(r1_fastq) +
                                   " --R2 " + q(r2_fastq) + " -o " +
                                   q(archive_path) + " -t 1";
  const std::string decompress_cmd = spring_exe() + " -d -i " +
                                     q(archive_path) + " -o " + out_r1 + " " +
                                     out_r2 + " -t 1";

  run_spring(compress_cmd);
  run_spring(decompress_cmd);

  check_bytes_equal(read_file_binary(out_r1), read_file_binary(r1_fastq),
                    "R1 round-trip");
  check_bytes_equal(read_file_binary(out_r2), read_file_binary(r2_fastq),
                    "R2 round-trip");

  fs::remove_all(test_dir);
}

TEST_CASE("Late overlength read escalates sampled short input into long mode") {
  const std::string test_dir = "late_long_retry_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/late_long.sp";
  const std::string output_fastq = test_dir + "/restored.fastq";

  constexpr int kLateShortRecords = 10000;
  constexpr int kLateTotalRecords = 10032;
  constexpr int kLateShortLength = 80;
  constexpr int kLateLongLength = 700;
  create_late_long_fastq({
      .path = input_fastq,
      .short_records = kLateShortRecords,
      .total_records = kLateTotalRecords,
      .short_len = kLateShortLength,
      .long_len = kLateLongLength,
  });

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(input_fastq) +
                                   " -o " + q(archive_path) + " -t 1";
  const std::string decompress_cmd = spring_exe() + " -d -i " +
                                     q(archive_path) + " -o " +
                                     q(output_fastq) + " -t 1";

  run_spring(compress_cmd);
  run_spring(decompress_cmd);
  check_bytes_equal(read_file_binary(output_fastq),
                    read_file_binary(input_fastq), "long-mode round-trip");

  auto contents = read_files_from_tar_memory(archive_path, {"cp.bin"});
  REQUIRE(contents.contains("cp.bin"));
  compression_params cp{};
  std::istringstream cp_input(contents["cp.bin"], std::ios::binary);
  read_compression_params(cp_input, cp);
  REQUIRE(cp_input.good());
  CHECK(cp.encoding.long_flag);
  CHECK(cp.read_info.max_readlen == kLateLongLength);

  fs::remove_all(test_dir);
}

TEST_CASE("Late CRLF is restored without changing the sampled default") {
  const std::string test_dir = "late_crlf_retry_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/late_crlf.sp";
  const std::string output_fastq = test_dir + "/restored.fastq";

  constexpr int kLateCrlfRecords = 10040;
  constexpr int kLateCrlfLfRecords = 10000;
  create_delayed_crlf_fastq({
      .path = input_fastq,
      .total_records = kLateCrlfRecords,
      .lf_records = kLateCrlfLfRecords,
  });

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(input_fastq) +
                                   " -o " + q(archive_path) + " -t 1";
  run_spring(compress_cmd);
  run_spring(spring_exe() + " -d -i " + q(archive_path) + " -o " +
             q(output_fastq) + " -t 1");

  auto contents = read_files_from_tar_memory(archive_path, {"cp.bin"});
  REQUIRE(contents.contains("cp.bin"));
  compression_params cp{};
  std::istringstream cp_input(contents["cp.bin"], std::ios::binary);
  read_compression_params(cp_input, cp);
  REQUIRE(cp_input.good());
  CHECK_FALSE(cp.encoding.use_crlf_by_stream[0]);
  CHECK(cp.encoding.has_text_format);
  check_bytes_equal(read_file_binary(output_fastq),
                    read_file_binary(input_fastq), "late CRLF round-trip");

  fs::remove_all(test_dir);
}

TEST_CASE("Irregular text formatting is restored byte for byte") {
  const std::string test_dir = "irregular_format_test_tmp";
  fs::create_directories(test_dir);

  // R1: mostly LF with bare '+'; R2: mostly CRLF with '+ID'. Both carry
  // exceptions, and each ends differently.
  const auto irregular_fastq = [](const bool crlf_majority) -> std::string {
    std::string text;
    int line = 0;
    constexpr int record_count = 200;
    constexpr int read_length = 60;
    constexpr int kBarePlusPeriod = 9;
    constexpr int kBarePlusPhase = 4;
    constexpr int kCommentPeriod = 17;
    constexpr int kCommentPhase = 5;
    constexpr int kRecordBaseMultiplier = 7;
    constexpr int kPositionBaseMultiplier = 3;
    constexpr int kPositionBaseDivisor = 5;
    constexpr int kNewlineExceptionPeriod = 11;
    constexpr std::string_view kBases = "ACGT";
    for (int record = 0; record < record_count; ++record) {
      const std::string name = "pair" + std::to_string(record);
      std::string plus = crlf_majority ? "+" + name : "+";
      if (record % kBarePlusPeriod == kBarePlusPhase) {
        plus = crlf_majority ? "+" : "+" + name;
      } else if (record % kCommentPeriod == kCommentPhase) {
        plus = "+comment " + std::to_string(record);
      }
      std::string sequence;
      for (int base = 0; base < read_length; ++base) {
        const auto base_index = static_cast<std::size_t>(
            ((record * kRecordBaseMultiplier) +
             (base * kPositionBaseMultiplier) + (base / kPositionBaseDivisor)) %
            static_cast<int>(kBases.size()));
        sequence.push_back(kBases.at(base_index));
      }
      for (const std::string &content :
           {"@" + name, sequence, plus, std::string(read_length, 'I')}) {
        const bool minority = ++line % kNewlineExceptionPeriod == 0;
        text += content + (crlf_majority != minority ? "\r\n" : "\n");
      }
    }
    return text;
  };
  const std::string r1 = test_dir + "/r1.fastq";
  const std::string r2 = test_dir + "/r2.fastq";
  std::string r1_text = irregular_fastq(false);
  r1_text.pop_back(); // missing final newline
  const std::string r2_text = irregular_fastq(true) + "\r\n"; // blank line
  std::ofstream(r1, std::ios::binary) << r1_text;
  std::ofstream(r2, std::ios::binary) << r2_text;

  const std::string archive = test_dir + "/irregular.sp";
  run_spring(spring_exe() + " -c --R1 " + q(r1) + " --R2 " + q(r2) + " -o " +
             q(archive) + " -t 2 -a");
  const auto members = spring::read_all_files_from_tar_memory(archive);
  spring::compression_params cp{};
  std::istringstream cp_input(members.at("cp.bin"), std::ios::binary);
  spring::read_compression_params(cp_input, cp);
  CHECK(cp.read_info.archive_format_version ==
        spring::ARCHIVE_FORMAT_VERSION_V3);
  std::ostringstream preview_output;
  {
    const ScopedCoutCapture capture(preview_output);
    spring::preview(archive);
  }
  CHECK(preview_output.str().find("Archive Format:    3\n") !=
        std::string::npos);
  CHECK(cp.read_info.assay.empty());
  CHECK(cp.read_info.assay_confidence.empty());
  CHECK_FALSE(cp.encoding.poly_at_stripped);
  CHECK_FALSE(cp.encoding.atac_adapter_stripped);
  CHECK_FALSE(cp.encoding.cb_prefix_stripped);
  CHECK_FALSE(cp.encoding.bisulfite_ternary);
  CHECK_FALSE(cp.encoding.index_id_suffix_reconstructed);
  for (const auto &[name, contents] : members) {
    static_cast<void>(contents);
    CHECK_FALSE(name.starts_with("rna_"));
    CHECK_FALSE(name.starts_with("tail_"));
    CHECK_FALSE(name.starts_with("cb_prefix."));
    CHECK_FALSE(name.starts_with("atac_adapter_"));
    CHECK(name.find(".rna") == std::string::npos);
  }
  const std::string out_r1 = test_dir + "/out_r1.fastq";
  const std::string out_r2 = test_dir + "/out_r2.fastq";
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + out_r1 + " " +
             out_r2);
  check_bytes_equal(read_file_binary(out_r1), r1_text, "R1 round-trip");
  check_bytes_equal(read_file_binary(out_r2), r2_text, "R2 round-trip");

  fs::remove_all(test_dir);
}

TEST_CASE("Stripping IDs keeps wrapped FASTA line structure") {
  const std::string test_dir = "stripped_fasta_layout_test_tmp";
  fs::create_directories(test_dir);

  std::string input_text;
  std::string expected_text;
  constexpr int kRecordCount = 20;
  for (int record = 0; record < kRecordCount; ++record) {
    const std::string body = "ACGTACGTAC\r\nGGTTAACC\nTTGG\n";
    input_text += ">r" + std::to_string(record) + "\n" + body;
    expected_text += body;
  }
  const std::string input = test_dir + "/input.fasta";
  const std::string archive = test_dir + "/stripped.sp";
  const std::string output = test_dir + "/output.fasta";
  std::ofstream(input, std::ios::binary) << input_text;
  run_spring(spring_exe() + " -c --R1 " + q(input) + " -s i -o " + q(archive));
  run_spring(spring_exe() + " -d -i " + q(archive) + " -o " + q(output));

  std::istringstream restored(read_file_binary(output));
  std::string sequence_lines;
  for (std::string line; std::getline(restored, line);) {
    // Stripped IDs are replaced by generated '@' headers.
    if (line.empty() || (line.front() != '>' && line.front() != '@')) {
      sequence_lines += line + "\n";
    }
  }
  CHECK(sequence_lines == expected_text);

  fs::remove_all(test_dir);
}

void rewrite_integrity_manifest(const std::string &extract_dir) {
  std::unordered_map<std::string, std::string> members;
  for (const auto &entry : fs::directory_iterator(extract_dir)) {
    if (!entry.is_regular_file()) {
      continue;
    }
    const std::string name = entry.path().filename().string();
    if (name == kIntegrityManifestName || name == "_repack_tmp.tar") {
      continue;
    }
    members.emplace(name, read_file_binary(entry.path().string()));
  }
  const archive_integrity_manifest manifest =
      build_integrity_manifest_from_memory(members);
  std::ofstream meta_output(extract_dir + "/" + kIntegrityManifestName,
                            spring::binary_open_mode());
  REQUIRE(meta_output.is_open());
  meta_output << serialize_integrity_manifest(manifest);
  REQUIRE(meta_output.good());
}

TEST_CASE("Paired gzip outputs preserve per-stream compression profile") {
  const std::string test_dir = "paired_gzip_profile_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/paired_gzip_profile.sp";
  const std::string extract_dir = test_dir + "/archive_extract";
  const std::string baseline_r1 = test_dir + "/baseline_R1.fastq.gz";
  const std::string baseline_r2 = test_dir + "/baseline_R2.fastq.gz";
  const std::string out_r1 = test_dir + "/roundtrip_R1.fastq.gz";
  const std::string out_r2 = test_dir + "/roundtrip_R2.fastq.gz";

  constexpr int kGzipProfileRecords = 600;
  constexpr int kHighestGzipLevel = 9;
  create_dummy_fastq(r1_fastq, kGzipProfileRecords);
  create_dummy_fastq(r2_fastq, kGzipProfileRecords);
  create_gzip_copy(
      {.input_path = r1_fastq, .output_path = baseline_r1, .level = 1});
  create_gzip_copy({
      .input_path = r2_fastq,
      .output_path = baseline_r2,
      .level = kHighestGzipLevel,
  });

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(r1_fastq) +
                                   " --R2 " + q(r2_fastq) + " -o " +
                                   q(archive_path) + " -t 1";
  const std::string decompress_cmd = spring_exe() + " -d -i " +
                                     q(archive_path) + " -o " + out_r1 + " " +
                                     out_r2 + " -t 1";

  run_spring(compress_cmd);

  fs::create_directories(extract_dir);
  REQUIRE(system_status("tar -xf " + q(archive_path) + " -C " +
                        q(extract_dir)) == 0);

  compression_params cp{};
  {
    std::ifstream cp_input(extract_dir + "/cp.bin", std::ios::binary);
    REQUIRE(cp_input.is_open());
    read_compression_params(cp_input, cp);
  }
  cp.gzip.streams[0].xfl = 4;
  cp.gzip.streams[1].xfl = 2;
  {
    std::ofstream cp_output(extract_dir + "/cp.bin",
                            spring::binary_open_mode());
    REQUIRE(cp_output.is_open());
    write_compression_params(cp_output, cp);
  }

  // Mutating cp.bin invalidates the stored member digest; rebuild
  // integrity.meta so decompress still passes container SHA-256 checks.
  rewrite_integrity_manifest(extract_dir);

  fs::remove(fs::path(extract_dir) / "_repack_tmp.tar");
  REQUIRE(system_status(
              "cd " + q(extract_dir) +
              " && tar -cf _repack_tmp.tar --exclude _repack_tmp.tar *") == 0);
  fs::rename(fs::path(extract_dir) / "_repack_tmp.tar", archive_path);

  run_spring(decompress_cmd);

  CHECK(fs::file_size(baseline_r2) < fs::file_size(baseline_r1));
  CHECK(fs::file_size(out_r2) < fs::file_size(out_r1));

  const std::string restored_r1 = read_gzip_file_binary(out_r1);
  const std::string restored_r2 = read_gzip_file_binary(out_r2);
  CHECK(restored_r1 == read_file_binary(r1_fastq));
  CHECK(restored_r2 == read_file_binary(r2_fastq));

  fs::remove_all(test_dir);
}

} // namespace
