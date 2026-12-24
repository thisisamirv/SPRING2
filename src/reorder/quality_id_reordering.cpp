// pipeline TUs enable-all remainder DNA/archive I/O / pipeline TUs Reorders and
// compresses quality-value and identifier streams so they align with Spring's
// reordered read layout before archive packaging.

#include "quality_id_reordering.h"
#include "bounded_access.h"
#include "core_utils.h"
#include "interrupt.h"
#include "io_utils.h"
#include "params.h"
#include "progress.h"
#include "resource/disk_manager.h"
#include "stream_reordering.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {

namespace {

constexpr uint32_t kInterruptionCheckMask = 0xfffU;

struct batch_record {
  uint32_t relative_position;
  uint32_t string_length;
};

} // namespace

namespace quality_id_detail {

auto compute_batch_size(const uint32_t num_reads,
                        const uint32_t num_reads_per_block) -> uint32_t {
  if (num_reads == 0 || num_reads_per_block == 0) {
    return 0;
  }
  return (1 + ((num_reads - 1) / num_reads_per_block)) * num_reads_per_block;
}

void load_partitioned_batch_from_bytes(
    const std::string &batch_bytes, const uint32_t reads_in_batch,
    std::vector<std::string> &reordered_strings) {
  std::size_t cursor = 0;
  const std::size_t end = batch_bytes.size();
  while (cursor < end) {
    if (end - cursor < sizeof(batch_record)) {
      throw std::runtime_error(
          "Corruption in partitioned batch: truncated batch_record header.");
    }
    batch_record record{};
    std::memcpy(&record, spring::offset_data(batch_bytes, cursor),
                sizeof(batch_record));
    cursor += sizeof(batch_record);
    if (record.relative_position >= reordered_strings.size()) {
      throw std::runtime_error(
          "Corruption in partitioned batch: relative_position " +
          std::to_string(record.relative_position) +
          " exceeds batch capacity " +
          std::to_string(reordered_strings.size()));
    }
    if (end - cursor < record.string_length) {
      throw std::runtime_error(
          "Corruption in partitioned batch: truncated string payload.");
    }
    reordered_strings.at(record.relative_position)
        .assign(spring::offset_data(batch_bytes, cursor), record.string_length);
    cursor += record.string_length;
  }

  for (uint32_t read_index = reads_in_batch;
       read_index < reordered_strings.size(); read_index++) {
    reordered_strings.at(read_index).clear();
  }
}

void generate_order_pe(const std::vector<uint32_t> &read_order_entries,
                       std::vector<uint32_t> &reordered_positions,
                       const uint32_t num_reads) {
  const uint32_t spot_count = num_reads / 2;
  constexpr uint32_t kUnfilled = std::numeric_limits<uint32_t>::max();
  std::ranges::fill(reordered_positions, kUnfilled);
  uint32_t corrected = 0;

  for (const uint32_t orig_spot : read_order_entries) {
    if (orig_spot < spot_count) {
      if (reordered_positions.at(orig_spot) != kUnfilled) {
        throw std::runtime_error(
            "Corruption in read order stream: duplicate R1 spot " +
            std::to_string(orig_spot));
      }
      reordered_positions.at(orig_spot) = corrected++;
    }
    if (corrected >= spot_count) {
      break;
    }
  }
  if (corrected != spot_count) {
    throw std::runtime_error(
        "Corruption in read order stream: incomplete PE quality/id "
        "permutation (filled " +
        std::to_string(corrected) + " of " + std::to_string(spot_count) + ")");
  }
}

void generate_order_se(const std::vector<uint32_t> &read_order_entries,
                       std::vector<uint32_t> &reordered_positions,
                       const uint32_t num_reads) {
  constexpr uint32_t kUnfilled = std::numeric_limits<uint32_t>::max();
  std::ranges::fill(reordered_positions, kUnfilled);
  uint32_t corrected = 0;
  for (const uint32_t orig_pos : read_order_entries) {
    if (orig_pos < num_reads) {
      if (reordered_positions.at(orig_pos) != kUnfilled) {
        throw std::runtime_error(
            "Corruption in read order stream: duplicate SE position " +
            std::to_string(orig_pos));
      }
      reordered_positions.at(orig_pos) = corrected++;
    }
    if (corrected >= num_reads) {
      break;
    }
  }
  if (corrected != num_reads) {
    throw std::runtime_error(
        "Corruption in read order stream: incomplete SE quality/id "
        "permutation (filled " +
        std::to_string(corrected) + " of " + std::to_string(num_reads) + ")");
  }
}

} // namespace quality_id_detail

namespace {

enum class reorder_compress_mode : uint8_t {
  quality,
  id,
};

using quality_id_detail::compute_batch_size;
using quality_id_detail::generate_order_pe;
using quality_id_detail::generate_order_se;
using quality_id_detail::load_partitioned_batch_from_bytes;

struct batch_range {
  uint32_t begin;
  uint32_t end;
};

// Fraction of the compression memory budget this stage may hold in RAM while
// partitioning quality/id records into reorder batches.
enum class worker_threads : int {};

constexpr double kSideStreamBufferBudgetFraction = 0.4;
// Fallback cap when no memory budget is supplied.
constexpr uint64_t kDefaultSideStreamBufferCapBytes = 4ULL * 1024 * 1024 * 1024;

auto binary_open_mode(const std::ios::openmode extra) -> std::ios::openmode {
  return static_cast<std::ios::openmode>(
      static_cast<unsigned>(std::ios::binary) | static_cast<unsigned>(extra));
}

auto packed_tail_length(const uint16_t info) -> uint32_t {
  return static_cast<uint32_t>(info) >> 1U;
}

auto packed_overlap(const uint8_t info) -> uint32_t {
  return static_cast<uint32_t>(info) >> 1U;
}

void add_archive_member(std::unordered_map<std::string, std::string> &members,
                        const std::string &path,
                        const std::vector<char> &bytes) {
  members[path] = std::string(bytes.begin(), bytes.end());
}

auto block_file_path(const std::string &base_path, const uint64_t block_num)
    -> std::string {
  return base_path + "." + std::to_string(block_num);
}

auto reads_per_file(const uint32_t num_reads, const bool paired_end)
    -> uint32_t {
  return paired_end ? num_reads / 2 : num_reads;
}

auto batch_read_range(const uint32_t batch_index, const uint32_t batch_size,
                      const uint32_t total_reads) -> batch_range {
  const uint32_t batch_begin = batch_index * batch_size;
  const uint32_t batch_end = std::min(batch_begin + batch_size, total_reads);
  return {.begin = batch_begin, .end = batch_end};
}

auto block_read_count(const uint64_t block_begin, const uint64_t block_end)
    -> uint32_t {
  return static_cast<uint32_t>(block_end - block_begin);
}

auto batch_count_for_reads(const uint32_t total_reads,
                           const uint32_t batch_size) -> uint32_t {
  if (batch_size == 0) {
    return 0;
  }
  return (total_reads + batch_size - 1) / batch_size;
}

void reset_directory(const std::string &path) {
  std::error_code remove_ec;
  std::filesystem::remove_all(path, remove_ec);
  if (remove_ec) {
    throw std::runtime_error("Failed to clear scratch directory '" + path +
                             "': " + remove_ec.message());
  }

  std::error_code create_ec;
  std::filesystem::create_directories(path, create_ec);
  if (create_ec) {
    throw std::runtime_error("Failed to create scratch directory '" + path +
                             "': " + create_ec.message());
  }
}

auto read_binary_file(const std::string &path) -> std::string {
  std::ifstream const input(path, std::ios::binary);
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open side-stream file '" + path + "'.");
  }

