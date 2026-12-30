// Unit tests for encode hardening: metadata underflow, order bounds,
// writecontig range/noise checks, and encoder dict window clamping.

#include "../support/doctest/doctest.h"
#include "encoder.h"
#include "encoder_impl.h"
#include "params.h"
#include "preprocess/preprocess_artifacts.h"
#include "raii.h"
#include "read_reordering.h"
#include "test_environment.h"
#include <array>
#include <bit>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <limits>
#include <list>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

using spring::bbhashdict;
using spring::compression_params;
using spring::contig_reads;
using spring::correct_order;
using spring::encoded_metadata_buffer;
using spring::encoder_global;
using spring::getDataParams;
using spring::initialize_encoder_dict_ranges;
using spring::NUM_DICT_ENCODER;
using spring::reorder_encoder_artifact;
using spring::writecontig;

namespace {

constexpr const char *kFailurePointName = "SPRING_TEST_FAILURE_POINT";
constexpr const char *kShardErrorPrefix =
    "Encoder failed to process one or more shards (archive would be "
    "incomplete):\nThread 0: ";

auto make_temp_directory() -> std::filesystem::path {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    ("spring2-encoder-order-" + std::to_string(tick));
  std::error_code ec;
  if (!std::filesystem::create_directory(path, ec)) {
    throw std::runtime_error("Failed to create test directory '" +
                             path.string() + "': " + ec.message());
  }
  return path;
}

auto read_file_bytes(const std::filesystem::path &path) -> std::vector<char> {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

template <typename T>
void append_test_value(std::string &buffer, const T value) {
  const auto bytes = std::bit_cast<std::array<char, sizeof(T)>>(value);
  buffer.append(bytes.data(), bytes.size());
}

constexpr std::size_t kEncoderShardBitsetSize = 64;

struct encoder_shard_fixture {
  static constexpr int kMaxReadLength = 8;
  encoder_global state;
  spring::encoder_global_b<kEncoderShardBitsetSize> global_bits{kMaxReadLength};
  std::vector<spring::SpringMutex> read_locks =
      std::vector<spring::SpringMutex>(spring::NUM_LOCKS_REORDER);
  std::vector<spring::SpringMutex> dictionary_locks =
      std::vector<spring::SpringMutex>(spring::NUM_LOCKS_REORDER);
  std::vector<encoded_metadata_buffer> output{1};
  reorder_encoder_artifact artifact;

  encoder_shard_fixture() {
    state.numreads = 1;
    state.numdict_s = 0;
    state.max_readlen = kMaxReadLength;
    state.num_thr = 1;
  }

  void run() {
    const spring::encoder_lock_groups locks{
        .read = read_locks,
        .dictionary = dictionary_locks,
    };
    spring::encode<kEncoderShardBitsetSize>(nullptr, nullptr, nullptr, nullptr,
                                            nullptr, locks, output, artifact,
                                            state, global_bits);
  }
};

struct encoder_merge_fixture {
  std::filesystem::path directory = make_temp_directory();
  std::ofstream positions =
      spring::detail::open_encoder_merge_output(directory / "positions.bin");
  std::ofstream noise =
      spring::detail::open_encoder_merge_output(directory / "noise.bin");
  std::ofstream noise_positions =
      spring::detail::open_encoder_merge_output(directory / "noise_pos.bin");
  std::ofstream orientations =
      spring::detail::open_encoder_merge_output(directory / "orientations.bin");
  std::ofstream read_lengths =
      spring::detail::open_encoder_merge_output(directory / "lengths.bin");
  std::ofstream read_orders =
      spring::detail::open_encoder_merge_output(directory / "orders.bin");

  auto streams() -> spring::detail::encoder_merge_streams {
    return {
        .positions = positions,
        .noise = noise,
        .noise_positions = noise_positions,
        .orientations = orientations,
        .read_lengths = read_lengths,
        .read_orders = read_orders,
    };
  }

  void close() {
    positions.close();
    noise.close();
    noise_positions.close();
    orientations.close();
    read_lengths.close();
    read_orders.close();
  }
};

void write_test_file(const std::filesystem::path &path,
                     const std::string &bytes) {
  std::ofstream output(path, std::ios::binary);
  output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (!output) {
    throw std::runtime_error("Failed to write test file: " + path.string());
  }
}

auto adjust_one_disk_shard_order(const std::filesystem::path &path) -> void {
  encoder_global eg;
  eg.numreads = 1;
  eg.numreads_N = 1;

  reorder_encoder_artifact artifact;
  artifact.aligned_shards.resize(1);
  artifact.aligned_shards.at(0).order_file = path.string();
  uint32_t n_read_order = 0;
  correct_order(&n_read_order, eg, artifact);
}

} // namespace

TEST_CASE("encoder handles missing and truncated memory shards") {
  encoder_shard_fixture fixture;
  CHECK_THROWS_WITH_AS(
      fixture.run(), std::string(kShardErrorPrefix) + "Missing reorder shard.",
      std::runtime_error);

  fixture.artifact.aligned_shards.resize(1);
  auto &shard = fixture.artifact.aligned_shards.front();
  CHECK_NOTHROW(fixture.run());
  CHECK(fixture.output.front().sequence_bytes.empty());
  shard.flag_bytes = "0";
  CHECK_THROWS_WITH_AS(
      fixture.run(),
      std::string(kShardErrorPrefix) +
          "Failed to read reordered read shard at read count 1",
      std::runtime_error);
}

TEST_CASE("encoder reports invalid shard flags and inaccessible disk shards") {
  encoder_shard_fixture fixture;
  fixture.artifact.aligned_shards.resize(1);
  auto &shard = fixture.artifact.aligned_shards.front();
  shard.flag_bytes = "x";
  append_test_value(shard.read_bytes, uint32_t{4});
  shard.read_bytes += "ACGT";
  shard.orientation_bytes = "d";
  append_test_value(shard.position_bytes, int64_t{0});
  append_test_value(shard.order_bytes, uint32_t{0});
  append_test_value(shard.read_length_bytes, uint16_t{4});
  CHECK_THROWS_WITH_AS(
      fixture.run(),
      std::string(kShardErrorPrefix) +
          "Corrupt reorder shard: unexpected encoder flag 'x' at read "
          "count 1 (expected '0' or '1')",
      std::runtime_error);
  const auto directory = make_temp_directory();
  shard.flag_file = (directory / "missing.bin").string();
  CHECK_THROWS_WITH_AS(fixture.run(),
                       std::string(kShardErrorPrefix) +
                           "Failed to open shard files for streaming.",
                       std::runtime_error);
  CHECK(std::filesystem::remove(directory));
}

TEST_CASE("singleton loading preserves memory and disk results and errors") {
  constexpr std::size_t kBitsetSize = 64;
  constexpr int kMaxReadLength = 8;
  constexpr uint32_t kSingletonOrder = 7;
  constexpr uint32_t kNReadOrder = 9;
  encoder_global state;
  state.numreads_s = 1;
  state.numreads_N = 1;
  state.max_readlen = kMaxReadLength;
  spring::encoder_global_b<kBitsetSize> global_bits(state.max_readlen);
  spring::setglobalarrays(state, global_bits);

  reorder_encoder_artifact original;
  append_test_value(original.singleton_read_bytes, uint32_t{4});
  original.singleton_read_bytes += "ACGT";
  spring::append_encoded_dna_n_bits(original.n_read_bytes, "ANT");
  append_test_value(original.singleton_order_bytes, kSingletonOrder);
  append_test_value(original.n_read_order_bytes, kNReadOrder);

  const auto directory = make_temp_directory();
  const auto prepare = [&](reorder_encoder_artifact artifact, bool disk) {
    if (disk) {
      const auto write_stream = [&](const std::string &bytes,
                                    const char *name) {
        const auto path = directory / name;
        std::ofstream output(path, std::ios::binary);
        REQUIRE(output.is_open());
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(output.good());
        return path.string();
      };
      artifact.singleton_read_file =
          write_stream(artifact.singleton_read_bytes, "singleton.bin");
      artifact.n_read_file = write_stream(artifact.n_read_bytes, "n.bin");
      artifact.singleton_order_file =
          write_stream(artifact.singleton_order_bytes, "singleton-order.bin");
      artifact.n_read_order_file =
          write_stream(artifact.n_read_order_bytes, "n-order.bin");
    }
    return artifact;
  };

  for (const bool disk : {false, true}) {
    std::array<std::bitset<kBitsetSize>, 2> reads{};
    std::array<uint32_t, 2> orders{};
    std::array<uint16_t, 2> lengths{};
    const auto load = [&](const reorder_encoder_artifact &artifact) {
      reads = {};
      orders = {};
      lengths = {};
      spring::readsingletons(reads.data(), orders.data(), lengths.data(),
                             artifact, state, global_bits);
    };

    load(prepare(original, disk));
    CHECK(lengths == std::array<uint16_t, 2>{4, 3});
    CHECK(orders == std::array<uint32_t, 2>{kSingletonOrder, kNReadOrder});
    CHECK(spring::bitsettostring(reads.at(0), lengths.at(0), global_bits) ==
          "ACGT");
    CHECK(spring::bitsettostring(reads.at(1), lengths.at(1), global_bits) ==
          "ANT");

    auto truncated = original;
    truncated.singleton_read_bytes.pop_back();
    CHECK_THROWS_WITH_AS(
        load(prepare(truncated, disk)),
        disk ? "Failed reading singleton read from file stream."
             : "Failed reading singleton read from in-memory reorder artifact.",
        std::runtime_error);
    truncated = original;
    truncated.n_read_bytes.pop_back();
    CHECK_THROWS_WITH_AS(
        load(prepare(truncated, disk)),
        disk ? "Failed reading encoded DNA+N payload from file."
             : "Failed reading encoded DNA+N payload from stream.",
        std::runtime_error);
    truncated = original;
    truncated.singleton_order_bytes.pop_back();
    CHECK_THROWS_WITH_AS(
        load(prepare(truncated, disk)),
        disk
            ? "Failed reading singleton order from file stream."
            : "Failed reading singleton order from in-memory reorder artifact.",
        std::runtime_error);
    truncated = original;
    truncated.n_read_order_bytes.pop_back();
    CHECK_THROWS_WITH_AS(
        load(prepare(truncated, disk)),
        disk ? "Failed reading N-read order from file stream."
             : "Failed reading N-read order from in-memory reorder artifact.",
        std::runtime_error);
  }

  for (const auto *name :
       {"singleton.bin", "n.bin", "singleton-order.bin", "n-order.bin"}) {
    CHECK(std::filesystem::remove(directory / name));
  }
  CHECK(std::filesystem::remove(directory));
}

TEST_CASE(
    "buffer value reads reject overflowing offsets without modifying state") {
  const uint32_t expected = 1;
  std::string buffer(sizeof(expected), '\0');
  std::memcpy(buffer.data(), &expected, sizeof(expected));
  uint32_t value = 0;
  size_t offset = std::numeric_limits<size_t>::max();
  CHECK_FALSE(spring::detail::read_buffer_value(buffer, offset, value));
  CHECK(offset == std::numeric_limits<size_t>::max());
  CHECK(value == 0);

  offset = 0;
  REQUIRE(spring::detail::read_buffer_value(buffer, offset, value));
  CHECK(value == expected);
  CHECK(offset == buffer.size());
  CHECK_FALSE(spring::detail::read_buffer_value(buffer, offset, value));
  CHECK(offset == buffer.size());
}

TEST_CASE("buffer record reads reject oversized payloads and preserve output") {
  const uint32_t record_size = std::numeric_limits<uint32_t>::max();
  std::string buffer(sizeof(record_size), '\0');
  std::memcpy(buffer.data(), &record_size, sizeof(record_size));
  std::string value = "unchanged";
  size_t offset = 0;
  CHECK_FALSE(spring::detail::read_buffer_record(buffer, offset, value));
  CHECK(value == "unchanged");
  CHECK(offset == buffer.size());

  const uint32_t empty_size = 0;
  std::memcpy(buffer.data(), &empty_size, sizeof(empty_size));
  offset = 0;
  REQUIRE(spring::detail::read_buffer_record(buffer, offset, value));
  CHECK(value.empty());
  CHECK(offset == buffer.size());
}

TEST_CASE("position merge rejects partial records and failed input") {
  const uint64_t position = 12;
  std::string bytes(sizeof(position), '\0');
  std::memcpy(bytes.data(), &position, sizeof(position));
  const auto output_path =
      std::filesystem::temp_directory_path() / "spring-position-merge-test";
  std::istringstream valid(bytes);
  std::ostringstream merged;
  spring::detail::merge_position_entries(valid, merged, output_path, 3);
  REQUIRE(merged.str().size() == sizeof(position));
  uint64_t result = 0;
  std::memcpy(&result, merged.str().data(), sizeof(result));
  CHECK(result == 15);

  std::istringstream partial(bytes + bytes.substr(0, 4));
  std::ostringstream partial_output;
  CHECK_THROWS_AS(spring::detail::merge_position_entries(
                      partial, partial_output, output_path, 0),
                  std::runtime_error);
  std::istringstream failed;
  failed.setstate(std::ios::badbit);
  std::ostringstream failed_output;
  CHECK_THROWS_AS(spring::detail::merge_position_entries(failed, failed_output,
                                                         output_path, 0),
                  std::runtime_error);
}

TEST_CASE("position merge preserves full and partial output buffers") {
  constexpr std::size_t kPositionCount = 8193;
  constexpr uint64_t kBase = 3;
  std::vector<uint64_t> positions(kPositionCount);
  std::vector<uint64_t> expected(kPositionCount);
  for (std::size_t i = 0; i < positions.size(); ++i) {
    positions.at(i) = i;
    expected.at(i) = positions.at(i) + kBase;
  }
  std::string bytes(positions.size() * sizeof(uint64_t), '\0');
  std::memcpy(bytes.data(), positions.data(), bytes.size());
  std::istringstream input(bytes);
  std::ostringstream output;
  const auto output_path =
      std::filesystem::temp_directory_path() / "spring-position-merge-test";
  spring::detail::merge_position_entries(input, output, output_path, kBase);
  const std::string actual_bytes = output.str();
  REQUIRE(actual_bytes.size() == bytes.size());
  std::vector<uint64_t> actual(kPositionCount);
  std::memcpy(actual.data(), actual_bytes.data(), actual_bytes.size());
  CHECK(actual == expected);
}

TEST_CASE("encoder spill merge preserves offsets and empty streams") {
  constexpr uint64_t kFirstPosition = 5;
  constexpr uint64_t kSecondBase = 100;
  constexpr uint64_t kSecondPosition = 7;
  encoder_merge_fixture fixture;
  for (int tid = 0; tid < 3; ++tid) {
    std::filesystem::create_directories(fixture.directory / "threads" /
                                        std::to_string(tid));
  }
  std::string position0;
  std::string position1;
  append_test_value(position0, kFirstPosition);
  append_test_value(position1, kSecondPosition);
  write_test_file(fixture.directory / "threads" / "0" / "position_entries.bin",
                  position0);
  write_test_file(fixture.directory / "threads" / "1" / "position_entries.bin",
                  position1);
  write_test_file(fixture.directory / "threads" / "0" / "noise_serialized.bin",
                  "AC");
  write_test_file(fixture.directory / "threads" / "1" / "noise_serialized.bin",
                  "");
  write_test_file(fixture.directory / "threads" / "2" / "noise_serialized.bin",
                  "GT");
  const std::array<uint64_t, 3> bases{0, kSecondBase, 200};
  spring::detail::merge_encoder_thread_metadata(fixture.directory.string(),
                                                bases, fixture.streams());
  fixture.close();

  std::string expected_positions;
  append_test_value(expected_positions, kFirstPosition);
  append_test_value(expected_positions, kSecondBase + kSecondPosition);
  const auto positions = read_file_bytes(fixture.directory / "positions.bin");
  const auto noise = read_file_bytes(fixture.directory / "noise.bin");
  CHECK(std::string(positions.begin(), positions.end()) == expected_positions);
  CHECK(std::string(noise.begin(), noise.end()) == "ACGT");
  CHECK(read_file_bytes(fixture.directory / "orders.bin").empty());
  CHECK_FALSE(std::filesystem::exists(fixture.directory / "threads"));
  std::error_code error;
  std::filesystem::remove_all(fixture.directory, error);
  CHECK_FALSE(error);
}

TEST_CASE(
    "encoder spill merge retains a shard when its positions are partial") {
  encoder_merge_fixture fixture;
  const auto shard = fixture.directory / "threads" / "0";
  std::filesystem::create_directories(shard);
  write_test_file(shard / "position_entries.bin", "bad");
  write_test_file(shard / "noise_serialized.bin", "keep");
  const std::array<uint64_t, 1> bases{0};
  CHECK_THROWS_AS(spring::detail::merge_encoder_thread_metadata(
                      fixture.directory.string(), bases, fixture.streams()),
                  std::runtime_error);
  CHECK(std::filesystem::exists(shard / "position_entries.bin"));
  CHECK(std::filesystem::exists(shard / "noise_serialized.bin"));
  fixture.close();
  std::error_code error;
  std::filesystem::remove_all(fixture.directory, error);
  CHECK_FALSE(error);
}

TEST_CASE("encoder spill merge retains a shard after an output failure") {
  encoder_merge_fixture fixture;
  const auto shard = fixture.directory / "threads" / "0";
  std::filesystem::create_directories(shard);
  std::string position;
  append_test_value(position, uint64_t{4});
  write_test_file(shard / "position_entries.bin", position);
  write_test_file(shard / "noise_serialized.bin", "keep");
  fixture.noise.setstate(std::ios::badbit);
  const std::array<uint64_t, 1> bases{0};
  CHECK_THROWS_AS(spring::detail::merge_encoder_thread_metadata(
                      fixture.directory.string(), bases, fixture.streams()),
                  std::runtime_error);
  CHECK(std::filesystem::exists(shard / "position_entries.bin"));
  CHECK(std::filesystem::exists(shard / "noise_serialized.bin"));
  fixture.close();
  std::error_code error;
  std::filesystem::remove_all(fixture.directory, error);
  CHECK_FALSE(error);
}

TEST_CASE("encoder sequence packing records lengths and checks thread limits") {
  constexpr uint64_t kSecondSequenceBytes = 7;
  compression_params cp;
  cp.encoding.num_thr = 2;
  const std::array<uint64_t, 2> lengths{0, kSecondSequenceBytes};
  CHECK(spring::detail::prepare_encoder_sequence_packing(cp, lengths) ==
        kSecondSequenceBytes);
  const auto stored = std::span(cp.read_info.file_len_seq_thr);
  CHECK(stored.front() == 0);
  CHECK(stored.subspan(1, 1).front() == kSecondSequenceBytes);

  constexpr auto kThreadLimit =
      compression_params::ReadMetadata::kFileLenThrSize;
  std::vector<uint64_t> too_many_lengths(kThreadLimit + 1, 0);
  cp.encoding.num_thr = static_cast<int>(kThreadLimit + 1);
  CHECK_THROWS_WITH_AS(
      spring::detail::prepare_encoder_sequence_packing(cp, too_many_lengths),
      std::string("Exceeded maximum supported thread count (") +
          std::to_string(kThreadLimit) + "). Increase array size in params.h.",
      std::runtime_error);
}

TEST_CASE("getDataParams rejects underflowing read-count metadata") {
  constexpr uint32_t kCleanReadCount = 10;
  constexpr uint32_t kTotalReadCount = 12;
  compression_params cp;
  cp.read_info.num_reads_clean.at(0) = kCleanReadCount;
  cp.read_info.num_reads_clean.at(1) = 0;
  cp.read_info.num_reads = kTotalReadCount;

  reorder_encoder_artifact artifact;
  artifact.singleton_count = kCleanReadCount + 1;

  encoder_global eg;
  CHECK_THROWS_AS(getDataParams(eg, cp, artifact), std::runtime_error);

  artifact.singleton_count = 3;
  cp.read_info.num_reads = kCleanReadCount - 1;
  CHECK_THROWS_AS(getDataParams(eg, cp, artifact), std::runtime_error);

  cp.read_info.num_reads = kTotalReadCount;
  getDataParams(eg, cp, artifact);
  CHECK(eg.numreads_s == 3);
  CHECK(eg.numreads == 7);
  CHECK(eg.numreads_N == 2);
}

TEST_CASE("correct_order rejects out-of-range order ids") {
  encoder_global eg;
  eg.numreads = 2;
  eg.numreads_s = 1;
  eg.numreads_N = 1;

  reorder_encoder_artifact artifact;
  constexpr uint32_t kOutOfRangeOrderId = 99;
  std::vector<uint32_t> order_s = {
      0, // singleton clean order
      kOutOfRangeOrderId,
  };

  CHECK_THROWS_AS(correct_order(order_s.data(), eg, artifact),
                  std::runtime_error);

  // Valid N-read order, but singleton order is OOB for cumulative size (3).
  order_s = {3, 1};
  CHECK_THROWS_AS(correct_order(order_s.data(), eg, artifact),
                  std::runtime_error);

  // total=4 positions with N at absolute index 0; singleton was clean-index 1
  // and must shift by one inserted N slot → absolute index 2.
  order_s = {1, 0};
  correct_order(order_s.data(), eg, artifact);
  CHECK(order_s.at(0) == 2);
}

TEST_CASE(
    "correct_order rejects truncated disk shard orders without rewriting") {
  const auto directory = make_temp_directory();
  const auto order_file = directory / "order.bin";
  const std::array<char, sizeof(uint32_t) + 1> truncated_bytes = {
      '\0', '\0', '\0', '\0', '\x7f',
  };
  {
    std::ofstream output(order_file, std::ios::binary);
    REQUIRE(output.is_open());
    output.write(truncated_bytes.data(),
                 static_cast<std::streamsize>(truncated_bytes.size()));
    REQUIRE(output.good());
  }

  CHECK_THROWS_AS(adjust_one_disk_shard_order(order_file), std::runtime_error);
  CHECK(read_file_bytes(order_file) ==
        std::vector<char>(truncated_bytes.begin(), truncated_bytes.end()));
  std::error_code ec;
  std::filesystem::remove_all(directory, ec);
  CHECK_FALSE(ec);
}

TEST_CASE("correct_order preserves disk shard orders when staged write fails") {
  const auto directory = make_temp_directory();
  const auto order_file = directory / "order.bin";
  const uint32_t original_order = 0;
  std::array<char, sizeof(uint32_t)> original_bytes{};
  std::memcpy(original_bytes.data(), &original_order, original_bytes.size());
  {
    std::ofstream output(order_file, std::ios::binary);
    REQUIRE(output.is_open());
    output.write(original_bytes.data(),
                 static_cast<std::streamsize>(original_bytes.size()));
    REQUIRE(output.good());
  }
  const auto original_file_bytes = read_file_bytes(order_file);

  {
    const test_support::ScopedEnvVar failure({
        .name = kFailurePointName,
        .value = "order-file-write",
        .windows_sync = test_support::WindowsEnvironmentSync::crt_only,
    });
    CHECK_THROWS_AS(adjust_one_disk_shard_order(order_file),
                    std::runtime_error);
  }
  CHECK(read_file_bytes(order_file) == original_file_bytes);
  std::error_code ec;
  std::filesystem::remove_all(directory, ec);
  CHECK_FALSE(ec);
}

TEST_CASE("correct_order replaces a disk shard order after a complete write") {
  const auto directory = make_temp_directory();
  const uint32_t original_order = 0;
  std::array<char, sizeof(uint32_t)> original_bytes{};
  std::memcpy(original_bytes.data(), &original_order, original_bytes.size());
  const auto order_file = directory / "order.bin";
  {
    std::ofstream output(order_file, std::ios::binary);
    REQUIRE(output.is_open());
    output.write(original_bytes.data(),
                 static_cast<std::streamsize>(original_bytes.size()));
    REQUIRE(output.good());
  }

  adjust_one_disk_shard_order(order_file);

  const auto updated_bytes = read_file_bytes(order_file);
  REQUIRE(updated_bytes.size() == sizeof(uint32_t));
  uint32_t updated_order = 0;
  std::memcpy(&updated_order, updated_bytes.data(), sizeof(updated_order));
  CHECK(updated_order == 1);
  std::error_code ec;
  std::filesystem::remove_all(directory, ec);
  CHECK_FALSE(ec);
}

TEST_CASE("writecontig bounds-checks before indexing ref") {
  constexpr std::size_t kOvershootReadLength = 5;
  const encoder_global eg{};
  encoded_metadata_buffer metadata;
  uint64_t abs_pos = 0;
  const std::string ref = "ACGT";

  std::list<contig_reads> overshoot = {
      contig_reads{
          .read = "ACGTA",
          .pos = 1,
          .RC = 'd',
          .order = 0,
          .read_length = kOvershootReadLength,
      },
  };
  CHECK_THROWS_AS(writecontig(ref, overshoot, metadata, eg, abs_pos),
                  std::runtime_error);

  abs_pos = 0;
  metadata = {};
  std::list<contig_reads> negative = {
      contig_reads{
          .read = "AC",
          .pos = -1,
          .RC = 'd',
          .order = 0,
          .read_length = 2,
      },
  };
  CHECK_THROWS_AS(writecontig(ref, negative, metadata, eg, abs_pos),
                  std::runtime_error);

  abs_pos = 0;
  metadata = {};
  std::list<contig_reads> ok = {
      contig_reads{
          .read = "ACGT",
          .pos = 0,
          .RC = 'd',
          .order = 0,
          .read_length = 4,
      },
  };
  writecontig(ref, ok, metadata, eg, abs_pos);
  CHECK(abs_pos == 4);
  CHECK(metadata.position_entries.size() == 1);
  CHECK(metadata.position_entries.at(0) == 0);
}

TEST_CASE("writecontig rejects unsupported noise substitutions") {
  const encoder_global eg{};
  // Leave enc_noise unset so A->C has no code.
  encoded_metadata_buffer metadata;
  uint64_t abs_pos = 0;
  const std::string ref = "ACGT";
  std::list<contig_reads> mismatch = {
      contig_reads{
          .read = "CCGT",
          .pos = 0,
          .RC = 'd',
          .order = 0,
          .read_length = 4,
      },
  };
  CHECK_THROWS_AS(writecontig(ref, mismatch, metadata, eg, abs_pos),
                  std::runtime_error);
}

TEST_CASE("writecontig encodes uppercase noise for lowercase read bases") {
  encoder_global eg{};
  eg.enc_noise.at(static_cast<uint8_t>('A')).at(static_cast<uint8_t>('C')) =
      '0';
  encoded_metadata_buffer metadata;
  uint64_t abs_pos = 0;
  const std::string ref = "ACGT";
  std::list<contig_reads> mismatch = {
      contig_reads{
          .read = "cCGT",
          .pos = 0,
          .RC = 'd',
          .order = 0,
          .read_length = 4,
      },
  };
  writecontig(ref, mismatch, metadata, eg, abs_pos);
  REQUIRE(metadata.noise_serialized.size() >= 2);
  CHECK(metadata.noise_serialized.at(0) == '0');
  CHECK(metadata.noise_serialized.back() == '\n');
}

TEST_CASE("initialize_encoder_dict_ranges clamps ultra-short max_readlen") {
  std::array<bbhashdict, NUM_DICT_ENCODER> dict{};
  initialize_encoder_dict_ranges(dict, 1);
  CHECK(dict.at(0).start == 0);
  CHECK(dict.at(0).end == 0);
  CHECK(dict.at(1).start == 0);
  CHECK(dict.at(1).end == 0);
  CHECK(dict.at(1).start <= dict.at(1).end);

  CHECK_THROWS_AS(initialize_encoder_dict_ranges(dict, 0), std::runtime_error);
}
