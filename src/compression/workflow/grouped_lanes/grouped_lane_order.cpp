#include "compression/workflow/grouped_lanes/grouped_lane_order.h"
#include "app/command_internal.h"

#include "core_utils.h"
#include "fs_utils.h"
#include "interrupt.h"
#include "io_utils.h"
#include "resource/disk_manager.h"
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace spring {
namespace {

namespace fs = std::filesystem;
constexpr uint32_t kInterruptCheckMask = 4095U;

auto open_input(const fs::path &path) -> std::ifstream {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Failed to open grouped ordering file: " +
                             path.string());
  }
  return input;
}

auto open_output(const fs::path &path) -> std::ofstream {
  std::ofstream output(path, std::ios::binary);
  if (!output) {
    throw std::runtime_error("Failed to create grouped ordering file: " +
                             path.string());
  }
  return output;
}

class input_records {
public:
  input_records(const std::string &path, bool fasta) : fasta_(fasta) {
    if (path_has_gzip_suffix(path)) {
      gzip_ = std::make_unique<gzip_istream>();
      if (!gzip_->open(path)) {
        throw std::runtime_error("Failed to open grouped input: " + path);
      }
      input_ = gzip_.get();
    } else {
      plain_ = open_input(path);
      input_ = &plain_;
    }
    input_->exceptions(std::ios::badbit);
  }

  auto next(std::string &record) -> bool {
    std::string header;
    if (!pending_.empty()) {
      header = std::move(pending_);
      pending_.clear();
    } else if (!line(header)) {
      return false;
    }
    if (!fasta_ && (header == "\n" || header == "\r\n") &&
        input_->peek() == std::char_traits<char>::eof()) {
      trailing_ = header;
      return false;
    }
    record = header;
    std::string next_line;
    if (fasta_) {
      while (line(next_line)) {
        if (!next_line.empty() &&
            (next_line.front() == '>' || next_line.front() == '@')) {
          pending_ = std::move(next_line);
          break;
        }
        record += next_line;
      }
    } else {
      for (int i = 0; i < 3; ++i) {
        if (!line(next_line) ||
            (i == 1 && (next_line.empty() || next_line.front() != '+'))) {
          throw std::runtime_error("Invalid grouped FASTQ record.");
        }
        record += next_line;
      }
    }
    return true;
  }

  [[nodiscard]] auto trailing() const -> const std::string & {
    return trailing_;
  }

private:
  auto line(std::string &value) -> bool {
    if (!std::getline(*input_, value)) {
      return false;
    }
    if (!input_->eof()) {
      value.push_back('\n');
    }
    return true;
  }

  bool fasta_;
  std::ifstream plain_;
  std::unique_ptr<gzip_istream> gzip_;
  std::istream *input_ = nullptr;
  std::string pending_;
  std::string trailing_;
};

struct formatted_record {
  std::string_view bytes;
  std::string_view suffix;
};

auto format_reordered_record(std::string_view record, bool last,
                             bool missing_final_newline) -> formatted_record {
  if (last && missing_final_newline && !record.empty() &&
      record.back() == '\n') {
    record.remove_suffix(1);
    if (!record.empty() && record.back() == '\r') {
      record.remove_suffix(1);
    }
  }
  std::string_view suffix;
  if (!last && !record.empty() && record.back() != '\n') {
    suffix = record.find("\r\n") != std::string_view::npos ? "\r\n" : "\n";
  }
  return {.bytes = record, .suffix = suffix};
}

} // namespace