  std::ostringstream output(std::ios::binary);
  output << input.rdbuf();
  if (input.bad()) {
    throw std::runtime_error("Failed to read side-stream file '" + path + "'.");
  }
  return output.str();
}

auto scratch_batch_path(const std::string &root_dir,
                        const std::string &input_path,
                        const uint32_t batch_index) -> std::string {
  return (std::filesystem::path(root_dir) /
          (input_path + ".batch." + std::to_string(batch_index) + ".bin"))
      .string();
}

void append_buffer_to_scratch(const std::filesystem::path &path,
                              std::span<const char> bytes) {
  std::ofstream output(path, binary_open_mode(std::ios::app));
  if (!output.is_open()) {
    throw std::runtime_error("Failed to open scratch batch file '" +
                             path.string() + "'.");
  }
  write_disk_bytes(output, path, {bytes.data(), bytes.size()});
}

void partition_reordered_batches_from_buffer(
    const std::string &input_path,
    const std::vector<uint32_t> &reordered_positions,
    const std::string &input_bytes, const uint32_t batch_size,
    std::vector<std::string> &batch_buffers) {
  if (batch_size == 0) {
    throw std::runtime_error(
        "Internal error: quality/id reorder batch_size is zero for " +
        input_path);
  }
  const uint32_t num_batches = batch_count_for_reads(
      static_cast<uint32_t>(reordered_positions.size()), batch_size);
  SPRING_LOG_DEBUG("block_id=reorder-partition, Partitioning reordered stream "
                   "from memory: path=" +
                   input_path +
                   ", reads=" + std::to_string(reordered_positions.size()) +
                   ", batch_size=" + std::to_string(batch_size) +
                   ", num_batches=" + std::to_string(num_batches));
  batch_buffers.resize(num_batches);

  size_t cursor = 0;
  uint32_t read_index = 0;
  while (cursor <= input_bytes.size() &&
         read_index < reordered_positions.size()) {
    const size_t line_end = input_bytes.find('\n', cursor);
    const size_t value_end =
        (line_end == std::string::npos) ? input_bytes.size() : line_end;
    const bool has_trailing_cr =
        value_end > cursor && input_bytes.at(value_end - 1) == '\r';
    const size_t current_length =
        value_end - cursor - (has_trailing_cr ? 1U : 0U);
    std::string const current_string =
        input_bytes.substr(cursor, current_length);

    const uint32_t reordered_position = reordered_positions.at(read_index);
    const uint32_t batch_index = reordered_position / batch_size;
    batch_record record{
        .relative_position = reordered_position % batch_size,
        .string_length = static_cast<uint32_t>(current_string.size()),
    };
    batch_buffers.at(batch_index)
        .append(byte_ptr(&record), sizeof(batch_record));
    batch_buffers.at(batch_index).append(current_string);

    read_index++;
    if (line_end == std::string::npos) {
      cursor = input_bytes.size() + 1;
    } else {
      cursor = line_end + 1;
    }
  }

  if (read_index != reordered_positions.size()) {
    throw std::runtime_error(
        "Side-stream line count does not match expected read count for " +
        input_path);
  }
}

