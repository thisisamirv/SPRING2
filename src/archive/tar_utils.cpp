// pipeline TUs enable-all remainder DNA/archive I/O / pipeline TUs Implements a
// small ustar + pax-restricted tar codec used by fs_utils.

#include "tar_utils.h"
#include "resource/disk_manager.h"

#include "bounded_access.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <iosfwd>
#include <limits>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace spring::tar {
namespace {

constexpr size_t kBlock = 512;
constexpr size_t kNameMax = 100;
constexpr size_t kPrefixMax = 155;
constexpr size_t kModeOffset = 100;
constexpr size_t kModeFieldBytes = 8;
constexpr size_t kUidOffset = 108;
constexpr size_t kGidOffset = 116;
constexpr size_t kSizeOffset = 124;
constexpr size_t kSizeFieldBytes = 12;
constexpr size_t kMtimeOffset = 136;
constexpr size_t kChecksumOffset = 148;
constexpr size_t kChecksumFieldBytes = 8;
constexpr size_t kTypeflagOffset = 156;
constexpr size_t kMagicOffset = 257;
constexpr size_t kVersionOffset = 262;
constexpr size_t kPrefixOffset = 345;
constexpr size_t kPaxPlaceholderNameMax = 80;
constexpr size_t kFileCopyBufferBytes = std::size_t{1} << 20U;
constexpr uint64_t kUstarSizeMax = 077777777777ULL; // 11 octal digits
constexpr uint32_t kDefaultMode = 0644U;
constexpr std::string_view kUstarMagic = "ustar";
constexpr unsigned kOctalDigitBits = 3U;
constexpr unsigned kOctalDigitMask = 7U;
constexpr size_t kChecksumDigitCount = 6;

struct pax_override {
  std::string path;
  uint64_t size = 0;
  bool have_size = false;
  bool long_name = false;
};

struct ustar_header_fields {
  std::string_view name;
  std::string_view prefix;
  uint64_t size = 0;
  char typeflag = '0';
  uint32_t mode = kDefaultMode;
};

auto checksum_header(const std::array<char, kBlock> &header) -> uint32_t {
  uint32_t sum = 0;
  for (size_t index = 0; index < kBlock; ++index) {
    if (index >= kChecksumOffset &&
        index < kChecksumOffset + kChecksumFieldBytes) {
      sum += static_cast<unsigned char>(' ');
    } else {
      sum += static_cast<unsigned char>(header.at(index));
    }
  }
  return sum;
}

void write_octal(std::span<char> field, uint64_t value) {
  if (field.empty()) {
    return;
  }
  const std::size_t digit_count = field.size() - 1;
  uint64_t remaining = value;
  for (std::size_t written = 0; written < digit_count; ++written) {
    const std::size_t index = digit_count - 1 - written;
    spring::at(field, index) = static_cast<char>(
        '0' + static_cast<unsigned>(remaining & kOctalDigitMask));
    remaining >>= kOctalDigitBits;
  }
  if (remaining != 0) {
    throw std::runtime_error("Tar header field overflow.");
  }
  spring::at(field, digit_count) = '\0';
}

void write_checksum_field(std::span<char> field, uint32_t sum) {
  uint32_t remaining = sum;
  for (std::size_t index = kChecksumDigitCount; index > 0; --index) {
    spring::at(field, index - 1) = static_cast<char>(
        '0' + static_cast<unsigned>(remaining & kOctalDigitMask));
    remaining >>= kOctalDigitBits;
  }
  if (remaining != 0) {
    throw std::runtime_error("Tar header field overflow.");
  }
  spring::at(field, kChecksumDigitCount) = '\0';
  spring::at(field, kChecksumDigitCount + 1) = ' ';
}

auto parse_octal(std::span<const char> field) -> uint64_t {
  uint64_t value = 0;
  size_t index = 0;
  while (index < field.size() && (spring::at(field, index) == ' ' ||
                                  spring::at(field, index) == '\0')) {
    ++index;
  }
  for (; index < field.size(); ++index) {
    const char digit = spring::at(field, index);
    if (digit == '\0' || digit == ' ') {
      break;
    }
    if (digit < '0' || digit > '7') {
      throw std::runtime_error("Invalid octal field in tar header.");
    }
    value = (value << kOctalDigitBits) + static_cast<uint64_t>(digit - '0');
  }
  return value;
}

auto is_zero_byte(char byte) -> bool { return byte == '\0'; }

auto is_zero_block(const std::array<char, kBlock> &block) -> bool {
  return std::ranges::all_of(block, is_zero_byte);
}

auto split_ustar_name(std::string_view path, std::string &name,
                      std::string &prefix) -> bool {
  name.clear();
  prefix.clear();
  if (path.size() <= kNameMax) {
    name.assign(path);
    return true;
  }
  // Prefer splitting on a path separator so name fits in 100 bytes.
  const size_t max_prefix = std::min(path.size() - 1, kPrefixMax);
  for (size_t cut = max_prefix; cut > 0; --cut) {
    if (spring::at(path, cut) != '/') {
      continue;
    }
    if (path.size() - (cut + 1) > kNameMax) {
      continue;
    }
    if (cut > kPrefixMax) {
      continue;
    }
    prefix.assign(path.substr(0, cut));
    name.assign(path.substr(cut + 1));
    return true;
  }
  return false;
}

auto build_pax_records(std::string_view path, uint64_t size, bool need_path,
                       bool need_size) -> std::string {
  std::string body;
  auto const append_record = [&](std::string_view key,
                                 std::string_view value) -> void {
    // "LEN key=value\n" where LEN includes the length digits and newline.
    for (int len_digits = 1;; ++len_digits) {
      const size_t len = static_cast<size_t>(len_digits) + 1 + key.size() + 1 +
                         value.size() + 1;
      std::string record = std::to_string(len);
      if (std::cmp_not_equal(record.size(), len_digits)) {
        continue;
      }
      record.push_back(' ');
      record.append(key);
      record.push_back('=');
      record.append(value);
      record.push_back('\n');
      body.append(record);
      return;
    }
  };
  if (need_path) {
    append_record("path", path);
  }
  if (need_size) {
    append_record("size", std::to_string(size));
  }
  return body;
}

auto parse_pax_records(std::string_view body) -> pax_override {
  pax_override parsed;
  size_t pos = 0;
  while (pos < body.size()) {
    size_t digits_end = pos;
    while (digits_end < body.size() && spring::at(body, digits_end) >= '0' &&
           spring::at(body, digits_end) <= '9') {
      ++digits_end;
    }
    if (digits_end == pos || digits_end >= body.size() ||
        spring::at(body, digits_end) != ' ') {
      throw std::runtime_error("Malformed pax extended header.");
    }
    const size_t record_len = static_cast<size_t>(
        std::stoull(std::string(body.substr(pos, digits_end - pos))));
    if (record_len == 0 || pos + record_len > body.size()) {
      throw std::runtime_error("Invalid pax record length.");
    }
    const std::string_view record = body.substr(pos, record_len);
    const size_t key_start = digits_end - pos + 1;
    const size_t eq = record.find('=', key_start);
    if (eq == std::string_view::npos || record.back() != '\n') {
      throw std::runtime_error("Malformed pax record.");
    }
    const std::string_view key = record.substr(key_start, eq - key_start);
    const std::string_view value =
        record.substr(eq + 1, record.size() - (eq + 1) - 1);
    if (key == "path") {
      parsed.path.assign(value);
    } else if (key == "size") {
      parsed.size = static_cast<uint64_t>(std::stoull(std::string(value)));
      parsed.have_size = true;
    }
    pos += record_len;
  }
  return parsed;
}

auto header_bytes(std::array<char, kBlock> &header) -> std::span<char> {
  return {header};
}

auto make_ustar_header(const ustar_header_fields &fields)
    -> std::array<char, kBlock> {
  std::array<char, kBlock> header{};
  if (fields.name.size() > kNameMax || fields.prefix.size() > kPrefixMax) {
    throw std::runtime_error("ustar name/prefix exceeds field width.");
  }
  std::ranges::copy(fields.name, header.begin());
  write_octal(header_bytes(header).subspan(kModeOffset, kModeFieldBytes),
              fields.mode);
  write_octal(header_bytes(header).subspan(kUidOffset, kModeFieldBytes), 0);
  write_octal(header_bytes(header).subspan(kGidOffset, kModeFieldBytes), 0);
  write_octal(header_bytes(header).subspan(kSizeOffset, kSizeFieldBytes),
              fields.size);
  write_octal(header_bytes(header).subspan(kMtimeOffset, kSizeFieldBytes), 0);
  header.at(kTypeflagOffset) = fields.typeflag;
  std::ranges::copy(
      kUstarMagic,
      header_bytes(header).subspan(kMagicOffset, kUstarMagic.size()).begin());
  header.at(kVersionOffset) = '0';
  header.at(kVersionOffset + 1) = '0';
  if (!fields.prefix.empty()) {
    std::ranges::copy(fields.prefix,
                      header_bytes(header)
                          .subspan(kPrefixOffset, fields.prefix.size())
                          .begin());
  }
  const uint32_t sum = checksum_header(header);
  // Checksum field: 6 octal digits, NUL, space (common ustar layout).
  write_checksum_field(
      header_bytes(header).subspan(kChecksumOffset, kChecksumFieldBytes), sum);
  return header;
}

auto field_view(const std::array<char, kBlock> &header, size_t offset,
                size_t width) -> std::span<const char> {
  return std::span<const char>(header).subspan(offset, width);
}

auto combine_openmode(std::ios::openmode left, std::ios::openmode right)
    -> std::ios::openmode {
  return static_cast<std::ios::openmode>(static_cast<unsigned>(left) |
                                         static_cast<unsigned>(right));
}

auto path_from_ustar_header(const std::array<char, kBlock> &header)
    -> std::string {
  const auto name_field = field_view(header, 0, kNameMax);
  const auto name_end = std::ranges::find(name_field, '\0');
  std::string name(name_field.begin(), name_end);
  const auto prefix_field = field_view(header, kPrefixOffset, kPrefixMax);
  const auto prefix_end = std::ranges::find(prefix_field, '\0');
  if (prefix_end == prefix_field.begin()) {
    return name;
  }
  std::string path(prefix_field.begin(), prefix_end);
  path.push_back('/');
  path.append(name);
  return path;
}

void apply_pending_overrides(Entry &entry, uint64_t &payload_size,
                             const std::vector<pax_override> &pending) {
  for (const pax_override &item : std::views::reverse(pending)) {
    if (item.long_name || !item.path.empty()) {
      entry.path = item.path;
    }
    if (item.have_size) {
      entry.size = item.size;
      payload_size = item.size;
    }
  }
}

void ensure_special_header_followed(const std::vector<pax_override> &pending) {
  if (pending.empty()) {
    return;
  }
  throw std::runtime_error(pending.back().long_name
                               ? "GNU long-name header not followed by entry."
                               : "pax header not followed by a file entry.");
}

} // namespace