auto make_grouped_shared_order(const std::vector<uint32_t> &entries,
                               uint32_t num_reads) -> std::vector<uint32_t> {
  if (num_reads % 2 != 0 || entries.size() != num_reads) {
    throw std::runtime_error("Grouped primary order has an invalid size.");
  }
  const uint32_t spots = num_reads / 2;
  std::vector<uint32_t> order;
  order.reserve(spots);
  for (const uint32_t value : entries) {
    if ((order.size() & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    if (value < spots) {
      order.push_back(value);
    }
  }
  if (order.size() != spots) {
    throw std::runtime_error(
        "Grouped primary order is not a full permutation.");
  }
  return order;
}

auto make_identity_grouped_order(uint32_t num_reads) -> std::vector<uint32_t> {
  if (num_reads % 2 != 0) {
    throw std::runtime_error("Grouped primary read count is not paired.");
  }
  std::vector<uint32_t> order(num_reads / 2);
  for (uint32_t i = 0; i < order.size(); ++i) {
    if ((i & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    order.at(i) = i;
  }
  return order;
}

auto reorder_grouped_lane_in_memory(const std::string &input_path,
                                    const std::vector<uint32_t> &order)
    -> std::string {
  input_records reader(input_path, detect_input_format(input_path) ==
                                       input_record_format::fasta);
  std::string original;
  std::string record;
  std::vector<size_t> offsets;
  offsets.reserve(order.size() + 1);
  bool missing_final_newline = false;
  while (reader.next(record)) {
    if ((offsets.size() & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    if (offsets.size() >= order.size()) {
      throw std::runtime_error("Grouped lanes have different read counts.");
    }
    missing_final_newline = !record.empty() && record.back() != '\n';
    offsets.push_back(original.size());
    original += record;
  }
  if (offsets.size() != order.size()) {
    throw std::runtime_error("Grouped lanes have different read counts.");
  }
  offsets.push_back(original.size());
  std::string reordered;
  reordered.reserve(original.size());
  for (size_t i = 0; i < order.size(); ++i) {
    if ((i & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    const size_t index = order.at(i);
    if (index >= order.size()) {
      throw std::runtime_error("Invalid grouped primary order.");
    }
    const auto formatted = format_reordered_record(
        std::string_view(original).substr(
            offsets.at(index), offsets.at(index + 1) - offsets.at(index)),
        i + 1 == order.size(), missing_final_newline);
    reordered.append(formatted.bytes);
    reordered.append(formatted.suffix);
  }
  reordered.append(reader.trailing());
  return reordered;
}

void write_grouped_shared_order(const std::vector<uint32_t> &entries,
                                const fs::path &entries_file,
                                uint32_t num_reads, const fs::path &output) {
  if (num_reads % 2 != 0) {
    throw std::runtime_error("Grouped primary read count is not paired.");
  }
  auto out = open_output(output);
  std::ifstream input;
  if (!entries_file.empty()) {
    input = open_input(entries_file);
  } else if (entries.size() != num_reads) {
    throw std::runtime_error("Grouped primary order has an invalid size.");
  }
  const uint32_t spots = num_reads / 2;
  uint32_t written = 0;
  BufferedDiskWriter buffered_output(out, output);
  for (uint32_t i = 0; i < num_reads; ++i) {
    if ((i & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    uint32_t value = 0;
    if (input.is_open()) {
      input.read(byte_ptr(&value), sizeof(value));
      if (!input) {
        throw std::runtime_error("Truncated grouped primary order.");
      }
    } else {
      value = entries.at(i);
    }
    if (value < spots) {
      buffered_output.write({byte_ptr(&value), sizeof(value)});
      ++written;
    }
  }
  if (written != spots ||
      (input.is_open() && input.peek() != std::char_traits<char>::eof())) {
    throw std::runtime_error(
        "Grouped primary order is not a full permutation.");
  }
  if (input.bad()) {
    throw std::runtime_error("Failed to read grouped primary order.");
  }
  buffered_output.flush();
  out.close();
  if (!out) {
    throw std::runtime_error("Failed to write grouped primary order.");
  }
}

void write_identity_grouped_order(uint32_t num_reads, const fs::path &output) {
  if (num_reads % 2 != 0) {
    throw std::runtime_error("Grouped primary read count is not paired.");
  }
  auto out = open_output(output);
  BufferedDiskWriter buffered_output(out, output);
  for (uint32_t i = 0; i < num_reads / 2; ++i) {
    if ((i & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    buffered_output.write({byte_ptr(&i), sizeof(i)});
  }
  buffered_output.flush();
  out.close();
  if (!out) {
    throw std::runtime_error("Failed to write grouped primary order.");
  }
}

void stage_grouped_lane_in_shared_order(
    const grouped_lane_staging_paths &paths) {
  const auto &[input_path, order_path, output_path, scratch_dir] = paths;
  if (!fs::create_directory(scratch_dir)) {
    throw std::runtime_error("Failed to create grouped ordering workspace.");
  }
  const auto spool_path = scratch_dir / "records";
  const auto offsets_path = scratch_dir / "offsets";
  auto spool = open_output(spool_path);
  auto offsets = open_output(offsets_path);
  BufferedDiskWriter buffered_spool(spool, spool_path);
  BufferedDiskWriter buffered_offsets(offsets, offsets_path);
  input_records reader(input_path, detect_input_format(input_path) ==
                                       input_record_format::fasta);
  std::string record;
  uint64_t count = 0;
  uint64_t spool_position = 0;
  bool missing_final_newline = false;
  while (reader.next(record)) {
    if ((count & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    missing_final_newline = !record.empty() && record.back() != '\n';
    if (record.size() >
        static_cast<size_t>(std::numeric_limits<std::streamsize>::max())) {
      throw std::runtime_error("Grouped input record is too large.");
    }
    const uint64_t record_size = static_cast<uint64_t>(record.size());
    const uint64_t max_spool_position =
        static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max());
    if (spool_position > max_spool_position ||
        record_size > max_spool_position - spool_position) {
      throw std::runtime_error("Grouped input workspace is too large.");
    }
    const std::array<uint64_t, 2> location{
        spool_position,
        record_size,
    };
    buffered_spool.write(record);
    const auto location_bytes =
        std::bit_cast<std::array<char, sizeof(location)>>(location);
    buffered_offsets.write({location_bytes.data(), location_bytes.size()});
    if (!spool || !offsets) {
      throw std::runtime_error("Failed to write grouped lane staging files.");
    }
    spool_position += record_size;
    ++count;
  }
  buffered_spool.flush();
  buffered_offsets.flush();
  spool.close();
  offsets.close();
  if (!spool || !offsets) {
    throw std::runtime_error("Failed to close grouped lane staging files.");
  }
  const auto order_size = fs::file_size(order_path);
  if (order_size % sizeof(uint32_t) != 0 ||
      order_size / sizeof(uint32_t) != count) {
    throw std::runtime_error("Grouped lanes have different read counts.");
  }
  auto order = open_input(order_path);
  auto positions = open_input(offsets_path);
  auto records = open_input(spool_path);
  auto output = open_output(output_path);
  BufferedDiskWriter buffered_output(output, output_path);
  for (uint64_t i = 0; i < count; ++i) {
    if ((i & kInterruptCheckMask) == 0) {
      throw_if_interrupted();
    }
    uint32_t original = 0;
    order.read(byte_ptr(&original), sizeof(original));
    if (!order || original >= count) {
      throw std::runtime_error("Invalid grouped primary order.");
    }
    positions.seekg(
        static_cast<std::streamoff>(original) *
        static_cast<std::streamoff>(sizeof(std::array<uint64_t, 2>)));
    std::array<char, sizeof(std::array<uint64_t, 2>)> location_bytes{};
    positions.read(location_bytes.data(),
                   static_cast<std::streamsize>(location_bytes.size()));
    const auto location =
        std::bit_cast<std::array<uint64_t, 2>>(location_bytes);
    if (!positions ||
        location.at(0) >
            static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
        location.at(1) > static_cast<uint64_t>(
                             std::numeric_limits<std::streamsize>::max()) ||
        location.at(1) >
            static_cast<uint64_t>(std::numeric_limits<size_t>::max())) {
      throw std::runtime_error("Invalid grouped lane record position.");
    }
    records.seekg(static_cast<std::streamoff>(location.at(0)));
    record.resize(static_cast<size_t>(location.at(1)));
    records.read(record.data(), static_cast<std::streamsize>(record.size()));
    if (!records) {
      throw std::runtime_error("Failed to read grouped input record.");
    }
    const auto formatted =
        format_reordered_record(record, i + 1 == count, missing_final_newline);
    buffered_output.write(formatted.bytes);
    buffered_output.write(formatted.suffix);
    if (!output) {
      throw std::runtime_error("Failed to write reordered grouped lane.");
    }
  }
  buffered_output.write(reader.trailing());
  buffered_output.flush();
  output.close();
  if (!output) {
    throw std::runtime_error("Failed to close reordered grouped lane.");
  }
  positions.close();
  records.close();
  fs::remove(spool_path);
  fs::remove(offsets_path);
  fs::remove(scratch_dir);
}
} // namespace spring
