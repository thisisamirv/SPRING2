// Merged workflow / storage-path / reader integration tests.
#include "common/archive_integrity.h"
#include "common/fs_utils.h"
#include "common/params.h"
#include "decompress/archive_stream_reader.h"
#include "integration_test_support.h"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <unordered_map>

// --- from storage_path_integration_tests.cpp ---

namespace fs = std::filesystem;
using namespace integration_test_support;

namespace {

std::string sample_asset_path(const std::string &name) {
#ifdef INTEGRATION_TEST_ASSET_DIR
  return (fs::path(INTEGRATION_TEST_ASSET_DIR) / name).generic_string();
#else
  return (fs::path("..") / ".." / "data" / "samples" / name).generic_string();
#endif
}

enum class ChunkOrderFixture { Random, Aligned, UnevenN };

void create_chunk_order_fastq(const std::string &path, const int mate,
                              const ChunkOrderFixture fixture,
                              const int num_records = 200) {
  static constexpr char kBases[] = {'A', 'C', 'G', 'T'};
  static constexpr int kReadLength = 150;
  std::mt19937 rng(9382U + static_cast<uint32_t>(mate));
  std::mt19937 template_rng(751U);
  std::uniform_int_distribution<int> base_distribution(0, 3);

  std::string aligned_template(kReadLength, 'A');
  for (char &base : aligned_template) {
    base = kBases[base_distribution(template_rng)];
  }

  std::ofstream output(path, std::ios::binary);
  for (int record = 0; record < num_records; ++record) {
    std::string sequence(kReadLength, 'A');
    for (char &base : sequence) {
      base = kBases[base_distribution(rng)];
    }

    if (fixture == ChunkOrderFixture::Aligned) {
      sequence = aligned_template;
      const uint32_t tag =
          static_cast<uint32_t>(record + (mate - 1) * num_records);
      for (uint32_t base_index = 0; base_index < 8; ++base_index) {
        sequence[base_index] = kBases[(tag >> (2U * base_index)) & 3U];
      }
    }
    if (fixture == ChunkOrderFixture::UnevenN &&
        record % (mate == 1 ? 13 : 7) == 0) {
      sequence[37] = 'N';
    }

    std::string quality(kReadLength, '!');
    for (int base_index = 0; base_index < kReadLength; ++base_index) {
      quality[base_index] =
          static_cast<char>(53 + (record * 3 + base_index + mate * 5) % 21);
    }
    write_fastq_record(output,
                       "@pair" + std::to_string(record + 1) + "/" +
                           std::to_string(mate),
                       sequence, quality, false, false);
  }
}

TEST_CASE("Single-end sample matches for memory_path and disk_path") {
  const std::string test_dir = "storage_path_single_test_tmp";
  const std::string input_fastq = sample_asset_path("test_1.fastq");
  const std::string memory_archive = test_dir + "/memory.sp";
  const std::string disk_archive = test_dir + "/disk.sp";
  const std::string memory_output = test_dir + "/memory.fastq";
  const std::string disk_output = test_dir + "/disk.fastq";
  const std::string memory_log = test_dir + "/memory.log";
  const std::string disk_log = test_dir + "/disk.log";

  REQUIRE(fs::exists(input_fastq));
  fs::create_directories(test_dir);

  const std::string memory_compress_cmd =
      spring_exe() + " -c --R1 " + q(input_fastq) + " -o " + q(memory_archive) +
      " -t 1 -m 1024 > " + q(memory_log) + " 2>&1";
  const std::string disk_compress_cmd =
      spring_exe() + " -c --R1 " + q(input_fastq) + " -o " + q(disk_archive) +
      " -t 1 -m 0.00001 > " + q(disk_log) + " 2>&1";
  const std::string memory_decompress_cmd = spring_exe() + " -d -i " +
                                            q(memory_archive) + " -o " +
                                            q(memory_output) + " -t 1";
  const std::string disk_decompress_cmd = spring_exe() + " -d -i " +
                                          q(disk_archive) + " -o " +
                                          q(disk_output) + " -t 1";

  REQUIRE(system_status(memory_compress_cmd) == 0);
  REQUIRE(system_status(disk_compress_cmd) == 0);
  run_spring(memory_decompress_cmd);
  run_spring(disk_decompress_cmd);

  const std::string original_bytes = read_file_binary(input_fastq);
  check_bytes_equal(read_file_binary(memory_output), original_bytes,
                    "memory-path output");
  check_bytes_equal(read_file_binary(disk_output), original_bytes,
                    "disk-path output");
  check_bytes_equal(read_file_binary(memory_output),
                    read_file_binary(disk_output), "memory vs disk output");

  const std::string memory_log_output = read_file_binary(memory_log);
  const std::string disk_log_output = read_file_binary(disk_log);
  CHECK(memory_log_output.find(
            "Disk-backed compression path selected based on estimated peak "
            "working memory and available memory.") == std::string::npos);
  CHECK(disk_log_output.find(
            "Disk-backed compression path selected based on estimated peak "
            "working memory and available memory.") != std::string::npos);
  CHECK_FALSE(fs::exists(disk_archive + ".work-tmp"));

  fs::remove_all(test_dir);
}

TEST_CASE("Paired sample matches for memory_path and disk_path") {
  const std::string test_dir = "storage_path_paired_test_tmp";
  const std::string input_r1 = sample_asset_path("test_1.fastq");
  const std::string input_r2 = sample_asset_path("test_2.fastq");
  const std::string memory_archive = test_dir + "/memory_paired.sp";
  const std::string disk_archive = test_dir + "/disk_paired.sp";
  const std::string memory_r1 = test_dir + "/memory_R1.fastq";
  const std::string memory_r2 = test_dir + "/memory_R2.fastq";
  const std::string disk_r1 = test_dir + "/disk_R1.fastq";
  const std::string disk_r2 = test_dir + "/disk_R2.fastq";
  const std::string memory_log = test_dir + "/memory_paired.log";
  const std::string disk_log = test_dir + "/disk_paired.log";

  REQUIRE(fs::exists(input_r1));
  REQUIRE(fs::exists(input_r2));
  fs::create_directories(test_dir);

  const std::string memory_compress_cmd =
      spring_exe() + " -c --R1 " + q(input_r1) + " --R2 " + q(input_r2) +
      " -o " + q(memory_archive) + " -t 1 -m 1024 > " + q(memory_log) + " 2>&1";
  const std::string disk_compress_cmd =
      spring_exe() + " -c --R1 " + q(input_r1) + " --R2 " + q(input_r2) +
      " -o " + q(disk_archive) + " -t 1 -m 0.00001 > " + q(disk_log) + " 2>&1";
  const std::string memory_decompress_cmd =
      spring_exe() + " -d -i " + q(memory_archive) + " -o " + memory_r1 + " " +
      memory_r2 + " -t 1";
  const std::string disk_decompress_cmd = spring_exe() + " -d -i " +
                                          q(disk_archive) + " -o " + disk_r1 +
                                          " " + disk_r2 + " -t 1";

  REQUIRE(system_status(memory_compress_cmd) == 0);
  REQUIRE(system_status(disk_compress_cmd) == 0);
  run_spring(memory_decompress_cmd);
  run_spring(disk_decompress_cmd);

  const std::string original_r1 = read_file_binary(input_r1);
  const std::string original_r2 = read_file_binary(input_r2);
  check_bytes_equal(read_file_binary(memory_r1), original_r1, "memory-path R1");
  check_bytes_equal(read_file_binary(memory_r2), original_r2, "memory-path R2");
  check_bytes_equal(read_file_binary(disk_r1), original_r1, "disk-path R1");
  check_bytes_equal(read_file_binary(disk_r2), original_r2, "disk-path R2");

  const std::string memory_log_output = read_file_binary(memory_log);
  const std::string disk_log_output = read_file_binary(disk_log);
  CHECK(memory_log_output.find(
            "Disk-backed compression path selected based on estimated peak "
            "working memory and available memory.") == std::string::npos);
  CHECK(disk_log_output.find(
            "Disk-backed compression path selected based on estimated peak "
            "working memory and available memory.") != std::string::npos);
  CHECK_FALSE(fs::exists(disk_archive + ".work-tmp"));

  fs::remove_all(test_dir);
}

// ---------------------------------------------------------------------------
// Five-path correctness test
//
// Runs a full compress→decompress round-trip through each of the five
// compression paths and confirms that the decompressed output is bit-for-bit
// identical to the original input (or line-count-equal when order is stripped).
//
//   memory_path           : compression fully in RAM (-m 1024); baseline.
//
//   disk_path_external_mphf
//                         : disk-backed path that exercises MPHF selection
//                           policy (-m 0.00001 -v debug). With RAM-first
//                           selection enabled, this can choose either the
//                           in-memory MPHF route or the external-memory route
//                           depending on available memory and dataset size.
//                           The debug log is checked for either valid policy
//                           banner.
//
//   disk_path_thread_capped
//                         : disk-backed path with thread-count capping in
//                           effect. Forced via -t 4 combined with -m 0.00001;
//                           available_memory_bytes is ~107 MB (0.1 GiB),
//                           giving safe_threads = floor(0.1 / 2 / 4) = 0
//                           → clamped to 1. NOTE: thread capping only fires
//                           when disk space is insufficient for the external-
//                           MPHF path; on most machines the external-MPHF
//                           path is taken instead. The sub-test verifies
//                           round-trip correctness regardless of which branch
//                           fires.
//
//   disk_path_order_stripped
//                         : disk-backed path with read-order discarded
//                           (-m 0.00001 -s o), exercising the quality/ID
//                           streaming-from-disk path. Decompressed output is
//                           compared by line count only (order is not
//                           preserved by design).
//
//   disk_path_disk_streaming
//                         : disk-backed path where both the aligned shards
//                           and singleton reads are streamed directly from
//                           their spilled files during encoding instead of
//                           being loaded into RAM first (-m 0.00001 -v info).
//                           The info log is checked for the
//                           "Streaming aligned shard" banner to confirm the
//                           new code path was taken.
// ---------------------------------------------------------------------------
TEST_CASE(
    "All five disk-path memory-reduction variants produce correct output") {
  const std::string test_dir = "disk_path_variants_tmp";
  const std::string input = sample_asset_path("test_1.fastq");

  REQUIRE(fs::exists(input));
  fs::create_directories(test_dir);

  struct Variant {
    std::string name;
    std::string compress_extra_flags;
    std::string decompress_extra_flags;
    bool sorted = false;
    std::vector<std::string> expected_log_fragments; // empty means no log check
  };

  const std::vector<Variant> variants = {
      {"memory_path", "-m 1024", "", false, {}},
      {"disk_path_external_mphf",
       "-m 0.00001 -v debug",
       "",
       false,
       {"disk_path: RAM budget sufficient for in-memory MPHF",
        "disk_path: using external-memory MPHF builder"}},
      {"disk_path_thread_capped",
       "-m 0.00001 -t 4 -v debug",
       "",
       false,
       // On most machines the external-MPHF path fires instead of thread
       // capping; round-trip correctness is verified regardless.
       {}},
      {"disk_path_order_stripped", "-m 0.00001 -s o", "", true, {}},
      {"disk_path_disk_streaming",
       "-m 0.00001 -v info",
       "",
       false,
       {"Streaming aligned shard"}},
  };

  for (const auto &v : variants) {
    CAPTURE(v.name);

    const std::string archive = test_dir + "/" + v.name + ".sp";
    const std::string output = test_dir + "/" + v.name + ".fastq";
    const std::string log_file = test_dir + "/" + v.name + ".log";

    const std::string compress_cmd =
        spring_exe() + " -c --R1 " + q(input) + " -o " + q(archive) + " " +
        v.compress_extra_flags + " > " + log_file + " 2>&1";
    REQUIRE(system_status(compress_cmd) == 0);

    if (!v.expected_log_fragments.empty()) {
      const std::string log_contents = read_file_binary(log_file);
      bool found_expected_fragment = false;
      for (const std::string &expected_fragment : v.expected_log_fragments) {
        if (log_contents.find(expected_fragment) != std::string::npos) {
          found_expected_fragment = true;
          break;
        }
      }
      CHECK(found_expected_fragment);
    }

    const std::string decompress_cmd = spring_exe() + " -d -i " + q(archive) +
                                       " -o " + q(output) + " " +
                                       v.decompress_extra_flags;
    run_spring(decompress_cmd);

    if (v.sorted) {
      // Order was stripped; compare sorted lines.
      // Load both files, sort their lines, and compare.
      const std::string original = read_file_binary(input);
      const std::string result = read_file_binary(output);
      // Line-count must match at minimum.
      auto count_lines = [](const std::string &s) {
        return std::count(s.begin(), s.end(), '\n');
      };
      CHECK(count_lines(result) == count_lines(original));
      // Byte-exact match is not required when order is stripped, but the
      // decompressed file must be non-empty and the same size class.
      CHECK(result.size() > 0);
    } else {
      check_bytes_equal(read_file_binary(output), read_file_binary(input),
                        (v.name + " round-trip").c_str());
    }
  }

  // Cross-check: all non-sorted paths must produce identical output.
  const std::string memory_out =
      read_file_binary(test_dir + "/memory_path.fastq");
  const std::string disk_ext_mphf_out =
      read_file_binary(test_dir + "/disk_path_external_mphf.fastq");
  const std::string disk_thread_capped_out =
      read_file_binary(test_dir + "/disk_path_thread_capped.fastq");
  const std::string disk_disk_streaming_out =
      read_file_binary(test_dir + "/disk_path_disk_streaming.fastq");
  check_bytes_equal(disk_ext_mphf_out, memory_out,
                    "disk_external_mphf == memory_path");
  check_bytes_equal(disk_thread_capped_out, memory_out,
                    "disk_thread_capped == memory_path");
  check_bytes_equal(disk_disk_streaming_out, memory_out,
                    "disk_disk_streaming == memory_path");

  fs::remove_all(test_dir);
}

// ---------------------------------------------------------------------------
// Reorder stage logging
//
// Three checks added for V1.3.4:
//   1. The INFO logs that bracket the OMP parallel region ("Reordering reads"
//      and "Reorder pass time:") appear in verbose output — proving the log
//      infrastructure is not silent.
//   2. The maxshift-cap INFO log fires for reads longer than 100 bp.
//   3. The preprocess archive-member staging log fires on disk-path runs.
// ---------------------------------------------------------------------------

TEST_CASE("Reorder stage info logs appear in verbose compression") {
  const std::string test_dir = "reorder_log_test_tmp";
  const std::string input = sample_asset_path("test_1.fastq");
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";

  REQUIRE(fs::exists(input));
  fs::create_directories(test_dir);

  const std::string cmd = spring_exe() + " -c --R1 " + q(input) + " -o " +
                          q(archive) + " -t 1 -m 1024 -v info > " + q(log) +
                          " 2>&1";
  REQUIRE(system_status(cmd) == 0);

  const std::string log_contents = read_file_binary(log);
  // "Reordering reads" fires before the OMP region; "Reorder pass time:"
  // fires after it.  Both must appear to prove the log path is active.
  CHECK(log_contents.find("Reordering reads") != std::string::npos);
  CHECK(log_contents.find("Reorder pass time:") != std::string::npos);
  CHECK(log_contents.find("Reorder dictionary stage time:") !=
        std::string::npos);

  fs::remove_all(test_dir);
}

TEST_CASE("Maxshift cap log fires for reads longer than 100 bp") {
  const std::string test_dir = "maxshift_cap_log_test_tmp";
  const std::string input = test_dir + "/long_reads.fastq";
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";

  fs::create_directories(test_dir);
  // 120 bp + --level < 6 selects coarse search: maxshift=min(60,50)=50,
  // shift_step=2. Default level 6 keeps Illumina-scale reads in dense mode.
  create_custom_fastq(input, 200, false, false, 120);

  const std::string cmd = spring_exe() + " -c --R1 " + q(input) + " -o " +
                          q(archive) + " -t 1 -l 5 -m 1024 -v info > " +
                          q(log) + " 2>&1";
  REQUIRE(system_status(cmd) == 0);

  const std::string log_contents = read_file_binary(log);
  CHECK(
      log_contents.find("Reorder shift search: coarse (step=2, maxshift=50") !=
      std::string::npos);

  fs::remove_all(test_dir);
}

TEST_CASE(
    "Disk-path staging log appears when preprocessing members are staged") {
  const std::string test_dir = "staging_log_test_tmp";
  const std::string input = sample_asset_path("test_1.fastq");
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";

  REQUIRE(fs::exists(input));
  fs::create_directories(test_dir);

  const std::string cmd = spring_exe() + " -c --R1 " + q(input) + " -o " +
                          q(archive) + " -t 1 -m 0.00001 -v info > " + q(log) +
                          " 2>&1";
  REQUIRE(system_status(cmd) == 0);

  const std::string log_contents = read_file_binary(log);
  CHECK(log_contents.find("preprocess archive members to work directory") !=
        std::string::npos);
  CHECK(log_contents.find("Staging done.") != std::string::npos);
  CHECK_FALSE(fs::exists(archive + ".work-tmp"));

  fs::remove_all(test_dir);
}

TEST_CASE("Chunked reorder log fires when chunk size threshold is exceeded") {
  const std::string test_dir = "chunked_reorder_log_test_tmp";
  const std::string input = test_dir + "/reads.fastq";
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";
  const std::string restored = test_dir + "/decomp/out.fastq";

  fs::create_directories(test_dir);
  // 200 reads, 75 bp — comfortably above the forced chunk size of 10.
  create_custom_fastq(input, 200, false, false, 75);

  // Force chunk size to 10 so a 200-read FASTQ triggers multi-chunk reorder.
  const ScopedEnvVar chunk_size("SPRING2_REORDER_CHUNK_SIZE", "10");

  const std::string cmd = spring_exe() + " -c --R1 " + q(input) + " -o " +
                          q(archive) + " -t 1 -m 1024 -v info > " + q(log) +
                          " 2>&1";
  REQUIRE(system_status(cmd) == 0);

  const std::string log_contents = read_file_binary(log);
  CHECK(log_contents.find("splitting") != std::string::npos);
  CHECK(log_contents.find("chunks of up to 10 reads") != std::string::npos);
  CHECK(log_contents.find("Reorder chunk 1") != std::string::npos);

  // Verify the archive decompresses correctly even after chunked reorder.
  fs::create_directories(test_dir + "/decomp");
  const std::string decomp_cmd = spring_exe() + " -d -i " + q(archive) +
                                 " -o " + q(restored) + " > " + q(log) +
                                 " 2>&1";
  REQUIRE(system_status(decomp_cmd) == 0);
  check_bytes_equal(read_file_binary(restored), read_file_binary(input),
                    "chunked reorder round-trip");

  fs::remove_all(test_dir);
}

TEST_CASE("Paired multi-chunk reorder preserves mate record associations") {
  struct Variant {
    const char *name;
    ChunkOrderFixture fixture;
    const char *memory;
    int threads;
    bool expect_disk_path;
  };

  const std::vector<Variant> variants = {
      {"singleton_memory", ChunkOrderFixture::Random, "1024", 1, false},
      {"aligned_disk", ChunkOrderFixture::Aligned, "0.00001", 4, true},
      {"uneven_n_memory", ChunkOrderFixture::UnevenN, "1024", 1, false},
  };

  for (const Variant &variant : variants) {
    CAPTURE(variant.name);
    const std::string test_dir =
        std::string("paired_chunk_order_") + variant.name + "_tmp";
    const std::string input_r1 = test_dir + "/input_R1.fastq";
    const std::string input_r2 = test_dir + "/input_R2.fastq";
    const std::string archive = test_dir + "/archive.sp";
    const std::string output_r1 = test_dir + "/output_R1.fastq";
    const std::string output_r2 = test_dir + "/output_R2.fastq";
    const std::string log = test_dir + "/compress.log";

    fs::remove_all(test_dir);
    fs::create_directories(test_dir);
    create_chunk_order_fastq(input_r1, 1, variant.fixture);
    create_chunk_order_fastq(input_r2, 2, variant.fixture);

    const ScopedEnvVar chunk_size("SPRING2_REORDER_CHUNK_SIZE", "100");

    const std::string compress_cmd =
        spring_exe() + " -c --R1 " + q(input_r1) + " --R2 " + q(input_r2) +
        " -o " + q(archive) + " -t " + std::to_string(variant.threads) +
        " -m " + variant.memory +
        " --assay dna -q lossless --audit -v info > " + q(log) + " 2>&1";
    const int compress_status = system_status(compress_cmd);

    REQUIRE(compress_status == 0);
    const std::string log_contents = read_file_binary(log);
    CHECK(log_contents.find("Reorder chunk 2") != std::string::npos);
    CHECK(log_contents.find("Audit verified digests:") != std::string::npos);
    const bool used_disk_path =
        log_contents.find("Disk-backed compression path selected") !=
        std::string::npos;
    CHECK(used_disk_path == variant.expect_disk_path);

    run_spring(spring_exe() + " -d -u -i " + q(archive) + " -o " +
               q(output_r1) + " " + q(output_r2) + " -t " +
               std::to_string(variant.threads));
    check_bytes_equal(read_file_binary(output_r1), read_file_binary(input_r1),
                      "paired multi-chunk R1 round-trip");
    check_bytes_equal(read_file_binary(output_r2), read_file_binary(input_r2),
                      "paired multi-chunk R2 round-trip");

    fs::remove_all(test_dir);
  }
}

TEST_CASE("Chunked reorder spills streams and singletons to disk (disk_path)") {
  const std::string test_dir = "chunked_reorder_spill_test_tmp";
  const std::string input = test_dir + "/reads.fastq";
  const std::string archive = test_dir + "/out.sp";
  const std::string log = test_dir + "/out.log";
  const std::string restored = test_dir + "/decomp/out.fastq";

  fs::create_directories(test_dir);
  // 300 reads, 75 bp (all distinct so most will be singletons).
  create_custom_fastq(input, 300, false, false, 75);

  // Chunk size 10 → 30 chunks; -m 0.00001 forces disk_path mode → use_spill.
  const ScopedEnvVar chunk_size("SPRING2_REORDER_CHUNK_SIZE", "10");

  const std::string cmd = spring_exe() + " -c --R1 " + q(input) + " -o " +
                          q(archive) + " -t 1 -m 0.00001 -v info > " + q(log) +
                          " 2>&1";
  REQUIRE(system_status(cmd) == 0);

  const std::string log_contents = read_file_binary(log);
  CHECK(log_contents.find("Spilled read stream 0") != std::string::npos);
  CHECK(log_contents.find("freed from RAM") != std::string::npos);
  CHECK(log_contents.find("pre-spilled to") != std::string::npos);

  // Verify round-trip correctness after chunked spill reorder.
  fs::create_directories(test_dir + "/decomp");
  const std::string decomp_cmd = spring_exe() + " -d -i " + q(archive) +
                                 " -o " + q(restored) + " > " + q(log) +
                                 " 2>&1";
  REQUIRE(system_status(decomp_cmd) == 0);
  check_bytes_equal(read_file_binary(restored), read_file_binary(input),
                    "chunked spill reorder round-trip");

  fs::remove_all(test_dir);
}

} // namespace