Writer::Writer(std::string *memory_out) : memory_out_(memory_out) {
  if (memory_out_ == nullptr) {
    throw std::runtime_error("Tar writer requires a memory sink.");
  }
}

Writer::Writer(const FromFile &disk_path) : disk_path_(disk_path.path()) {
  file_.open(disk_path_,
             combine_openmode(combine_openmode(std::ios::binary, std::ios::out),
                              std::ios::trunc));
  if (!file_.is_open()) {
    throw std::runtime_error("Failed to open archive for writing: " +
                             disk_path_);
  }
}

Writer::~Writer() = default;

void Writer::write_raw(const void *data, size_t byte_count) {
  if (byte_count == 0) {
    return;
  }
  if (byte_count > std::numeric_limits<uint64_t>::max() - position_) {
    throw std::runtime_error("Tar output position overflow.");
  }
  if (memory_out_ != nullptr) {
    memory_out_->append(static_cast<const char *>(data), byte_count);
  } else {
    spring::write_disk_bytes(
        file_, disk_path_,
        std::string_view(static_cast<const char *>(data), byte_count));
  }
  position_ += byte_count;
}

void Writer::write_padding(uint64_t payload_size) {
  const uint64_t rem = payload_size % kBlock;
  if (rem == 0) {
    return;
  }
  std::array<char, kBlock> pad{};
  write_raw(pad.data(), static_cast<size_t>(kBlock - rem));
}