void partition_reordered_batches_from_file(
    const std::string &input_path, const std::string &source_path,
    const std::vector<uint32_t> &reordered_positions, const uint32_t batch_size,
    const std::string &scratch_root_dir, const uint64_t memory_budget_bytes,
    std::vector<std::string> &batch_paths,
    std::vector<std::string> &batch_buffers, bool &spilled_any) {
  if (batch_size == 0) {
    throw std::runtime_error(
        "Internal error: quality/id reorder batch_size is zero for " +
        input_path);
  }
  const uint32_t num_batches = batch_count_for_reads(
      static_cast<uint32_t>(reordered_positions.size()), batch_size);
  SPRING_LOG_DEBUG("block_id=reorder-partition, Partitioning reordered stream "
                   "from file: path=" +
                   input_path +
                   ", reads=" + std::to_string(reordered_positions.size()) +
                   ", batch_size=" + std::to_string(batch_size) +
                   ", num_batches=" + std::to_string(num_batches));

  batch_paths.resize(num_batches);
  batch_buffers.resize(num_batches);
  for (uint32_t batch_index = 0; batch_index < num_batches; ++batch_index) {
    batch_paths.at(batch_index) =
        scratch_batch_path(scratch_root_dir, input_path, batch_index);
  }

  spilled_any = false;
  uint64_t buffered_bytes = 0;
  const uint64_t scatter_cap_bytes =
      memory_budget_bytes > 0
          ? std::max<uint64_t>(1, static_cast<uint64_t>(
                                      static_cast<double>(memory_budget_bytes) *
                                      kSideStreamBufferBudgetFraction))
          : kDefaultSideStreamBufferCapBytes;

  const auto flush_batch_buffers = [&]() -> void {
    if (!spilled_any) {
      reset_directory(scratch_root_dir);
      spilled_any = true;
    }
    for (uint32_t batch_index = 0; batch_index < num_batches; ++batch_index) {
      std::string &batch_bytes = batch_buffers.at(batch_index);
      if (batch_bytes.empty()) {
        continue;
      }
      append_buffer_to_scratch(batch_paths.at(batch_index), batch_bytes);
      batch_bytes.clear();
    }
    buffered_bytes = 0;
  };

  std::ifstream input(source_path, std::ios::binary);
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open side-stream source '" +
                             source_path + "'.");
  }

  std::string current_string;
  uint32_t read_index = 0;
  while (std::getline(input, current_string)) {
    if (!current_string.empty() && current_string.back() == '\r') {
      current_string.pop_back();
    }
    if (read_index >= reordered_positions.size()) {
      throw std::runtime_error(
          "Side-stream line count exceeds expected read count for " +
          input_path);
    }

    const uint32_t reordered_position = reordered_positions.at(read_index);
    const uint32_t batch_index = reordered_position / batch_size;
    batch_record record{
        .relative_position = reordered_position % batch_size,
        .string_length = static_cast<uint32_t>(current_string.size()),
    };

    std::string &batch_bytes = batch_buffers.at(batch_index);
    batch_bytes.append(byte_ptr(&record), sizeof(batch_record));
    batch_bytes.append(current_string);
    buffered_bytes +=
        static_cast<uint64_t>(sizeof(batch_record) + current_string.size());

    if (buffered_bytes >= scatter_cap_bytes) {
      flush_batch_buffers();
    }

    ++read_index;
  }

  if (input.bad()) {
    throw std::runtime_error("Failed reading side-stream source '" +
                             source_path + "'.");
  }

  if (read_index != reordered_positions.size()) {
    throw std::runtime_error(
        "Side-stream line count does not match expected read count for " +
        input_path);
  }

  // Flush any buffered tail if this stream crossed the spill threshold.
  if (spilled_any && buffered_bytes > 0) {
    flush_batch_buffers();
  }

  SPRING_LOG_DEBUG(
      "block_id=reorder-partition, Partition complete: path=" + input_path +
      ", spilled=" + std::string(spilled_any ? "true" : "false") +
      ", scatter_cap_bytes=" + std::to_string(scatter_cap_bytes));
}

void load_partitioned_batch_from_file(
    const std::string &batch_path, const uint32_t reads_in_batch,
    std::vector<std::string> &reordered_strings) {
  load_partitioned_batch_from_bytes(read_binary_file(batch_path),
                                    reads_in_batch, reordered_strings);
}

void compress_block_batch(
    const std::string &input_path, const reorder_compress_mode mode,
    const int num_threads, compression_params &cp,
    std::vector<std::string> &reordered_strings, const batch_range &batch,
    const uint32_t num_reads_per_block,
    std::vector<std::vector<char>> &block_outputs,
    std::vector<std::vector<char>> *id_block_outputs = nullptr) {
  const char *mode_name =
      (mode == reorder_compress_mode::id) ? "id" : "quality";
  SPRING_LOG_DEBUG(
      "block_id=reorder-batch-compress, Compressing batch blocks: mode=" +
      std::string(mode_name) + ", input=" + input_path + ", begin=" +
      std::to_string(batch.begin) + ", end=" + std::to_string(batch.end) +
      ", reads_per_block=" + std::to_string(num_reads_per_block));
  const uint64_t batch_size = batch.end - batch.begin;
  const uint64_t num_blocks_in_batch =
      (batch_size == 0)
          ? 0
          : (batch_size + static_cast<uint64_t>(num_reads_per_block) - 1) /
                static_cast<uint64_t>(num_reads_per_block);
  const uint64_t block_offset = batch.begin / num_reads_per_block;

  std::vector<std::string> block_errors(
      static_cast<size_t>(num_blocks_in_batch));
  std::vector<size_t> id_block_sizes(static_cast<size_t>(num_blocks_in_batch),
                                     0);

  parallel_for(
      0, static_cast<int64_t>(num_blocks_in_batch), num_threads,
      [&](int64_t block_index_i) -> void {
        try {
          const auto block_index = static_cast<uint64_t>(block_index_i);
          const auto block_slot = static_cast<std::size_t>(block_index);
          std::vector<uint32_t> read_lengths(
              static_cast<std::size_t>(num_reads_per_block));

          const uint64_t block_begin = block_index * num_reads_per_block;
          uint64_t block_end = (block_index + 1) * num_reads_per_block;
          block_end = std::min(block_end, batch_size);

          const uint32_t reads_in_block =
              block_read_count(block_begin, block_end);
          const uint64_t global_block_idx = block_offset + block_index;
          const std::span<std::string> block_strings =
              std::span<std::string>(reordered_strings)
                  .subspan(static_cast<std::size_t>(block_begin),
                           reads_in_block);

          if (mode == reorder_compress_mode::id) {
            std::vector<char> compressed =
                compress_id_block_bytes(block_strings.data(), reads_in_block);
            if (id_block_outputs != nullptr) {
              id_block_outputs->at(block_slot) = std::move(compressed);
              id_block_sizes.at(block_slot) =
                  id_block_outputs->at(block_slot).size();
            } else {
              block_outputs.at(block_slot) = std::move(compressed);
              id_block_sizes.at(block_slot) =
                  block_outputs.at(block_slot).size();
            }
            if (global_block_idx >=
                compression_params::ReadMetadata::kFileLenThrSize) {
              throw std::runtime_error(
                  std::string("Exceeded maximum supported block count (") +
                  std::to_string(
                      compression_params::ReadMetadata::kFileLenThrSize) +
                  "). Increase array size in util.h.");
            }
            SPRING_LOG_DEBUG(
                "block_id=id-block-" + std::to_string(global_block_idx) +
                ", Compressed id block=" + std::to_string(global_block_idx) +
                ", reads=" + std::to_string(reads_in_block) +
                ", bytes=" + std::to_string(id_block_sizes.at(block_slot)));
          } else {
            for (uint64_t read_offset = 0; read_offset < reads_in_block;
                 read_offset++) {
              read_lengths.at(static_cast<std::size_t>(read_offset)) =
                  static_cast<uint32_t>(
                      spring::at(block_strings,
                                 static_cast<std::size_t>(read_offset))
                          .size());
            }
            block_outputs.at(block_slot) = bsc_str_array_compress_bytes(
                block_strings.data(), reads_in_block, read_lengths.data());
            SPRING_LOG_DEBUG("block_id=quality-block-" +
                             std::to_string(global_block_idx) +
                             ", Compressed quality block=" +
                             std::to_string(global_block_idx) +
                             ", reads=" + std::to_string(reads_in_block));
          }
        } catch (const std::exception &ex) {
          block_errors.at(static_cast<std::size_t>(block_index_i)) = ex.what();
        } catch (...) {
          block_errors.at(static_cast<std::size_t>(block_index_i)) =
              "unknown quality/id compress failure";
        }
      });

  {
    std::string compress_errors;
    for (const std::string &error_msg : block_errors) {
      if (error_msg.empty()) {
        continue;
      }
      if (!compress_errors.empty()) {
        compress_errors.push_back('\n');
      }
      compress_errors += error_msg;
    }
    if (!compress_errors.empty()) {
      throw std::runtime_error(compress_errors);
    }
  }

  if (mode == reorder_compress_mode::id) {
    for (uint64_t block_index = 0; block_index < num_blocks_in_batch;
         ++block_index) {
      const uint64_t global_block_idx = block_offset + block_index;
      spring::at(cp.read_info.file_len_id_thr,
                 static_cast<std::size_t>(global_block_idx)) =
          id_block_sizes.at(static_cast<size_t>(block_index));
    }
  }
}

