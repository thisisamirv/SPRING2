#include "rna_tail_sparse.h"

#include "assay_rna.h"
#include "bounded_access.h"
#include "core_utils.h"
#include "interrupt.h"
#include "params.h"
#include "resource/disk_manager.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace spring {
namespace {

constexpr uint32_t kInterruptionCheckMask = 0xfffU;
constexpr unsigned kBitsPerByte = 8;
constexpr std::size_t kInferredHeaderBytes =
    sizeof(uint16_t) + sizeof(uint32_t);

struct TailEntry {
  uint32_t read_index;
  uint16_t info;
};

class DenseTailSource {
public:
  explicit DenseTailSource(std::string_view bytes)
      : bytes_(bytes), size_(bytes.size()) {}

  explicit DenseTailSource(const std::filesystem::path &path)
      : file_(path, std::ios::binary), size_(std::filesystem::file_size(path)),
        from_file_(true) {
    if (!file_) {
      throw std::runtime_error("Failed to open RNA tail input: " +
                               path.string());
    }
  }

  void read(uint64_t offset, char *out, std::size_t count) {
    if (offset > size_ || count > size_ - offset) {
      throw std::runtime_error("Truncated dense RNA tail stream");
    }
    if (from_file_) {
      if (offset != position_) {
        file_.seekg(static_cast<std::streamoff>(offset));
      }
      file_.read(out, static_cast<std::streamsize>(count));
      if (!file_) {
        throw std::runtime_error("Failed to read dense RNA tail stream");
      }
      position_ = offset + count;
    } else if (count != 0) {
      std::memcpy(out,
                  bytes_.substr(static_cast<std::size_t>(offset), count).data(),
                  count);
    }
  }