auto Writer::write_file_entry(std::string_view archive_path, uint64_t size,
                              const std::function<void()> &write_payload)
    -> uint64_t {
  if (finished_) {
    throw std::runtime_error("Tar writer already finished.");
  }
  if (archive_path.empty()) {
    throw std::runtime_error("Tar entry path must not be empty.");
  }

  std::string name;
  std::string prefix;
  const bool fits_ustar = split_ustar_name(archive_path, name, prefix);
  const bool need_size = size > kUstarSizeMax;
  const bool need_path = !fits_ustar;

  if (need_path || need_size) {
    const std::string pax =
        build_pax_records(archive_path, size, need_path, need_size);
    std::string pax_name = "PaxHeader/";
    if (name.empty()) {
      pax_name.append("data");
    } else {
      pax_name.append(
          name.substr(0, std::min(name.size(), kPaxPlaceholderNameMax)));
    }
    if (pax_name.size() > kNameMax) {
      pax_name.resize(kNameMax);
    }
    const auto pax_header = make_ustar_header(ustar_header_fields{
        .name = pax_name,
        .prefix = {},
        .size = static_cast<uint64_t>(pax.size()),
        .typeflag = 'x',
        .mode = kDefaultMode,
    });
    write_raw(pax_header.data(), kBlock);
    write_raw(pax.data(), pax.size());
    write_padding(static_cast<uint64_t>(pax.size()));
  }

  // When path is in pax, ustar name can be a truncated placeholder.
  if (!fits_ustar) {
    name.assign(
        archive_path.substr(0, std::min(archive_path.size(), kNameMax)));
    prefix.clear();
  }
  const uint64_t ustar_size = need_size ? 0 : size;
  const auto header = make_ustar_header(ustar_header_fields{
      .name = name,
      .prefix = prefix,
      .size = ustar_size,
      .typeflag = '0',
      .mode = kDefaultMode,
  });
  write_raw(header.data(), kBlock);
  const uint64_t payload_offset = position_;
  write_payload();
  write_padding(size);
  return payload_offset;
}