auto should_process_stream(const int stream_index, const bool paired_end,
                           const bool skip_second_stream) -> bool {
  if (!paired_end && stream_index == 1) {
    return false;
  }
  if (skip_second_stream && stream_index == 1) {
    return false;
  }
  return true;
}

void generate_order_pe_from_file(const std::string &read_order_entries_path,
                                 std::vector<uint32_t> &reordered_positions,
                                 const uint32_t num_reads) {
  const uint32_t spot_count = num_reads / 2;
  constexpr uint32_t kUnfilled = std::numeric_limits<uint32_t>::max();
  std::ranges::fill(reordered_positions, kUnfilled);
  uint32_t corrected = 0;
  std::ifstream input(read_order_entries_path, std::ios::binary);
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open read-order stream '" +
                             read_order_entries_path + "'.");
  }

  for (uint32_t entry_index = 0; entry_index < num_reads; ++entry_index) {
    uint32_t orig_spot = 0;
    input.read(byte_ptr(&orig_spot), sizeof(uint32_t));
    if (!input) {
      throw std::runtime_error(
          "Corruption in read order stream: entry count does not match reads.");
    }
    if (orig_spot < spot_count) {
      if (reordered_positions.at(orig_spot) != kUnfilled) {
        throw std::runtime_error(
            "Corruption in read order stream: duplicate R1 spot " +
            std::to_string(orig_spot));
      }
      reordered_positions.at(orig_spot) = corrected++;
    }
    if (corrected >= spot_count) {
      break;
    }
  }
  if (corrected != spot_count) {
    throw std::runtime_error(
        "Corruption in read order stream: incomplete PE quality/id "
        "permutation (filled " +
        std::to_string(corrected) + " of " + std::to_string(spot_count) + ")");
  }
}

void generate_order_se_from_file(const std::string &read_order_entries_path,
                                 std::vector<uint32_t> &reordered_positions,
                                 const uint32_t num_reads) {
  constexpr uint32_t kUnfilled = std::numeric_limits<uint32_t>::max();
  std::ranges::fill(reordered_positions, kUnfilled);
  uint32_t corrected = 0;
  std::ifstream input(read_order_entries_path, std::ios::binary);
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open read-order stream '" +
                             read_order_entries_path + "'.");
  }

  for (uint32_t entry_index = 0; entry_index < num_reads; ++entry_index) {
    uint32_t orig_pos = 0;
    input.read(byte_ptr(&orig_pos), sizeof(uint32_t));
    if (!input) {
      throw std::runtime_error(
          "Corruption in read order stream: entry count does not match reads.");
    }
    if (orig_pos < num_reads) {
      if (reordered_positions.at(orig_pos) != kUnfilled) {
        throw std::runtime_error(
            "Corruption in read order stream: duplicate SE position " +
            std::to_string(orig_pos));
      }
      reordered_positions.at(orig_pos) = corrected++;
    }
    if (corrected >= num_reads) {
      break;
    }
  }
  if (corrected != num_reads) {
    throw std::runtime_error(
        "Corruption in read order stream: incomplete SE quality/id "
        "permutation (filled " +
        std::to_string(corrected) + " of " + std::to_string(num_reads) + ")");
  }
}

void reorder_compress_from_buffer(
    const std::string &input_path, const uint32_t num_reads_per_file,
    const std::string &input_bytes, const worker_threads num_thr,
    const uint32_t num_reads_per_block,
    std::vector<std::string> &reordered_strings, const uint32_t batch_size,
    const std::vector<uint32_t> &reordered_positions,
    const reorder_compress_mode mode, compression_params &cp,
    std::unordered_map<std::string, std::string> &archive_members,
    std::vector<char> *merged_id_block_bytes = nullptr) {
  std::vector<std::string> batch_buffers;
  partition_reordered_batches_from_buffer(
      input_path, reordered_positions, input_bytes, batch_size, batch_buffers);
  SPRING_LOG_DEBUG("block_id=reorder-stream, Reorder/compress stream start "
                   "from memory: path=" +
                   input_path +
                   ", total_reads=" + std::to_string(num_reads_per_file) +
                   ", batches=" + std::to_string(batch_buffers.size()));

  for (uint32_t batch_index = 0;; batch_index++) {
    const batch_range batch =
        batch_read_range(batch_index, batch_size, num_reads_per_file);
    if (batch.begin >= batch.end) {
      break;
    }

    const uint32_t blocks_in_batch =
        (batch.end - batch.begin + num_reads_per_block - 1) /
        num_reads_per_block;
    load_partitioned_batch_from_bytes(batch_buffers.at(batch_index),
                                      batch.end - batch.begin,
                                      reordered_strings);
    std::vector<std::vector<char>> batch_block_outputs(blocks_in_batch);
    std::vector<std::vector<char>> batch_id_block_outputs;
    if (merged_id_block_bytes != nullptr && mode == reorder_compress_mode::id) {
      batch_id_block_outputs.resize(blocks_in_batch);
    }
    compress_block_batch(
        input_path, mode, static_cast<int>(num_thr), cp, reordered_strings,
        batch, num_reads_per_block, batch_block_outputs,
        batch_id_block_outputs.empty() ? nullptr : &batch_id_block_outputs);
    const uint64_t block_offset = batch.begin / num_reads_per_block;
    for (uint32_t block_index = 0; block_index < blocks_in_batch;
         ++block_index) {
      if (!batch_block_outputs.at(block_index).empty()) {
        add_archive_member(
            archive_members,
            block_file_path(input_path, block_offset + block_index),
            batch_block_outputs.at(block_index));
      }
    }
    if (!batch_id_block_outputs.empty()) {
      for (std::vector<char> &block_bytes : batch_id_block_outputs) {
        merged_id_block_bytes->insert(merged_id_block_bytes->end(),
                                      block_bytes.begin(), block_bytes.end());
      }
    }
    batch_buffers.at(batch_index).clear();
    batch_buffers.at(batch_index).shrink_to_fit();
    SPRING_LOG_DEBUG("block_id=reorder-batch-" + std::to_string(batch_index) +
                     ", Reorder/compress batch done: path=" + input_path +
                     ", batch_index=" + std::to_string(batch_index) +
                     ", begin=" + std::to_string(batch.begin) +
                     ", end=" + std::to_string(batch.end));
  }
}

