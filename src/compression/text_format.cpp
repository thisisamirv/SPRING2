// Implements capture and restoration of input text formatting. The serialized
// record is: version, flags, final terminator, line count, CRC-32, line-ending
// exception runs and '+' line exceptions (little-endian and LEB128 integers).

#include "text_format.h"

#include "core_utils.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <zlib.h>

namespace spring {

namespace {

constexpr uint8_t kFormatVersion = 1;
constexpr uint8_t kFlagChecksum = 1;
constexpr uint8_t kFlagTrailingBlankLine = 2;
constexpr uint8_t kTerminatorNormal = 0;
constexpr uint8_t kTerminatorNone = 1;
constexpr uint8_t kTerminatorBareCr = 2;
constexpr uint8_t kFinalVarintPayloadBits = 1;
constexpr unsigned kBitsPerByte = std::numeric_limits<uint8_t>::digits;
constexpr unsigned kVarintPayloadBits = kBitsPerByte - 1U;
constexpr unsigned kVarintContinuationBit = 0x80U;
constexpr unsigned kVarintPayloadMask = 0x7FU;
constexpr unsigned kVarintBitCount = std::numeric_limits<uint64_t>::digits;
constexpr unsigned kFinalVarintByteShift = kVarintBitCount - 1U;
constexpr unsigned kLineCountWidth = 8;
constexpr unsigned kChecksumWidth = 4;

enum class fixed_field_width : uint8_t { checksum = 4, line_count = 8 };

void append_varint(std::string &out, uint64_t value) {
  while (value >= kVarintContinuationBit) {
    out.push_back(static_cast<char>((value & kVarintPayloadMask) |
                                    kVarintContinuationBit));
    value >>= kVarintPayloadBits;
  }
  out.push_back(static_cast<char>(value));
}

void append_fixed(std::string &out, const uint64_t value,
                  const fixed_field_width width) {
  for (unsigned index = 0; index < static_cast<unsigned>(width); ++index) {
    out.push_back(static_cast<char>((value >> (kBitsPerByte * index)) &
                                    std::numeric_limits<uint8_t>::max()));
  }
}

auto extend_checksum(const uint32_t checksum, const std::string_view bytes)
    -> uint32_t {
  uLong value = checksum;
  const std::span<const char> byte_view(bytes.data(), bytes.size());
  std::size_t offset = 0;
  while (offset < bytes.size()) {
    const auto chunk = static_cast<uInt>(std::min<std::size_t>(
        bytes.size() - offset, std::numeric_limits<uInt>::max()));
    const auto chunk_bytes = byte_view.subspan(offset, chunk);
    value = crc32(value, unsigned_byte_ptr(chunk_bytes.data()), chunk);
    offset += chunk;
  }
  return static_cast<uint32_t>(value);
}

[[noreturn]] void throw_corrupt() {
  throw std::runtime_error("Corrupt archive: invalid text format record.");
}

} // namespace

auto plus_repeats_header(const std::string_view plus,
                         const std::string_view header) -> bool {
  if (header.empty() || header.front() != '@') {
    return plus == "+";
  }
  return plus.size() == header.size() && plus.front() == '+' &&
         plus.substr(1) == header.substr(1);
}

auto text_format_without_checksum(std::string bytes) -> std::string {
  static_cast<void>(text_format_restorer(bytes, false, false));
  bytes.at(1) = static_cast<char>(static_cast<uint8_t>(bytes.at(1)) &
                                  static_cast<uint8_t>(~kFlagChecksum));
  constexpr std::size_t kChecksumOffset = 3U + kLineCountWidth;
  std::fill_n(bytes.begin() + kChecksumOffset, kChecksumWidth, '\0');
  return bytes;
}

void text_format_recorder::configure(const bool default_crlf,
                                     const bool default_plus_repeats_id,
                                     const bool keep_plus_text) {
  default_crlf_ = default_crlf;
  default_plus_repeats_id_ = default_plus_repeats_id;
  keep_plus_text_ = keep_plus_text;
}

void text_format_recorder::note_line(const std::string_view line,
                                     const bool terminated) {
  const uint64_t index = line_count_++;
  const bool ends_with_cr = !line.empty() && line.back() == '\r';
  checksum_ = extend_checksum(checksum_, line);
  if (!terminated) {
    final_terminator_ = ends_with_cr ? kTerminatorBareCr : kTerminatorNone;
    return;
  }
  checksum_ = extend_checksum(checksum_, "\n");
  if (ends_with_cr == default_crlf_) {
    return;
  }
  if (run_length_ > 0 && run_start_ + run_length_ == index) {
    ++run_length_;
    return;
  }
  if (run_length_ > 0) {
    append_varint(runs_, run_start_ - previous_run_end_);
    append_varint(runs_, run_length_);
    previous_run_end_ = run_start_ + run_length_;
    ++run_count_;
  }
  run_start_ = index;
  run_length_ = 1;
}

void text_format_recorder::note_plus_line(const std::string_view plus,
                                          const std::string_view header) {
  const bool repeats = plus_repeats_header(plus, header);
  const bool bare = plus == "+";
  if (default_plus_repeats_id_ ? repeats : bare) {
    return;
  }
  const bool other_form = default_plus_repeats_id_ ? bare : repeats;
  if (!other_form && !keep_plus_text_) {
    return;
  }
  const uint64_t index = line_count_ - 1;
  append_varint(plus_entries_, index - previous_plus_line_);
  previous_plus_line_ = index;
  plus_entries_.push_back(other_form ? '\0' : '\1');
  if (!other_form) {
    append_varint(plus_entries_, plus.size());
    plus_entries_.append(plus);
  }
  ++plus_count_;
}

auto text_format_recorder::has_exceptions() const -> bool {
  return run_length_ > 0 || plus_count_ > 0 ||
         final_terminator_ != kTerminatorNormal || trailing_blank_line_;
}

auto text_format_recorder::serialize(const bool include_checksum) const
    -> std::vector<char> {
  std::string runs = runs_;
  uint64_t run_count = run_count_;
  if (run_length_ > 0) {
    append_varint(runs, run_start_ - previous_run_end_);
    append_varint(runs, run_length_);
    ++run_count;
  }

  std::string out;
  out.push_back(static_cast<char>(kFormatVersion));
  out.push_back(static_cast<char>(
      (include_checksum ? kFlagChecksum : uint8_t{0}) |
      (trailing_blank_line_ ? kFlagTrailingBlankLine : uint8_t{0})));
  out.push_back(static_cast<char>(final_terminator_));
  append_fixed(out, line_count_, fixed_field_width::line_count);
  append_fixed(out, include_checksum ? checksum_ : 0,
               fixed_field_width::checksum);
  append_varint(out, run_count);
  append_varint(out, runs.size());
  out += runs;
  append_varint(out, plus_count_);
  out += plus_entries_;
  return {out.begin(), out.end()};
}

text_format_restorer::text_format_restorer(std::string bytes,
                                           const bool default_crlf,
                                           const bool default_plus_repeats_id)
    : bytes_(std::move(bytes)), default_crlf_(default_crlf),
      default_plus_repeats_id_(default_plus_repeats_id) {
  std::size_t cursor = 0;
  if (read_byte(cursor) != kFormatVersion) {
    throw std::runtime_error(
        "Unsupported text format record version in archive.");
  }
  const uint8_t flags = read_byte(cursor);
  constexpr uint8_t kKnownFlags = kFlagChecksum | kFlagTrailingBlankLine;
  if ((flags & static_cast<uint8_t>(~kKnownFlags)) != 0) {
    throw_corrupt();
  }
  has_checksum_ = (flags & kFlagChecksum) != 0;
  trailing_blank_line_ = (flags & kFlagTrailingBlankLine) != 0;
  final_terminator_ = read_byte(cursor);
  if (final_terminator_ > kTerminatorBareCr) {
    throw_corrupt();
  }
  expected_lines_ = read_fixed(cursor, kLineCountWidth);
  expected_checksum_ =
      static_cast<uint32_t>(read_fixed(cursor, kChecksumWidth));
  runs_left_ = read_varint(cursor);
  const uint64_t runs_size = read_varint(cursor);
  if (runs_size > bytes_.size() - cursor) {
    throw_corrupt();
  }
  run_cursor_ = cursor;
  cursor += static_cast<std::size_t>(runs_size);
  const std::size_t run_end_cursor = cursor;
  plus_left_ = read_varint(cursor);
  plus_cursor_ = cursor;

  const uint64_t run_count = runs_left_;
  const uint64_t plus_count = plus_left_;
  const std::size_t run_start_cursor = run_cursor_;
  const std::size_t plus_start_cursor = plus_cursor_;
  while (runs_left_ > 0) {
    load_run();
    if (run_cursor_ > run_end_cursor) {
      throw_corrupt();
    }
  }
  if (run_cursor_ != run_end_cursor) {
    throw_corrupt();
  }
  while (plus_left_ > 0) {
    const uint64_t previous_line = plus_line_;
    const bool first = plus_left_ == plus_count;
    load_plus_entry();
    if (!first && plus_line_ == previous_line) {
      throw_corrupt();
    }
  }
  if (plus_cursor_ != bytes_.size()) {
    throw_corrupt();
  }
  run_cursor_ = run_start_cursor;
  runs_left_ = run_count;
  run_start_ = 0;
  run_end_ = 0;
  plus_cursor_ = plus_start_cursor;
  plus_left_ = plus_count;
  plus_line_ = 0;
  plus_pending_ = false;
}

auto text_format_restorer::read_byte(std::size_t &cursor) const -> uint8_t {
  if (cursor >= bytes_.size()) {
    throw_corrupt();
  }
  return static_cast<uint8_t>(bytes_.at(cursor++));
}

auto text_format_restorer::read_varint(std::size_t &cursor) const -> uint64_t {
  uint64_t value = 0;
  for (unsigned shift = 0; shift < kVarintBitCount;
       shift += kVarintPayloadBits) {
    const uint8_t byte = read_byte(cursor);
    if (shift == kFinalVarintByteShift &&
        (byte & kVarintPayloadMask) > kFinalVarintPayloadBits) {
      throw_corrupt();
    }
    value |= static_cast<uint64_t>(byte & kVarintPayloadMask) << shift;
    if ((byte & kVarintContinuationBit) == 0) {
      return value;
    }
  }
  throw_corrupt();
}

auto text_format_restorer::read_fixed(std::size_t &cursor,
                                      const unsigned width) const -> uint64_t {
  uint64_t value = 0;
  for (unsigned index = 0; index < width; ++index) {
    value |= static_cast<uint64_t>(read_byte(cursor)) << (kBitsPerByte * index);
  }
  return value;
}

void text_format_restorer::load_run() {
  const uint64_t gap = read_varint(run_cursor_);
  const uint64_t length = read_varint(run_cursor_);
  if (gap > expected_lines_ - run_end_) {
    throw_corrupt();
  }
  run_start_ = run_end_ + gap;
  if (length == 0 || length > expected_lines_ - run_start_) {
    throw_corrupt();
  }
  run_end_ = run_start_ + length;
  --runs_left_;
}

void text_format_restorer::load_plus_entry() {
  const uint64_t gap = read_varint(plus_cursor_);
  if (gap > std::numeric_limits<uint64_t>::max() - plus_line_) {
    throw_corrupt();
  }
  plus_line_ += gap;
  if (plus_line_ >= expected_lines_) {
    throw_corrupt();
  }
  const uint8_t kind = read_byte(plus_cursor_);
  if (kind > 1) {
    throw_corrupt();
  }
  plus_has_text_ = kind == 1;
  if (plus_has_text_) {
    const uint64_t size = read_varint(plus_cursor_);
    if (size > bytes_.size() - plus_cursor_) {
      throw_corrupt();
    }
    plus_text_start_ = plus_cursor_;
    plus_text_size_ = static_cast<std::size_t>(size);
    plus_cursor_ += plus_text_size_;
  }
  plus_pending_ = true;
  --plus_left_;
}

void text_format_restorer::append_line(std::string &out,
                                       const std::string_view content) {
  while (line_ >= run_end_ && runs_left_ > 0) {
    load_run();
  }
  const bool excepted = line_ >= run_start_ && line_ < run_end_;
  const bool crlf = default_crlf_ != excepted;
  std::string_view terminator = crlf ? "\r\n" : "\n";
  if (final_terminator_ != kTerminatorNormal && line_ + 1 == expected_lines_) {
    terminator = final_terminator_ == kTerminatorBareCr ? "\r" : "";
  }
  out.append(content);
  out.append(terminator);
  if (has_checksum_) {
    checksum_ =
        extend_checksum(extend_checksum(checksum_, content), terminator);
  }
  ++line_;
}

auto text_format_restorer::restore(const std::string_view canonical)
    -> std::string {
  std::string out;
  out.reserve(canonical.size());
  std::string_view previous;
  std::string_view header;
  std::string replacement;
  std::size_t position = 0;
  while (position < canonical.size()) {
    const std::size_t newline = canonical.find('\n', position);
    if (newline == std::string_view::npos) {
      throw std::logic_error("Canonical output ends in a partial line.");
    }
    std::string_view content = canonical.substr(position, newline - position);
    position = newline + 1;
    if (default_crlf_ && !content.empty() && content.back() == '\r') {
      content.remove_suffix(1);
    }

    if (!plus_pending_ && plus_left_ > 0) {
      load_plus_entry();
    }
    std::string_view emitted = content;
    if (plus_pending_ && plus_line_ == line_) {
      if (plus_has_text_) {
        emitted =
            std::string_view(bytes_).substr(plus_text_start_, plus_text_size_);
      } else {
        replacement.clear();
        replacement.push_back('+');
        if (!default_plus_repeats_id_ && !header.empty() &&
            header.front() == '@') {
          replacement.append(header.substr(1));
        }
        emitted = replacement;
      }
      plus_pending_ = false;
    }

    append_line(out, emitted);
    if (trailing_blank_line_ && line_ + 1 == expected_lines_) {
      append_line(out, {});
    }
    header = previous;
    previous = content;
  }
  return out;
}

auto text_format_restorer::matches_original() const -> bool {
  return line_ == expected_lines_ &&
         (!has_checksum_ || checksum_ == expected_checksum_);
}

} // namespace spring