auto Writer::add_file_bytes(std::string_view archive_path,
                            std::string_view contents) -> uint64_t {
  return write_file_entry(archive_path, static_cast<uint64_t>(contents.size()),
                          [&] { write_raw(contents.data(), contents.size()); });
}

auto Writer::add_file_source(std::string_view archive_path, uint64_t size,
                             const ByteSource &source) -> uint64_t {
  return write_file_entry(archive_path, size, [&] {
    std::vector<char> buffer(kFileCopyBufferBytes);
    uint64_t remaining = size;
    while (remaining > 0) {
      const auto requested = static_cast<std::size_t>(
          std::min<uint64_t>(remaining, buffer.size()));
      const auto count = source(buffer.data(), requested);
      if (count == 0 || count > requested) {
        throw std::runtime_error("Invalid or truncated tar input for '" +
                                 std::string(archive_path) + "'.");
      }
      write_raw(buffer.data(), count);
      remaining -= count;
    }
  });
}

auto Writer::add_file_path(std::string_view archive_path,
                           const std::string &disk_path) -> uint64_t {
  std::error_code ec;
  const uint64_t file_size = std::filesystem::file_size(disk_path, ec);
  if (ec) {
    throw std::runtime_error("Failed to stat archive input '" + disk_path +
                             "': " + ec.message());
  }
  std::ifstream input(disk_path, std::ios::binary);
  if (!input.is_open()) {
    throw std::runtime_error("Failed to open archive input '" + disk_path +
                             "'.");
  }
  return write_file_entry(archive_path, file_size, [&] {
    std::vector<char> buffer(kFileCopyBufferBytes);
    uint64_t written = 0;
    while (input) {
      input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      const std::streamsize bytes_read = input.gcount();
      if (bytes_read <= 0) {
        break;
      }
      write_raw(buffer.data(), static_cast<size_t>(bytes_read));
      written += static_cast<uint64_t>(bytes_read);
    }
    if (!input.eof() && input.fail()) {
      throw std::runtime_error("Failed reading archive input '" + disk_path +
                               "'.");
    }
    if (written != file_size) {
      throw std::runtime_error("Short read for archive input '" + disk_path +
                               "'.");
    }
  });
}

void Writer::finish() {
  if (finished_) {
    return;
  }
  std::array<char, kBlock> zero{};
  write_raw(zero.data(), kBlock);
  write_raw(zero.data(), kBlock);
  if (file_.is_open()) {
    file_.flush();
    file_.close();
    if (file_.fail()) {
      throw std::runtime_error("Failed to close tar archive.");
    }
  }
  finished_ = true;
}

Reader::Reader(const FromMemory &memory) : memory_(memory.bytes()) {}

Reader::Reader(const FromFile &disk_path) {
  file_.open(disk_path.path(),
             combine_openmode(std::ios::binary, std::ios::in));
  if (!file_.is_open()) {
    throw std::runtime_error("Failed to open archive: " + disk_path.path());
  }
}