void reorder_compress_from_file(
    const std::string &input_path, const uint32_t num_reads_per_file,
    const std::string &source_path, const worker_threads num_thr,
    const uint32_t num_reads_per_block,
    std::vector<std::string> &reordered_strings, const uint32_t batch_size,
    const std::vector<uint32_t> &reordered_positions,
    const reorder_compress_mode mode, compression_params &cp,
    std::unordered_map<std::string, std::string> &archive_members,
    std::vector<char> *merged_id_block_bytes = nullptr,
    const uint64_t memory_budget_bytes = 0) {
  const std::string scratch_root_dir =
      (std::filesystem::path(source_path).parent_path() /
       (input_path + ".partition"))
          .string();
  std::vector<std::string> batch_paths;
  std::vector<std::string> batch_buffers;
  bool spilled_any = false;
  partition_reordered_batches_from_file(
      input_path, source_path, reordered_positions, batch_size,
      scratch_root_dir, memory_budget_bytes, batch_paths, batch_buffers,
      spilled_any);
  SPRING_LOG_DEBUG("block_id=reorder-stream, Reorder/compress stream start "
                   "from file: path=" +
                   input_path +
                   ", total_reads=" + std::to_string(num_reads_per_file) +
                   ", batches=" + std::to_string(batch_paths.size()) +
                   ", spilled=" + std::string(spilled_any ? "true" : "false"));

  for (uint32_t batch_index = 0;; ++batch_index) {
    const batch_range batch =
        batch_read_range(batch_index, batch_size, num_reads_per_file);
    if (batch.begin >= batch.end) {
      break;
    }

    const uint32_t blocks_in_batch =
        (batch.end - batch.begin + num_reads_per_block - 1) /
        num_reads_per_block;
    if (spilled_any) {
      load_partitioned_batch_from_file(batch_paths.at(batch_index),
                                       batch.end - batch.begin,
                                       reordered_strings);
    } else {
      load_partitioned_batch_from_bytes(batch_buffers.at(batch_index),
                                        batch.end - batch.begin,
                                        reordered_strings);
    }
    std::vector<std::vector<char>> batch_block_outputs(blocks_in_batch);
    std::vector<std::vector<char>> batch_id_block_outputs;
    if (merged_id_block_bytes != nullptr && mode == reorder_compress_mode::id) {
      batch_id_block_outputs.resize(blocks_in_batch);
    }
    compress_block_batch(
        input_path, mode, static_cast<int>(num_thr), cp, reordered_strings,
        batch, num_reads_per_block, batch_block_outputs,
        batch_id_block_outputs.empty() ? nullptr : &batch_id_block_outputs);
    const uint64_t block_offset = batch.begin / num_reads_per_block;
    for (uint32_t block_index = 0; block_index < blocks_in_batch;
         ++block_index) {
      if (!batch_block_outputs.at(block_index).empty()) {
        add_archive_member(
            archive_members,
            block_file_path(input_path, block_offset + block_index),
            batch_block_outputs.at(block_index));
      }
    }
    if (!batch_id_block_outputs.empty()) {
      for (std::vector<char> &block_bytes : batch_id_block_outputs) {
        merged_id_block_bytes->insert(merged_id_block_bytes->end(),
                                      block_bytes.begin(), block_bytes.end());
      }
    }
    if (spilled_any) {
      std::error_code remove_ec;
      std::filesystem::remove(batch_paths.at(batch_index), remove_ec);
    } else {
      batch_buffers.at(batch_index).clear();
      batch_buffers.at(batch_index).shrink_to_fit();
    }
    SPRING_LOG_DEBUG("block_id=reorder-batch-" + std::to_string(batch_index) +
                     ", Reorder/compress batch done: path=" + input_path +
                     ", batch_index=" + std::to_string(batch_index) +
                     ", begin=" + std::to_string(batch.begin) +
                     ", end=" + std::to_string(batch.end));
  }

  std::error_code cleanup_ec;
  std::filesystem::remove_all(scratch_root_dir, cleanup_ec);
}