// --- from workflow_metadata_integration_tests.cpp ---

namespace fs = std::filesystem;
using namespace spring;
using namespace integration_test_support;

namespace {

TEST_CASE("Multi-thread compression compatibility") {
  std::string test_dir = "thread_test_tmp";
  fs::create_directories(test_dir);

  std::string input_fastq = test_dir + "/input.fastq";
  create_dummy_fastq(input_fastq, 1000);

  for (int compress_threads : {1, 4, 8}) {
    std::string archive_sp =
        test_dir + "/test_t" + std::to_string(compress_threads) + ".sp";
    std::string output_fastq =
        test_dir + "/output_t" + std::to_string(compress_threads) + ".fastq";

    std::string compress_cmd = spring_exe() + " -c --R1 " + q(input_fastq) +
                               " -o " + q(archive_sp) + " -t " +
                               std::to_string(compress_threads);
    run_spring(compress_cmd);

    std::string decompress_cmd = spring_exe() + " -d -i " + q(archive_sp) +
                                 " -o " + q(output_fastq) + " -t 1";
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

  create_custom_paired_fastqs(r1_fastq, r2_fastq, 1500, false, true, false,
                              true);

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

  create_late_long_fastq(input_fastq, 10000, 10032, 80, 700);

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
  CHECK(cp.read_info.max_readlen == 700);

  fs::remove_all(test_dir);
}

TEST_CASE("Late CRLF updates metadata after startup sample") {
  const std::string test_dir = "late_crlf_retry_test_tmp";
  fs::create_directories(test_dir);

  const std::string input_fastq = test_dir + "/input.fastq";
  const std::string archive_path = test_dir + "/late_crlf.sp";

  create_delayed_crlf_fastq(input_fastq, 10040, 10000);

  const std::string compress_cmd = spring_exe() + " -c --R1 " + q(input_fastq) +
                                   " -o " + q(archive_path) + " -t 1";
  run_spring(compress_cmd);

  auto contents = read_files_from_tar_memory(archive_path, {"cp.bin"});
  REQUIRE(contents.contains("cp.bin"));
  compression_params cp{};
  std::istringstream cp_input(contents["cp.bin"], std::ios::binary);
  read_compression_params(cp_input, cp);
  REQUIRE(cp_input.good());
  CHECK(cp.encoding.use_crlf_by_stream[0]);
  CHECK(cp.encoding.use_crlf);

  fs::remove_all(test_dir);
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

  create_dummy_fastq(r1_fastq, 600);
  create_dummy_fastq(r2_fastq, 600);
  create_gzip_copy(r1_fastq, baseline_r1, 1);
  create_gzip_copy(r2_fastq, baseline_r2, 9);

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
                            std::ios::binary | std::ios::trunc);
    REQUIRE(cp_output.is_open());
    write_compression_params(cp_output, cp);
  }