Reader::Reader(ByteSource source, ByteSkip skip)
    : source_(std::move(source)), skip_(std::move(skip)) {
  if (!source_) {
    throw std::runtime_error("Tar reader requires a byte source.");
  }
}

Reader::~Reader() = default;

auto Reader::read_raw(char *dst, size_t byte_count) -> size_t {
  if (byte_count == 0) {
    return 0;
  }
  size_t bytes_read = 0;
  if (source_) {
    bytes_read = source_(dst, byte_count);
    if (bytes_read > byte_count) {
      throw std::runtime_error("Tar source returned too many bytes.");
    }
  } else if (file_.is_open()) {
    file_.read(dst, static_cast<std::streamsize>(byte_count));
    bytes_read = static_cast<size_t>(file_.gcount());
    if (file_.bad()) {
      throw std::runtime_error("Failed reading tar archive.");
    }
    file_.clear();
  } else if (memory_pos_ < memory_.size()) {
    const size_t avail = memory_.size() - memory_pos_;
    bytes_read = std::min(avail, byte_count);
    const std::span<const char> memory(memory_);
    std::memcpy(dst, memory.subspan(memory_pos_, bytes_read).data(),
                bytes_read);
    memory_pos_ += bytes_read;
  }
  if (bytes_read > std::numeric_limits<uint64_t>::max() - position_) {
    throw std::runtime_error("Tar input position overflow.");
  }
  position_ += bytes_read;
  return bytes_read;
}

void Reader::read_exact(char *dst, size_t byte_count) {
  const std::span<char> destination(dst, byte_count);
  size_t got = 0;
  while (got < byte_count) {
    const size_t bytes_read =
        read_raw(destination.subspan(got).data(), byte_count - got);
    if (bytes_read == 0) {
      throw std::runtime_error("Unexpected EOF in tar archive.");
    }
    got += bytes_read;
  }
}

void Reader::consume_padding(uint64_t payload_size) {
  const uint64_t rem = payload_size % kBlock;
  if (rem == 0) {
    return;
  }
  std::array<char, kBlock> pad{};
  read_exact(pad.data(), static_cast<size_t>(kBlock - rem));
}

auto Reader::parse_header(Entry &entry, uint64_t &payload_size) -> bool {
  std::vector<pax_override> pending;
  while (true) {
    std::array<char, kBlock> header{};
    const size_t bytes_read = read_raw(header.data(), kBlock);
    if (bytes_read == 0) {
      ensure_special_header_followed(pending);
      at_end_ = true;
      return false;
    }
    if (bytes_read != kBlock) {
      throw std::runtime_error("Truncated tar header.");
    }
    if (is_zero_block(header)) {
      ensure_special_header_followed(pending);
      std::array<char, kBlock> second{};
      (void)read_raw(second.data(), kBlock);
      at_end_ = true;
      return false;
    }

    const uint32_t expected = checksum_header(header);
    const auto actual = static_cast<uint32_t>(
        parse_octal(field_view(header, kChecksumOffset, kChecksumFieldBytes)));
    if (expected != actual) {
      throw std::runtime_error("Tar header checksum mismatch.");
    }

    const char typeflag = header.at(kTypeflagOffset);
    payload_size =
        parse_octal(field_view(header, kSizeOffset, kSizeFieldBytes));
    entry.mode = static_cast<uint32_t>(
        parse_octal(field_view(header, kModeOffset, kModeFieldBytes)));
    entry.size = payload_size;

    entry.path = path_from_ustar_header(header);

    if (typeflag == 'x' || typeflag == 'g') {
      std::string pax_body(static_cast<size_t>(payload_size), '\0');
      if (payload_size > 0) {
        read_exact(pax_body.data(), static_cast<size_t>(payload_size));
      }
      consume_padding(payload_size);
      pax_override parsed = parse_pax_records(pax_body);
      pending.push_back(std::move(parsed));
      continue;
    }
    if (typeflag == 'L') {
      std::string long_name(static_cast<size_t>(payload_size), '\0');
      if (payload_size > 0) {
        read_exact(long_name.data(), static_cast<size_t>(payload_size));
      }
      consume_padding(payload_size);
      while (!long_name.empty() && long_name.back() == '\0') {
        long_name.pop_back();
      }
      pax_override parsed;
      parsed.path = std::move(long_name);
      parsed.long_name = true;
      pending.push_back(std::move(parsed));
      continue;
    }

    apply_pending_overrides(entry, payload_size, pending);
    entry.payload_offset = position_;
    if (typeflag == '5') {
      entry.type = EntryType::Directory;
    } else if (typeflag == '0' || typeflag == '\0') {
      entry.type = EntryType::Regular;
    } else {
      entry.type = EntryType::Other;
    }
    return true;
  }
}

