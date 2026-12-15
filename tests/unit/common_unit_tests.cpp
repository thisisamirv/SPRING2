// Merged unit tests. Sources: common_io_hardening_unit_tests.cpp,
// dna_parse_unit_tests.cpp
#include "../../src/common/bgzf.h"
#include "../../src/common/bundle_manifest.h"
#include "../../src/common/hamming_bitset.h"
#include "../../src/common/io_utils.h"
#include "../../src/common/thread_pool.h"
#include "../support/doctest.h"
#include "dna_utils.h"
#include "parse_utils.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// --- from common_io_hardening_unit_tests.cpp ---

using namespace spring;

namespace {

std::filesystem::path make_test_directory(const char *tag) {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  // Build with append (not operator+) to avoid a GCC 14 -Warray-bounds false
  // positive on SSO string temporaries under -Werror.
  std::string name = "spring2-common-io-";
  name.append(tag);
  name.push_back('-');
  name.append(std::to_string(tick));
  const auto path = std::filesystem::temp_directory_path() / name;
  std::filesystem::create_directories(path);
  return path;
}

} // namespace

TEST_CASE("bsc_compress_bytes round-trips through bsc_decompress_bytes") {
  const std::vector<char> input = {'A', 'C', 'G', 'T', 'A', 'C', 'G', 'T',
                                   'N', 'N', 'A', 'A', 'C', 'C', 'G', 'G'};
  const std::vector<char> compressed = bsc_compress_bytes(input);
  REQUIRE_FALSE(compressed.empty());
  const std::vector<char> restored = bsc_decompress_bytes(compressed);
  CHECK(restored == input);
}

TEST_CASE("FASTA layout round-trips blank and wrap segments") {
  FastaLineSegments segments = {
      {100},         // trivial single line
      {100, 0, 100}, // blank between wraps
      {0},           // empty record
  };
  const auto bytes = build_fasta_layout_block_bytes(segments, 0, 3);
  REQUIRE_FALSE(bytes.empty());
  const auto compressed = bsc_compress_bytes(bytes);
  const auto restored_bytes = bsc_decompress_bytes(compressed);
  FastaLineSegments decoded;
  decode_fasta_layout_block_bytes(
      std::string_view(restored_bytes.data(), restored_bytes.size()), decoded,
      3);
  REQUIRE(decoded.size() == 3);
  CHECK(decoded[0] == segments[0]);
  CHECK(decoded[1] == segments[1]);
  CHECK(decoded[2] == segments[2]);
  CHECK(fasta_line_segments_are_trivial(decoded[0], 100));
  CHECK_FALSE(fasta_line_segments_are_trivial(decoded[1], 200));
  CHECK(fasta_line_segments_are_trivial(decoded[2], 0));
}

TEST_CASE("safe_bsc_str_array_decompress accepts trailing empty strings") {
  std::string values[3] = {"abc", "de", ""};
  uint32_t lengths[3] = {3, 2, 0};
  const std::vector<char> compressed =
      bsc_str_array_compress_bytes(values, 3, lengths);
  REQUIRE_FALSE(compressed.empty());

  std::string decoded[3];
  uint32_t decoded_lengths[3] = {3, 2, 0};
  CHECK_NOTHROW(safe_bsc_str_array_decompress_bytes(
      std::string_view(compressed.data(), compressed.size()), "test-trailing",
      decoded, 3, decoded_lengths));
  CHECK(decoded[0] == "abc");
  CHECK(decoded[1] == "de");
  CHECK(decoded[2].empty());
}

TEST_CASE("safe_bsc_str_array_decompress accepts all-empty payload") {
  std::string values[2] = {"", ""};
  uint32_t lengths[2] = {0, 0};
  const std::vector<char> compressed =
      bsc_str_array_compress_bytes(values, 2, lengths);
  // All-empty may compress to header-only / empty payload.
  std::string decoded[2];
  uint32_t decoded_lengths[2] = {0, 0};
  CHECK_NOTHROW(safe_bsc_str_array_decompress_bytes(
      std::string_view(compressed.data(), compressed.size()), "test-all-empty",
      decoded, 2, decoded_lengths));
  CHECK(decoded[0].empty());
  CHECK(decoded[1].empty());
}