  [[nodiscard]] auto size() const -> uint64_t { return size_; }

private:
  std::string_view bytes_;
  std::ifstream file_;
  uint64_t size_ = 0;
  uint64_t position_ = 0;
  bool from_file_ = false;
};

template <unsigned Count, typename Write>
void write_integer(Write &write, uint32_t value) {
  std::array<char, 4> bytes{};
  for (unsigned i = 0; i < Count; ++i) {
    bytes.at(i) = static_cast<char>((value >> (kBitsPerByte * i)) & 0xffU);
  }
  write(std::string_view(bytes.data(), Count));
}

template <typename Write>
void encode_sparse(DenseTailSource &source, uint32_t read_count,
                   std::span<const uint32_t> reordered_positions,
                   Write &write) {
  if (!reordered_positions.empty() &&
      reordered_positions.size() != read_count) {
    throw std::runtime_error("Invalid RNA tail reorder size");
  }
  std::vector<TailEntry> entries;
  uint64_t offset = 0;
  for (uint32_t i = 0; i < read_count; ++i) {
    if ((i & kInterruptionCheckMask) == 0) {
      throw_if_interrupted();
    }
    uint16_t info = 0;
    source.read(offset, byte_ptr(&info), sizeof(info));
    offset += sizeof(info);
    const uint32_t length = static_cast<uint32_t>(info) >> 1U;
    if (length != 0) {
      if (length <= kPolyAtTailMinLen || length > MAX_READ_LEN) {
        throw std::runtime_error("Invalid dense RNA tail stream");
      }
      const uint32_t index =
          reordered_positions.empty() ? i : spring::at(reordered_positions, i);
      if (index >= read_count) {
        throw std::runtime_error("Invalid RNA tail reorder position");
      }
      entries.push_back({.read_index = index, .info = info});
    } else if (info != 0) {
      throw std::runtime_error("Invalid dense RNA tail marker");
    }
  }
  if (offset != source.size()) {
    throw std::runtime_error("Trailing dense RNA tail bytes");
  }
  std::ranges::sort(entries, [](const TailEntry &left, const TailEntry &right) {
    return left.info != right.info ? left.info < right.info
                                   : left.read_index < right.read_index;
  });
  uint32_t group_count = 0;
  uint16_t previous = 0;
  for (const auto &entry : entries) {
    if (entry.info != previous) {
      ++group_count;
      previous = entry.info;
    }
  }
  write_integer<4>(write, group_count);
  for (std::size_t first = 0; first < entries.size();) {
    throw_if_interrupted();
    std::size_t end = first + 1;
    while (end < entries.size() &&
           entries.at(end).info == entries.at(first).info) {
      ++end;
    }
    write_integer<2>(write, entries.at(first).info);
    write_integer<4>(write, static_cast<uint32_t>(end - first));
    for (std::size_t i = first; i < end; ++i) {
      if ((i & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      const auto &entry = entries.at(i);
      write_integer<4>(write, entry.read_index);
    }
    first = end;
  }
}

auto read_integer(std::string_view bytes, std::size_t &offset, unsigned count)
    -> uint32_t {
  if (offset > bytes.size() || count > bytes.size() - offset) {
    throw std::runtime_error("Corrupt sparse RNA tail stream: truncated field");
  }
  uint32_t value = 0;
  for (unsigned i = 0; i < count; ++i) {
    value |=
        static_cast<uint32_t>(static_cast<unsigned char>(bytes.at(offset + i)))
        << (kBitsPerByte * i);
  }
  offset += count;
  return value;
}

auto encode_inferred(DenseTailSource &source, uint32_t read_count,
                     std::span<const uint32_t> reordered_positions,
                     uint16_t original_length) -> std::string {
  if (original_length == 0 || original_length > MAX_READ_LEN ||
      (!reordered_positions.empty() &&
       reordered_positions.size() != read_count)) {
    throw std::runtime_error("Invalid inferred RNA tail encoding parameters");
  }
  std::string output(kInferredHeaderBytes +
                         static_cast<size_t>(read_count / kBitsPerByte) +
                         static_cast<size_t>(read_count % kBitsPerByte != 0),
                     '\0');
  output.at(0) = static_cast<char>(original_length & 0xffU);
  output.at(1) = static_cast<char>(original_length >> kBitsPerByte);
  for (unsigned i = 0; i < 4; ++i) {
    output.at(2 + i) =
        static_cast<char>((read_count >> (kBitsPerByte * i)) & 0xffU);
  }
  uint64_t offset = 0;
  for (uint32_t i = 0; i < read_count; ++i) {
    if ((i & kInterruptionCheckMask) == 0) {
      throw_if_interrupted();
    }
    uint16_t info = 0;
    source.read(offset, byte_ptr(&info), sizeof(info));
    offset += sizeof(info);
    const uint32_t length = info >> 1U;
    if ((length == 0 && info != 0) ||
        (length != 0 &&
         (length <= kPolyAtTailMinLen || length >= original_length))) {
      throw std::runtime_error("Invalid dense RNA tail stream");
    }
    const uint32_t index =
        reordered_positions.empty() ? i : spring::at(reordered_positions, i);
    if (index >= read_count) {
      throw std::runtime_error("Invalid RNA tail reorder position");
    }
    if ((info & 1U) != 0) {
      auto &byte = output.at(kInferredHeaderBytes +
                             static_cast<size_t>(index / kBitsPerByte));
      byte = static_cast<char>(static_cast<unsigned char>(byte) |
                               (1U << (index % kBitsPerByte)));
    }
  }
  if (offset != source.size()) {
    throw std::runtime_error("Trailing dense RNA tail bytes");
  }
  return output;
}

} // namespace

auto encode_inferred_rna_tails(std::string_view dense, uint32_t read_count,
                               std::span<const uint32_t> reordered_positions,
                               uint16_t original_length) -> std::string {
  DenseTailSource source(dense);
  return encode_inferred(source, read_count, reordered_positions,
                         original_length);
}

auto encode_inferred_rna_tails_file(const std::filesystem::path &input,
                                    uint32_t read_count,
                                    uint16_t original_length) -> std::string {
  DenseTailSource source(input);
  return encode_inferred(source, read_count, {}, original_length);
}

auto encode_sparse_rna_tails(std::string_view dense, uint32_t read_count,
                             std::span<const uint32_t> reordered_positions)
    -> std::string {
  DenseTailSource source(dense);
  std::string result;
  auto write = [&result](std::string_view bytes) { result.append(bytes); };
  encode_sparse(source, read_count, reordered_positions, write);
  return result;
}

void encode_sparse_rna_tails_file(
    const std::filesystem::path &input, uint32_t read_count,
    const std::filesystem::path &output,
    std::span<const uint32_t> reordered_positions) {
  DenseTailSource source(input);
  std::filesystem::create_directories(output.parent_path());
  std::ofstream file(output, std::ios::binary);
  if (!file) {
    throw std::runtime_error("Failed to create RNA tail output: " +
                             output.string());
  }
  BufferedDiskWriter writer(file, output);
  auto write = [&writer](std::string_view bytes) { writer.write(bytes); };
  encode_sparse(source, read_count, reordered_positions, write);
  writer.flush();
  file.close();
  if (!file) {
    throw std::runtime_error("Failed to close RNA tail output: " +
                             output.string());
  }
}

SparseRnaTailReader::SparseRnaTailReader(std::string_view bytes,
                                         uint32_t read_count,
                                         bool preserve_quality,
                                         bool full_quality)
    : bytes_(bytes), read_count_(read_count),
      preserve_quality_(preserve_quality), full_quality_(full_quality) {
  std::size_t offset = 0;
  const uint32_t groups = read_integer(bytes, offset, 4);
  if (groups > 2U * MAX_READ_LEN) {
    throw std::runtime_error("Corrupt sparse RNA tail stream: too many groups");
  }
  uint32_t previous_info = 0;
  for (uint32_t group = 0; group < groups; ++group) {
    const uint32_t info = read_integer(bytes, offset, 2);
    const uint32_t count = read_integer(bytes, offset, 4);
    const uint32_t length = info >> 1U;
    if (info <= previous_info || length <= kPolyAtTailMinLen ||
        length > MAX_READ_LEN || count == 0 ||
        count > read_count - records_.size()) {
      throw std::runtime_error("Corrupt sparse RNA tail group");
    }
    previous_info = info;
    uint32_t previous_index = 0;
    for (uint32_t i = 0; i < count; ++i) {
      if ((i & kInterruptionCheckMask) == 0) {
        throw_if_interrupted();
      }
      const uint32_t index = read_integer(bytes, offset, 4);
      if (index >= read_count || (i != 0 && index <= previous_index)) {
        throw std::runtime_error("Corrupt sparse RNA tail read index");
      }
      previous_index = index;
      const std::size_t quality_offset = offset;
      if (preserve_quality && !full_quality) {
        if (length > bytes.size() - offset) {
          throw std::runtime_error("Corrupt sparse RNA tail quality");
        }
        offset += length;
      }
      records_.push_back({
          .quality_offset = quality_offset,
          .read_index = index,
          .info = static_cast<uint16_t>(info),
      });
    }
  }
  if (offset != bytes.size()) {
    throw std::runtime_error("Corrupt sparse RNA tail stream: trailing bytes");
  }
  std::ranges::sort(records_, {}, &Record::read_index);
  for (std::size_t i = 1; i < records_.size(); ++i) {
    if (records_.at(i - 1).read_index == records_.at(i).read_index) {
      throw std::runtime_error(
          "Corrupt sparse RNA tail stream: duplicate read");
    }
  }
}

SparseRnaTailReader::SparseRnaTailReader(std::string_view bytes,
                                         uint32_t read_count,
                                         bool preserve_quality,
                                         uint32_t prefix_length)
    : bytes_(bytes), read_count_(read_count),
      preserve_quality_(preserve_quality), full_quality_(true), inferred_(true),
      prefix_length_(prefix_length) {
  std::size_t offset = 0;
  original_length_ = read_integer(bytes, offset, 2);
  const uint32_t stored_count = read_integer(bytes, offset, 4);
  const auto bit_bytes = static_cast<size_t>(read_count / kBitsPerByte) +
                         static_cast<size_t>(read_count % kBitsPerByte != 0);
  if (original_length_ == 0 || original_length_ > MAX_READ_LEN ||
      prefix_length >= original_length_ || stored_count != read_count ||
      bytes.size() - offset != bit_bytes) {
    throw std::runtime_error("Corrupt inferred RNA tail stream");
  }
  if (read_count % kBitsPerByte != 0 && bit_bytes != 0 &&
      (static_cast<unsigned char>(bytes.back()) >>
       (read_count % kBitsPerByte)) != 0) {
    throw std::runtime_error("Corrupt inferred RNA tail padding");
  }
  bytes_.remove_prefix(offset);
}

void SparseRnaTailReader::add_quality_lengths(
    uint32_t first_read, std::span<uint32_t> lengths) const {
  if (!full_quality_ || first_read > read_count_ ||
      lengths.size() > read_count_ - first_read) {
    throw std::runtime_error("Invalid sparse RNA quality length range");
  }
  if (inferred_) {
    const uint32_t expected = original_length_ - prefix_length_;
    for (auto &length : lengths) {
      if (length == 0 || length > expected ||
          (length != expected && expected - length <= kPolyAtTailMinLen)) {
        throw std::runtime_error("Corrupt inferred RNA quality length");
      }
      length = expected;
    }
    return;
  }
  auto record =
      std::ranges::lower_bound(records_, first_read, {}, &Record::read_index);
  while (record != records_.end() &&
         record->read_index - first_read < lengths.size()) {
    auto &length = spring::at(lengths, record->read_index - first_read);
    const uint32_t tail_length = record->info >> 1U;
    if (length > MAX_READ_LEN || tail_length > MAX_READ_LEN - length) {
      throw std::runtime_error("Corrupt sparse RNA tail restored length");
    }
    length += tail_length;
    ++record;
  }
}

void SparseRnaTailReader::restore(std::string &read, std::string *quality) {
  if (next_read_ >= read_count_ || (quality != nullptr) != preserve_quality_) {
    throw std::runtime_error("Invalid sparse RNA tail reconstruction state");
  }
  if (inferred_) {
    const bool is_t =
        (static_cast<unsigned char>(bytes_.at(next_read_ / kBitsPerByte)) &
         (1U << (next_read_ % kBitsPerByte))) != 0;
    if (read.empty() || read.size() > original_length_) {
      throw std::runtime_error("Corrupt inferred RNA restored length");
    }
    const auto tail_length = original_length_ - read.size();
    if ((tail_length == 0 && is_t) ||
        (tail_length != 0 && tail_length <= kPolyAtTailMinLen)) {
      throw std::runtime_error("Corrupt inferred RNA tail length");
    }
    if (tail_length != 0) {
      read.append(tail_length, is_t ? 'T' : 'A');
    }
    if (quality != nullptr && read.size() != quality->size()) {
      throw std::runtime_error("Corrupt inferred RNA tail quality length");
    }
    ++next_read_;
    return;
  }
  if (next_record_ < records_.size() &&
      records_.at(next_record_).read_index == next_read_) {
    const auto &record = records_.at(next_record_++);
    const auto length = static_cast<std::size_t>(record.info >> 1U);
    if (read.empty() || read.size() > MAX_READ_LEN ||
        length > MAX_READ_LEN - read.size()) {
      throw std::runtime_error("Corrupt sparse RNA tail restored length");
    }
    std::string tail_quality;
    if (preserve_quality_ && !full_quality_) {
      tail_quality.assign(bytes_.substr(record.quality_offset, length));
    }
    restore_rna_tail(read, full_quality_ ? nullptr : quality, record.info,
                     preserve_quality_ && !full_quality_ ? &tail_quality
                                                         : nullptr);
  }
  if (full_quality_ && quality != nullptr && read.size() != quality->size()) {
    throw std::runtime_error("Corrupt sparse RNA tail quality length");
  }
  ++next_read_;
}

void SparseRnaTailReader::ensure_exhausted() const {
  if (next_read_ != read_count_ || next_record_ != records_.size()) {
    throw std::runtime_error("Corrupt sparse RNA tail stream: missing reads");
  }
}

} // namespace spring