auto Reader::next(Entry &entry) -> bool {
  if (at_end_) {
    return false;
  }
  if (have_entry_) {
    skip_payload();
  }
  uint64_t payload = 0;
  if (!parse_header(entry, payload)) {
    have_entry_ = false;
    remaining_payload_ = 0;
    return false;
  }
  remaining_payload_ = payload;
  entry_payload_size_ = payload;
  have_entry_ = true;
  payload_finished_ = false;
  return true;
}

auto Reader::read_payload() -> std::string {
  if (!have_entry_) {
    throw std::runtime_error("No current tar entry to read.");
  }
  std::string out(static_cast<size_t>(remaining_payload_), '\0');
  if (remaining_payload_ > 0) {
    read_exact(out.data(), static_cast<size_t>(remaining_payload_));
  }
  remaining_payload_ = 0;
  finish_payload();
  return out;
}

auto Reader::read_payload_chunk(char *dst, size_t byte_count) -> size_t {
  if (!have_entry_ || payload_finished_) {
    return 0;
  }
  if (remaining_payload_ == 0) {
    finish_payload();
    return 0;
  }
  const auto take =
      static_cast<size_t>(std::min<uint64_t>(remaining_payload_, byte_count));
  read_exact(dst, take);
  remaining_payload_ -= take;
  if (remaining_payload_ == 0) {
    finish_payload();
  }
  return take;
}

void Reader::finish_payload() {
  if (!have_entry_ || payload_finished_) {
    return;
  }
  if (remaining_payload_ != 0) {
    throw std::runtime_error("finish_payload called with unread payload.");
  }
  consume_padding(entry_payload_size_);
  payload_finished_ = true;
  have_entry_ = false;
}

void Reader::skip_raw(uint64_t byte_count) {
  if (byte_count == 0) {
    return;
  }
  if (byte_count > std::numeric_limits<uint64_t>::max() - position_) {
    throw std::runtime_error("Tar input position overflow.");
  }
  if (source_ && skip_) {
    skip_(byte_count);
    position_ += byte_count;
    return;
  }
  if (file_.is_open()) {
    const auto start = file_.tellg();
    if (start != std::streampos(-1)) {
      file_.seekg(0, std::ios::end);
      const auto end = file_.tellg();
      if (end == std::streampos(-1) || end < start) {
        throw std::runtime_error("Failed seeking tar archive.");
      }
      if (std::cmp_greater(byte_count, end - start)) {
        throw std::runtime_error("Unexpected EOF in tar archive.");
      }
      if (byte_count >
          static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())) {
        throw std::runtime_error("Tar input position overflow.");
      }
      file_.seekg(start + static_cast<std::streamoff>(byte_count));
      if (!file_) {
        throw std::runtime_error("Failed seeking tar archive.");
      }
      position_ += byte_count;
      return;
    }
    file_.clear();
  }
  if (!source_ && !file_.is_open()) {
    if (byte_count > memory_.size() - memory_pos_) {
      throw std::runtime_error("Unexpected EOF in tar archive.");
    }
    memory_pos_ += static_cast<size_t>(byte_count);
    position_ += byte_count;
    return;
  }
  constexpr std::size_t kSkipBufferBytes = 65536;
  std::array<char, kSkipBufferBytes> buf{};
  while (byte_count > 0) {
    const size_t chunk =
        static_cast<size_t>(std::min<uint64_t>(byte_count, buf.size()));
    read_exact(buf.data(), chunk);
    byte_count -= chunk;
  }
}

void Reader::skip_payload_chunk(uint64_t byte_count) {
  if (!have_entry_ || byte_count > remaining_payload_) {
    throw std::runtime_error("Unexpected EOF in tar archive.");
  }
  skip_raw(byte_count);
  remaining_payload_ -= byte_count;
  if (remaining_payload_ == 0) {
    finish_payload();
  }
}

void Reader::skip_payload() {
  if (!have_entry_) {
    return;
  }
  if (payload_finished_) {
    have_entry_ = false;
    return;
  }
  skip_payload_chunk(remaining_payload_);
}

} // namespace spring::tar