TEST_CASE("compress_id_block_bytes rejects more than 255 token pairs") {
  std::string id;
  id.reserve(512);
  for (int i = 0; i < 256; ++i) {
    id.push_back('a');
    id.push_back('!');
  }
  std::string ids[1] = {id};
  CHECK_THROWS_AS(compress_id_block_bytes(ids, 1, false), std::runtime_error);
}

TEST_CASE("extract_gzip_detailed_info counts concatenated gzip members") {
  const auto dir = make_test_directory("members");
  const auto path = dir / "concat.fastq.gz";
  {
    const std::string a = gzip_compress_string("@a\nACGT\n+\nIIII\n", 1);
    const std::string b = gzip_compress_string("@b\nTGCA\n+\nIIII\n", 1);
    std::ofstream out(path, std::ios::binary);
    out.write(a.data(), static_cast<std::streamsize>(a.size()));
    out.write(b.data(), static_cast<std::streamsize>(b.size()));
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
  extract_gzip_detailed_info(path.string(), is_gzipped, flg, mtime, xfl, os,
                             name, is_bgzf, bgzf_block_size, uncompressed_size,
                             compressed_size, member_count);
  CHECK(is_gzipped);
  CHECK(member_count == 2);
  CHECK(uncompressed_size > 0);

  std::filesystem::remove_all(dir);
}

TEST_CASE("quality binning tables cover full uint8_t range") {
  std::array<char, 256> illumina{};
  generate_illumina_binning_table(illumina.data());
  CHECK(illumina[127] == static_cast<char>(33 + 40));
  CHECK(illumina[255] == static_cast<char>(33 + 40));

  std::array<char, 256> binary{};
  generate_binary_binning_table(binary.data(), 20, 40, 2);
  CHECK(binary[0] == static_cast<char>(33 + 2));
  CHECK(binary[255] == static_cast<char>(33 + 40));
}

TEST_CASE("bgzf_eof_block is 28 bytes with BSIZE 27") {
  const std::string eof = bgzf_eof_block();
  REQUIRE(eof.size() == 28);
  CHECK(static_cast<unsigned char>(eof[0]) == 0x1f);
  CHECK(static_cast<unsigned char>(eof[1]) == 0x8b);
  CHECK(static_cast<unsigned char>(eof[16]) == 0x1b);
  CHECK(static_cast<unsigned char>(eof[17]) == 0x00);
}

TEST_CASE("read_fastq_block concatenates wrapped FASTA sequences") {
  std::istringstream input(">r1\nACGT\nTGCA\n>r2\nAA\n");
  std::string ids[2];
  std::string reads[2];
  uint32_t lengths[2] = {0, 0};
  uint8_t contains_n[2] = {0, 0};
  const uint32_t count =
      read_fastq_block(&input, ids, reads, nullptr, 2, true, lengths,
                       contains_n, nullptr, nullptr, nullptr, false, nullptr);
  REQUIRE(count == 2);
  CHECK(ids[0] == ">r1");
  CHECK(reads[0] == "ACGTTGCA");
  CHECK(lengths[0] == 8);
  CHECK(ids[1] == ">r2");
  CHECK(reads[1] == "AA");
  CHECK(lengths[1] == 2);
}

TEST_CASE("read_fastq_block keeps quality-less @ FASTA two-line records") {
  std::istringstream input("@r1\nACGT\n@r2\nTTAA\n");
  std::string ids[2];
  std::string reads[2];
  uint32_t lengths[2] = {0, 0};
  const uint32_t count =
      read_fastq_block(&input, ids, reads, nullptr, 2, true, lengths, nullptr,
                       nullptr, nullptr, nullptr, false, nullptr);
  REQUIRE(count == 2);
  CHECK(ids[0] == "@r1");
  CHECK(reads[0] == "ACGT");
  CHECK(lengths[0] == 4);
  CHECK(ids[1] == "@r2");
  CHECK(reads[1] == "TTAA");
  CHECK(lengths[1] == 4);
}

TEST_CASE("bundle_manifest rejects trailing junk in alias CRC fields") {
  const std::string text = "version=SPRING2_BUNDLE_V1\n"
                           "read_archive=reads.sp\n"
                           "has_r3=1\n"
                           "read3_archive=\n"
                           "read3_alias_source=R1\n"
                           "read3_alias_digests=1\n"
                           "read3_alias_sequence_crc=12abc\n"
                           "read3_alias_quality_crc=22\n"
                           "read3_alias_id_crc=33\n"
                           "has_index=0\n"
                           "index_archive=\n"
                           "has_i2=0\n"
                           "r1_name=r1.fastq\n"
                           "r2_name=r2.fastq\n"
                           "r3_name=r3.fastq\n"
                           "i1_name=\n"
                           "i2_name=\n";
  CHECK_THROWS_AS(read_bundle_manifest_from_string(text), std::runtime_error);
}

// --- from dna_parse_unit_tests.cpp ---

using namespace spring;

namespace {

TEST_CASE("Testing reverse_complement") {
  SUBCASE("Standard DNA sequences") {
    CHECK(reverse_complement("ATGC", 4) == "GCAT");
    CHECK(reverse_complement("GCTA", 4) == "TAGC");
    CHECK(reverse_complement("AAAA", 4) == "TTTT");
    CHECK(reverse_complement("CCCC", 4) == "GGGG");
  }

  SUBCASE("Sequences with N") { CHECK(reverse_complement("ANN", 3) == "NNT"); }

  SUBCASE("Lowercase FASTQ bases complement correctly") {
    CHECK(reverse_complement("atgc", 4) == "GCAT");
    CHECK(complement_base('a') == 'T');
    CHECK(complement_base('c') == 'G');
    CHECK(complement_base('g') == 'C');
    CHECK(complement_base('t') == 'A');
    CHECK(complement_base('n') == 'N');
  }

  SUBCASE("High-bit bytes do not OOB chartorevchar") {
    CHECK(complement_base(static_cast<char>(0x80)) == 'N');
    CHECK(complement_base(static_cast<char>(0xFF)) == 'N');
  }

  SUBCASE("Empty string") { CHECK(reverse_complement("", 0) == ""); }
}

TEST_CASE("Testing suffix check") {
  CHECK(has_suffix("filename.fastq.gz", ".gz") == true);
  CHECK(has_suffix("filename.fastq.gz", ".fastq.gz") == true);
  CHECK(has_suffix("filename.fastq.gz", ".fastq") == false);
  CHECK(has_suffix("filename.fastq.gz", "") == true);
  CHECK(has_suffix("", ".gz") == false);
}

TEST_CASE("Testing integer parsing") {
  CHECK(parse_int_or_throw("123", "err") == 123);
  CHECK(parse_int_or_throw("-456", "err") == -456);
  CHECK_THROWS_AS(parse_int_or_throw("abc", "err"), std::runtime_error);
  CHECK_THROWS_AS(parse_int_or_throw("", "err"), std::runtime_error);
}

TEST_CASE("Testing double parsing") {
  CHECK(parse_double_or_throw("1.23", "err") == doctest::Approx(1.23));
  CHECK(parse_double_or_throw("-4.56", "err") == doctest::Approx(-4.56));
  CHECK_THROWS_AS(parse_double_or_throw("abc", "err"), std::runtime_error);
}

TEST_CASE("Testing uint64 parsing") {
  CHECK(parse_uint64_or_throw("123456789012345", "err") == 123456789012345ULL);
  CHECK_THROWS_AS(parse_uint64_or_throw("-1", "err"), std::runtime_error);
}

TEST_CASE("format_uint_with_commas groups thousands") {
  CHECK(format_uint_with_commas(0) == "0");
  CHECK(format_uint_with_commas(12) == "12");
  CHECK(format_uint_with_commas(999) == "999");
  CHECK(format_uint_with_commas(1000) == "1,000");
  CHECK(format_uint_with_commas(241219622) == "241,219,622");
  CHECK(format_uint_with_commas(13584361348ULL) == "13,584,361,348");
}

TEST_CASE("limb Hamming matches bitset XOR+count for DNA masks") {
  constexpr size_t N = 256;
  std::bitset<N> ref;
  std::bitset<N> read;
  std::bitset<N> mask;
  for (size_t i = 0; i < 200; ++i) {
    mask[i] = true;
  }
  // Differ in 3 masked positions and 1 unmasked (ignored).
  ref[10] = 1;
  read[10] = 0;
  ref[50] = 1;
  read[50] = 0;
  ref[100] = 1;
  read[100] = 0;
  ref[220] = 1; // outside mask
  read[220] = 0;
  const size_t limb = detail::masked_hamming_dna(ref, read, mask);
  const size_t classic = ((ref ^ read) & mask).count();
  CHECK(limb == classic);
  CHECK(limb == 3);

  uint64_t limbs[detail::bitset_limb_count<N>()];
  detail::load_bitset_limbs(mask, limbs);
  CHECK(detail::popcount_limbs<detail::bitset_limb_count<N>()>(limbs) ==
        mask.count());
}

TEST_CASE("first_hamming_accept picks earliest below threshold") {
  const size_t hamm[] = {9, 5, 3, 4};
  CHECK(detail::first_hamming_accept(hamm, 4, 4) == 2);
  CHECK(detail::first_hamming_accept(hamm, 4, 2) == 4);
}

TEST_CASE("parallel_for visits every index exactly once") {
  CHECK(default_parallel_thread_count() >= 1);
  constexpr int64_t n = 1000;
  std::vector<std::atomic<int>> hits(static_cast<size_t>(n));
  for (auto &hit : hits) {
    hit.store(0, std::memory_order_relaxed);
  }
  parallel_for(0, n, 4, [&](int64_t index) {
    hits[static_cast<size_t>(index)].fetch_add(1, std::memory_order_relaxed);
  });
  for (int64_t index = 0; index < n; ++index) {
    CHECK(hits[static_cast<size_t>(index)].load() == 1);
  }
}

TEST_CASE("parallel_for with one thread runs serially") {
  int sum = 0;
  parallel_for(0, 10, 1,
               [&](int64_t index) { sum += static_cast<int>(index); });
  CHECK(sum == 45);
}

TEST_CASE("parallel_for propagates worker exceptions") {
  CHECK_THROWS_AS(parallel_for(0, 8, 4,
                               [](int64_t index) {
                                 if (index == 5) {
                                   throw std::runtime_error("boom");
                                 }
                               }),
                  std::runtime_error);
}

TEST_CASE("ScopedParallelThreadBudget caps two-arg parallel_for") {
  constexpr int64_t n = 20000;
  std::atomic<int> max_seen{0};
  std::atomic<int> active{0};
  {
    const ScopedParallelThreadBudget budget(2);
    CHECK(ScopedParallelThreadBudget::current() == 2);
    parallel_for(0, n, [&](int64_t) {
      const int now = active.fetch_add(1, std::memory_order_relaxed) + 1;
      int prev = max_seen.load(std::memory_order_relaxed);
      while (now > prev && !max_seen.compare_exchange_weak(
                               prev, now, std::memory_order_relaxed)) {
      }
      std::this_thread::sleep_for(std::chrono::microseconds(50));
      active.fetch_sub(1, std::memory_order_relaxed);
    });
  }
  CHECK(ScopedParallelThreadBudget::current() ==
        default_parallel_thread_count());
  // Grain may reduce below budget; never exceed it.
  CHECK(max_seen.load() <= 2);
  CHECK(max_seen.load() >= 1);
}

TEST_CASE("parallel_for grain size falls back to serial for tiny ranges") {
  int sum = 0;
  // Below default grain (4096): two-arg overload must run serially.
  parallel_for(0, 100, [&](int64_t index) { sum += static_cast<int>(index); });
  CHECK(sum == 4950);
}

TEST_CASE("is_cli_option_token treats numeric literals as values") {
  CHECK(is_cli_option_token("-t"));
  CHECK(is_cli_option_token("--threads"));
  CHECK(is_cli_option_token("--"));
  CHECK_FALSE(is_cli_option_token("sample.sp"));
  CHECK_FALSE(is_cli_option_token("-5"));
  CHECK_FALSE(is_cli_option_token("-1.5"));
  CHECK_FALSE(is_cli_option_token("-.5"));
  CHECK_FALSE(is_cli_option_token("+3"));
  CHECK(is_cli_option_token("-out.sp"));
  CHECK(is_cli_option_token("--5"));
}

} // namespace