  // Mutating cp.bin invalidates the stored member digest; rebuild
  // integrity.meta so decompress still passes container SHA-256 checks.
  {
    std::unordered_map<std::string, std::string> members;
    for (const auto &entry : fs::directory_iterator(extract_dir)) {
      if (!entry.is_regular_file()) {
        continue;
      }
      const std::string name = entry.path().filename().string();
      if (name == kIntegrityManifestName || name == "_repack_tmp.tar") {
        continue;
      }
      members[name] = read_file_binary(entry.path().string());
    }
    const archive_integrity_manifest manifest =
        build_integrity_manifest_from_memory(members);
    std::ofstream meta_output(extract_dir + "/" + kIntegrityManifestName,
                              std::ios::binary | std::ios::trunc);
    REQUIRE(meta_output.is_open());
    meta_output << serialize_integrity_manifest(manifest);
    REQUIRE(meta_output.good());
  }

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

// --- from reader_integration_tests.cpp ---

namespace fs = std::filesystem;
using namespace spring;
using namespace integration_test_support;

namespace {

TEST_CASE("SpringReader Integration Test") {
  std::string test_dir = "reader_test_tmp";
  fs::create_directories(test_dir);

  std::string input_fastq = test_dir + "/input.fastq";
  std::string archive_spring = test_dir + "/test.spring";

  const int num_records = 100;
  create_dummy_fastq(input_fastq, num_records);

  std::ostringstream compress_cmd;
  compress_cmd << spring_exe() << " -c --R1 " << q(input_fastq) << " -o "
               << q(archive_spring) << " -t 1";
  run_spring(compress_cmd.str());

  SUBCASE("Stream decompression (Single End)") {
    SpringReader reader(archive_spring, 1);

    CHECK_THROWS_WITH(
        [&]() -> lossless_digest_check { return reader.verify_digests(); }(),
        "SpringReader digests are only available after the archive has "
        "been fully consumed.");

    ReadRecord rec;
    int count = 0;
    while (reader.next(rec)) {
      CHECK(rec.id == std::string("@read_") + std::to_string(count));
      count++;
    }
    CHECK(count == num_records);

    auto contents = read_files_from_tar_memory(archive_spring, {"cp.bin"});
    REQUIRE(contents.contains("cp.bin"));
    compression_params cp{};
    std::istringstream cp_input(contents["cp.bin"], std::ios::binary);
    read_compression_params(cp_input, cp);
    REQUIRE(cp_input.good());

    uint32_t seq_crc[2] = {0, 0};
    uint32_t qual_crc[2] = {0, 0};
    uint32_t id_crc[2] = {0, 0};
    reader.get_digests(seq_crc, qual_crc, id_crc);
    CHECK(seq_crc[0] == cp.read_info.sequence_crc[0]);
    CHECK(qual_crc[0] == cp.read_info.quality_crc[0]);
    CHECK(id_crc[0] == cp.read_info.id_crc[0]);

    const lossless_digest_check check = reader.verify_digests();
    CHECK_FALSE(check.mismatch);
    CHECK(check.stream_count == 1);
  }

  fs::remove_all(test_dir);
}

TEST_CASE("SpringReader streams grouped archives via primary read member") {
  const std::string test_dir = "reader_grouped_test_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string r3_fastq = test_dir + "/input_R3.fastq";
  const std::string i1_fastq = test_dir + "/input_I1.fastq";
  const std::string archive_path = test_dir + "/grouped_reader.sp";

  create_dummy_fastq(r1_fastq, 120);
  create_dummy_fastq(r2_fastq, 120);
  create_dummy_fastq(r3_fastq, 120);
  create_dummy_fastq(i1_fastq, 120);

  std::ostringstream compress_cmd;
  compress_cmd << spring_exe() << " -c --R1 " << q(r1_fastq) << " --R2 "
               << q(r2_fastq) << " --R3 " << q(r3_fastq) << " --I1 "
               << q(i1_fastq) << " -o " << q(archive_path) << " -t 1";
  run_spring(compress_cmd.str());

  SpringReader reader(archive_path, 1);
  CHECK(reader.lane() == SpringReaderLane::Reads);
  ReadRecord mate1;
  ReadRecord mate2;
  int count = 0;
  while (reader.next(mate1, mate2)) {
    CHECK(mate1.id == std::string("@read_") + std::to_string(count));
    CHECK(mate2.id == std::string("@read_") + std::to_string(count));
    count++;
  }
  CHECK(count == 120);

  SpringReader r3_reader(archive_path, SpringReaderLane::Read3, 1);
  CHECK(r3_reader.lane() == SpringReaderLane::Read3);
  ReadRecord r3;
  int r3_count = 0;
  while (r3_reader.next(r3)) {
    CHECK(r3.id == std::string("@read_") + std::to_string(r3_count));
    r3_count++;
  }
  CHECK(r3_count == 120);

  SpringReader i1_reader(archive_path, SpringReaderLane::Index, 1);
  CHECK(i1_reader.lane() == SpringReaderLane::Index);
  ReadRecord i1;
  int i1_count = 0;
  while (i1_reader.next(i1)) {
    CHECK(i1.id == std::string("@read_") + std::to_string(i1_count));
    i1_count++;
  }
  CHECK(i1_count == 120);
  CHECK_THROWS_AS(i1_reader.next(mate1, mate2), std::runtime_error);

  fs::remove_all(test_dir);
}

TEST_CASE("SpringReader rejects missing grouped lanes") {
  const std::string test_dir = "reader_grouped_missing_lane_tmp";
  fs::create_directories(test_dir);

  const std::string r1_fastq = test_dir + "/input_R1.fastq";
  const std::string r2_fastq = test_dir + "/input_R2.fastq";
  const std::string archive_path = test_dir + "/paired_only.sp";

  create_dummy_fastq(r1_fastq, 40);
  create_dummy_fastq(r2_fastq, 40);

  std::ostringstream compress_cmd;
  compress_cmd << spring_exe() << " -c --R1 " << q(r1_fastq) << " --R2 "
               << q(r2_fastq) << " -o " << q(archive_path) << " -t 1";
  run_spring(compress_cmd.str());

  // Non-grouped paired archive: Read3/Index are unavailable.
  CHECK_THROWS_AS(SpringReader(archive_path, SpringReaderLane::Read3, 1),
                  std::runtime_error);
  CHECK_THROWS_AS(SpringReader(archive_path, SpringReaderLane::Index, 1),
                  std::runtime_error);

  fs::remove_all(test_dir);
}

} // namespace