void reorder_cb_prefixes(
    const std::string &sequence, const std::string &quality,
    const std::vector<uint32_t> &reordered_positions,
    const compression_params &cp,
    std::unordered_map<std::string, std::string> &archive_members) {
  const size_t width = cp.encoding.cb_prefix_len;
  const size_t size = reordered_positions.size() * width;
  if (width == 0 || sequence.size() != size ||
      (cp.encoding.preserve_quality && quality.size() != size)) {
    throw std::runtime_error("Invalid sc-RNA barcode prefix side streams");
  }
  const auto reorder = [&](const std::string &input) {
    std::vector<char> result(size);
    const std::span<const char> input_span(input.data(), input.size());
    const std::span<char> result_span(result);
    for (size_t i = 0; i < reordered_positions.size(); ++i) {
      if ((i & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      const size_t source_offset = i * width;
      const size_t destination_offset = reordered_positions.at(i) * width;
      std::ranges::copy(input_span.subspan(source_offset, width),
                        result_span.subspan(destination_offset, width).begin());
    }
    throw_if_interrupted();
    std::vector<char> compressed = bsc_compress_bytes(result);
    throw_if_interrupted();
    return compressed;
  };
  add_archive_member(archive_members, "cb_prefix.dna.bsc", reorder(sequence));
  if (cp.encoding.preserve_quality) {
    add_archive_member(archive_members, "cb_prefix.qual.bsc", reorder(quality));
  }
}

void reorder_poly_at_tails(
    const std::array<std::string, 2> &raw_tail_streams,
    const std::vector<uint32_t> &reordered_positions, const uint32_t num_reads,
    const bool paired_end,
    std::unordered_map<std::string, std::string> &archive_members) {
  for (int stream_index = 0; stream_index < 2; stream_index++) {
    if (stream_index == 1 && !paired_end) {
      continue;
    }
    const std::string tail_path =
        "tail_" + std::to_string(stream_index + 1) + ".bin";
    const std::string &raw_tails =
        raw_tail_streams.at(static_cast<std::size_t>(stream_index));
    if (raw_tails.empty()) {
      continue;
    }

    const uint32_t file_read_count = reads_per_file(num_reads, paired_end);
    struct TailRecord {
      uint16_t info = 0;
      std::string qual;
    };
    std::vector<TailRecord> tails(file_read_count);
    size_t tail_cursor = 0;
    for (uint32_t read_index = 0; read_index < file_read_count; read_index++) {
      if ((read_index & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      uint16_t info = 0;
      if (tail_cursor + sizeof(uint16_t) > raw_tails.size()) {
        throw std::runtime_error("Truncated poly-A/T tail stream: " +
                                 tail_path);
      }
      std::memcpy(&info, spring::offset_data(raw_tails, tail_cursor),
                  sizeof(uint16_t));
      tail_cursor += sizeof(uint16_t);
      tails.at(read_index).info = info;
      const uint32_t tail_len = packed_tail_length(info);
      if (tail_len > 0) {
        if (tail_cursor + tail_len > raw_tails.size()) {
          throw std::runtime_error("Truncated poly-A/T tail payload: " +
                                   tail_path);
        }
        tails.at(read_index)
            .qual.assign(spring::offset_data(raw_tails, tail_cursor), tail_len);
        tail_cursor += tail_len;
      }
    }

    std::vector<TailRecord> reordered_tails(file_read_count);
    for (uint32_t read_index = 0; read_index < file_read_count; read_index++) {
      if ((read_index & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      reordered_tails.at(reordered_positions.at(read_index)) =
          std::move(tails.at(read_index));
    }

    std::string tail_bytes;
    tail_bytes.reserve(raw_tails.size());
    for (uint32_t read_index = 0; read_index < file_read_count; read_index++) {
      if ((read_index & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      tail_bytes.append(byte_ptr(&reordered_tails.at(read_index).info),
                        sizeof(uint16_t));
      const uint32_t tail_len =
          packed_tail_length(reordered_tails.at(read_index).info);
      if (tail_len > 0) {
        tail_bytes.append(reordered_tails.at(read_index).qual);
      }
    }
    archive_members[tail_path] = std::move(tail_bytes);
  }
}

void reorder_atac_adapter_tails(
    const std::array<std::string, 2> &compressed_streams,
    const std::vector<uint32_t> &reordered_positions, const uint32_t num_reads,
    const bool paired_end,
    std::unordered_map<std::string, std::string> &archive_members) {
  for (int stream_index = 0; stream_index < 2; stream_index++) {
    if (stream_index == 1 && !paired_end) {
      continue;
    }
    const std::string adapter_path =
        "atac_adapter_" + std::to_string(stream_index + 1) + ".bin";
    const std::string &compressed =
        compressed_streams.at(static_cast<std::size_t>(stream_index));
    if (compressed.empty()) {
      archive_members[adapter_path] = std::string();
      continue;
    }

    const uint32_t file_read_count = reads_per_file(num_reads, paired_end);
    struct AdapterRecord {
      uint8_t info = 0;
      std::string qual;
    };
    std::vector<AdapterRecord> adapters(file_read_count);
    throw_if_interrupted();
    const std::vector<char> adapter_bytes = bsc_decompress_bytes(
        std::vector<char>(compressed.begin(), compressed.end()));
    throw_if_interrupted();
    size_t adapter_cursor = 0;
    for (uint32_t read_index = 0; read_index < file_read_count; read_index++) {
      if ((read_index & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      uint8_t info = 0;
      if (adapter_cursor + sizeof(uint8_t) > adapter_bytes.size()) {
        throw std::runtime_error("Truncated ATAC adapter stream: " +
                                 adapter_path);
      }
      std::memcpy(&info, spring::offset_data(adapter_bytes, adapter_cursor),
                  sizeof(uint8_t));
      adapter_cursor += sizeof(uint8_t);
      adapters.at(read_index).info = info;
      const uint32_t overlap = packed_overlap(info);
      if (overlap > 0) {
        if (adapter_cursor + overlap > adapter_bytes.size()) {
          throw std::runtime_error("Truncated ATAC adapter payload: " +
                                   adapter_path);
        }
        adapters.at(read_index)
            .qual.assign(spring::offset_data(adapter_bytes, adapter_cursor),
                         overlap);
        adapter_cursor += overlap;
      }
    }

    std::vector<AdapterRecord> reordered_adapters(file_read_count);
    for (uint32_t read_index = 0; read_index < file_read_count; read_index++) {
      if ((read_index & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      reordered_adapters.at(reordered_positions.at(read_index)) =
          std::move(adapters.at(read_index));
    }

    std::string reordered_adapter_bytes;
    reordered_adapter_bytes.reserve(adapter_bytes.size());
    for (uint32_t read_index = 0; read_index < file_read_count; read_index++) {
      if ((read_index & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      reordered_adapter_bytes.push_back(
          static_cast<char>(reordered_adapters.at(read_index).info));
      const uint32_t overlap =
          packed_overlap(reordered_adapters.at(read_index).info);
      if (overlap > 0) {
        reordered_adapter_bytes.append(reordered_adapters.at(read_index).qual);
      }
    }
    throw_if_interrupted();
    const std::vector<char> compressed_adapter_bytes =
        bsc_compress_bytes(std::vector<char>(reordered_adapter_bytes.begin(),
                                             reordered_adapter_bytes.end()));
    throw_if_interrupted();
    add_archive_member(archive_members, adapter_path + ".bsc",
                       compressed_adapter_bytes);
  }
}

void compress_preserved_id_streams(
    const std::array<std::string, 2> &id_paths, uint32_t num_reads,
    const std::array<std::string, 2> &raw_id_streams, bool paired_end,
    std::vector<std::string> &reordered_strings, uint32_t batch_size,
    const std::vector<uint32_t> &reordered_positions, bool paired_id_match,
    std::unordered_map<std::string, std::string> &archive_members,
    compression_params &cp, uint32_t num_reads_per_block, int num_thr) {
  SPRING_LOG_INFO("Compressing ids");
  for (int stream_index = 0; stream_index < 2; stream_index++) {
    if (!should_process_stream(stream_index, paired_end, paired_id_match)) {
      continue;
    }
    SPRING_LOG_DEBUG(
        "block_id=id-stream-" + std::to_string(stream_index) +
        ", ID stream selected: index=" + std::to_string(stream_index) +
        ", path=" + id_paths.at(static_cast<std::size_t>(stream_index)) +
        ", paired_id_match=" + std::string(paired_id_match ? "true" : "false"));
    const uint32_t file_read_count = reads_per_file(num_reads, paired_end);
    std::vector<char> merged_packed_id_blocks;
    reorder_compress_from_buffer(
        id_paths.at(static_cast<std::size_t>(stream_index)), file_read_count,
        raw_id_streams.at(stream_index), worker_threads{num_thr},
        num_reads_per_block, reordered_strings, batch_size, reordered_positions,
        reorder_compress_mode::id, cp, archive_members,
        paired_end ? nullptr : &merged_packed_id_blocks);

    if (paired_end) {
      SPRING_LOG_DEBUG("block_id=id-stream-" + std::to_string(stream_index) +
                       ", Skipping monolithic ID merge for paired-end mode; "
                       "keeping per-block compressed ID files.");
      continue;
    }

    const uint32_t num_blocks =
        (file_read_count + num_reads_per_block - 1) / num_reads_per_block;
    if (num_blocks > compression_params::ReadMetadata::kFileLenThrSize) {
      throw std::runtime_error(
          std::string("Exceeded maximum supported block count (") +
          std::to_string(compression_params::ReadMetadata::kFileLenThrSize) +
          "). Increase array size in params.h.");
    }
    const std::string monolithic_path =
        id_paths.at(static_cast<std::size_t>(stream_index)) + ".bsc";
    add_archive_member(archive_members, monolithic_path,
                       bsc_compress_bytes(merged_packed_id_blocks));
    SPRING_LOG_DEBUG(
        "block_id=id-merge-stream-" + std::to_string(stream_index) +
        ", Monolithic ID block merge/compress complete from memory: stream=" +
        std::to_string(stream_index) +
        ", blocks=" + std::to_string(num_blocks) +
        ", packed_bytes=" + std::to_string(merged_packed_id_blocks.size()) +
        ", output=" + monolithic_path);
  }
}

} // namespace

auto reorder_compress_quality_id(
    const post_encode_side_stream_artifact &artifact,
    const std::vector<uint32_t> &read_order_entries, compression_params &cp)
    -> std::unordered_map<std::string, std::string> {
  std::unordered_map<std::string, std::string> archive_members;
  const uint32_t num_reads = cp.read_info.num_reads;
  const int num_thr = cp.encoding.num_thr;
  const bool preserve_id = cp.encoding.preserve_id;
  const bool preserve_quality = cp.encoding.preserve_quality;
  const bool paired_end = cp.encoding.paired_end;
  const uint32_t num_reads_per_block = cp.encoding.num_reads_per_block;
  const bool paired_id_match = cp.read_info.paired_id_match;

  const std::array<std::string, 2> id_paths{"id_1", "id_2"};
  const std::array<std::string, 2> quality_paths{"quality_1", "quality_2"};

  std::vector<uint32_t> reordered_positions;
  if (paired_end) {
    reordered_positions.resize(num_reads / 2);
    if (read_order_entries.size() != num_reads) {
      throw std::runtime_error(
          "Corruption in read order stream: entry count does not match reads.");
    }
    generate_order_pe(read_order_entries, reordered_positions, num_reads);
    SPRING_LOG_DEBUG("block_id=reorder-map-pe, Quality/ID reorder map "
                     "generated for paired-end reads: spots=" +
                     std::to_string(reordered_positions.size()));
  } else {
    reordered_positions.resize(num_reads);
    if (read_order_entries.size() != num_reads) {
      throw std::runtime_error(
          "Corruption in read order stream: entry count does not match reads.");
    }
    generate_order_se(read_order_entries, reordered_positions, num_reads);
    SPRING_LOG_DEBUG("block_id=reorder-map-se, Quality/ID reorder map "
                     "generated for single-end reads: reads=" +
                     std::to_string(reordered_positions.size()));
  }

  const uint32_t batch_size =
      compute_batch_size(num_reads, num_reads_per_block);
  if (batch_size == 0) {
    throw std::runtime_error(
        "Internal error: quality/id reorder batch_size is zero "
        "(num_reads or num_reads_per_block was zero).");
  }
  std::vector<std::string> reordered_strings(batch_size);
  // Bound the working set so this stage stays within the reorder memory budget.

  if (preserve_quality) {
    SPRING_LOG_INFO("Compressing qualities");
    for (int stream_index = 0; stream_index < 2; stream_index++) {
      if (!should_process_stream(stream_index, paired_end, false)) {
        continue;
      }
      SPRING_LOG_DEBUG(
          "block_id=quality-stream-" + std::to_string(stream_index) +
          ", Quality stream selected: index=" + std::to_string(stream_index) +
          ", path=" + quality_paths.at(static_cast<std::size_t>(stream_index)));
      const uint32_t file_read_count = reads_per_file(num_reads, paired_end);
      reorder_compress_from_buffer(
          quality_paths.at(static_cast<std::size_t>(stream_index)),
          file_read_count, artifact.raw_quality_streams.at(stream_index),
          worker_threads{num_thr}, num_reads_per_block, reordered_strings,
          batch_size, reordered_positions, reorder_compress_mode::quality, cp,
          archive_members);
    }
  }
  if (preserve_id) {
    compress_preserved_id_streams(
        id_paths, num_reads, artifact.raw_id_streams, paired_end,
        reordered_strings, batch_size, reordered_positions, paired_id_match,
        archive_members, cp, num_reads_per_block, num_thr);
  }

  if (cp.encoding.poly_at_stripped) {
    SPRING_LOG_INFO("Reordering poly-A/T tails");
    reorder_poly_at_tails(artifact.raw_tail_streams, reordered_positions,
                          num_reads, paired_end, archive_members);
  }

  if (cp.encoding.cb_prefix_stripped) {
    reorder_cb_prefixes(artifact.raw_cb_seq, artifact.raw_cb_qual,
                        reordered_positions, cp, archive_members);
  }

  if (cp.encoding.atac_adapter_stripped) {
    SPRING_LOG_INFO("Reordering ATAC adapter tails");
    reorder_atac_adapter_tails(artifact.compressed_atac_adapter_streams,
                               reordered_positions, num_reads, paired_end,
                               archive_members);
  }

  return archive_members;
}

auto reorder_compress_quality_id(const std::filesystem::path &artifact_root_dir,
                                 std::span<const char> read_order_entries_path,
                                 compression_params &cp,
                                 const std::string &scratch_root_dir,
                                 uint64_t memory_budget_bytes)
    -> std::unordered_map<std::string, std::string> {
  std::unordered_map<std::string, std::string> archive_members;
  const uint32_t num_reads = cp.read_info.num_reads;
  const int num_thr = cp.encoding.num_thr;
  const bool preserve_id = cp.encoding.preserve_id;
  const bool preserve_quality = cp.encoding.preserve_quality;
  const bool paired_end = cp.encoding.paired_end;
  const uint32_t num_reads_per_block = cp.encoding.num_reads_per_block;
  const bool paired_id_match = cp.read_info.paired_id_match;

  const std::array<std::string, 2> id_paths{"id_1", "id_2"};
  const std::array<std::string, 2> quality_paths{"quality_1", "quality_2"};

  std::vector<uint32_t> reordered_positions;
  if (paired_end) {
    reordered_positions.resize(num_reads / 2);
    const std::string read_order_entries_file(read_order_entries_path.begin(),
                                              read_order_entries_path.end());
    generate_order_pe_from_file(read_order_entries_file, reordered_positions,
                                num_reads);
  } else {
    reordered_positions.resize(num_reads);
    const std::string read_order_entries_file(read_order_entries_path.begin(),
                                              read_order_entries_path.end());
    generate_order_se_from_file(read_order_entries_file, reordered_positions,
                                num_reads);
  }

  const uint32_t batch_size =
      compute_batch_size(num_reads, num_reads_per_block);
  if (batch_size == 0) {
    throw std::runtime_error(
        "Internal error: quality/id reorder batch_size is zero "
        "(num_reads or num_reads_per_block was zero).");
  }
  std::vector<std::string> reordered_strings(batch_size);

  if (preserve_quality) {
    SPRING_LOG_INFO("Compressing qualities");
    for (int stream_index = 0; stream_index < 2; ++stream_index) {
      if (!should_process_stream(stream_index, paired_end, false)) {
        continue;
      }
      const uint32_t file_read_count = reads_per_file(num_reads, paired_end);
      reorder_compress_from_file(
          quality_paths.at(static_cast<std::size_t>(stream_index)),
          file_read_count,
          (artifact_root_dir /
           (quality_paths.at(static_cast<std::size_t>(stream_index)) + ".raw"))
              .string(),
          worker_threads{num_thr}, num_reads_per_block, reordered_strings,
          batch_size, reordered_positions, reorder_compress_mode::quality, cp,
          archive_members, nullptr, memory_budget_bytes);
    }
  }

  if (preserve_id) {
    SPRING_LOG_INFO("Compressing ids");
    for (int stream_index = 0; stream_index < 2; ++stream_index) {
      if (!should_process_stream(stream_index, paired_end, paired_id_match)) {
        continue;
      }
      const uint32_t file_read_count = reads_per_file(num_reads, paired_end);
      std::vector<char> merged_packed_id_blocks;
      reorder_compress_from_file(
          id_paths.at(static_cast<std::size_t>(stream_index)), file_read_count,
          (artifact_root_dir /
           (id_paths.at(static_cast<std::size_t>(stream_index)) + ".raw"))
              .string(),
          worker_threads{num_thr}, num_reads_per_block, reordered_strings,
          batch_size, reordered_positions, reorder_compress_mode::id, cp,
          archive_members, paired_end ? nullptr : &merged_packed_id_blocks,
          memory_budget_bytes);

      if (!paired_end) {
        add_archive_member(archive_members,
                           id_paths.at(static_cast<std::size_t>(stream_index)) +
                               ".bsc",
                           bsc_compress_bytes(merged_packed_id_blocks));
      }
    }
  }

  post_encode_side_stream_artifact tail_artifact;
  for (int stream_index = 0; stream_index < 2; ++stream_index) {
    tail_artifact.raw_tail_streams.at(stream_index) = read_binary_file(
        (std::filesystem::path(artifact_root_dir) /
         ("tail_" + std::to_string(stream_index + 1) + ".rawbin"))
            .string());
    tail_artifact.compressed_atac_adapter_streams.at(stream_index) =
        read_binary_file(
            (std::filesystem::path(artifact_root_dir) /
             ("atac_adapter_" + std::to_string(stream_index + 1) + ".bsc"))
                .string());
  }

  if (cp.encoding.poly_at_stripped) {
    reorder_poly_at_tails(tail_artifact.raw_tail_streams, reordered_positions,
                          num_reads, paired_end, archive_members);
  }
  if (cp.encoding.cb_prefix_stripped) {
    reorder_cb_prefixes(
        read_binary_file((artifact_root_dir / "cb_seq.raw").string()),
        read_binary_file((artifact_root_dir / "cb_qual.raw").string()),
        reordered_positions, cp, archive_members);
  }
  if (cp.encoding.atac_adapter_stripped) {
    reorder_atac_adapter_tails(tail_artifact.compressed_atac_adapter_streams,
                               reordered_positions, num_reads, paired_end,
                               archive_members);
  }
  std::error_code cleanup_ec;
  std::filesystem::remove_all(scratch_root_dir, cleanup_ec);
  return archive_members;
}

} // namespace spring
