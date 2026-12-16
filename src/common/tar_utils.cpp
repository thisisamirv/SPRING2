// Implements a small ustar + pax-restricted tar codec used by fs_utils.

#include "tar_utils.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace spring::tar {
namespace {

constexpr size_t kBlock = 512;
constexpr size_t kNameMax = 100;
constexpr size_t kPrefixMax = 155;
constexpr uint64_t kUstarSizeMax = 077777777777ULL; // 11 octal digits

uint32_t checksum_header(const std::array<char, kBlock> &header) {
  uint32_t sum = 0;
  for (size_t i = 0; i < kBlock; ++i) {
    if (i >= 148 && i < 156) {
      sum += static_cast<unsigned char>(' ');
    } else {
      sum += static_cast<unsigned char>(header[i]);
    }
  }
  return sum;
}

void write_octal(char *dst, size_t width, uint64_t value) {
  // Classic ustar: width-1 octal digits + NUL (size/mtime/mode/uid/gid).
  for (size_t i = 0; i < width; ++i)
    dst[i] = '\0';
  if (width == 0)
    return;
  char tmp[32];
  const int n =
      std::snprintf(tmp, sizeof(tmp), "%0*llo", static_cast<int>(width - 1),
                    static_cast<unsigned long long>(value));
  if (n < 0 || static_cast<size_t>(n) >= width) {
    throw std::runtime_error("Tar header field overflow.");
  }
  std::memcpy(dst, tmp, static_cast<size_t>(n));
  dst[width - 1] = '\0';
}

uint64_t parse_octal(const char *field, size_t width) {
  uint64_t value = 0;
  size_t i = 0;
  while (i < width && (field[i] == ' ' || field[i] == '\0'))
    ++i;
  for (; i < width; ++i) {
    const char c = field[i];
    if (c == '\0' || c == ' ')
      break;
    if (c < '0' || c > '7') {
      throw std::runtime_error("Invalid octal field in tar header.");
    }
    value = (value << 3) + static_cast<uint64_t>(c - '0');
  }
  return value;
}

bool is_zero_block(const std::array<char, kBlock> &block) {
  for (char c : block) {
    if (c != '\0')
      return false;
  }
  return true;
}

bool split_ustar_name(std::string_view path, std::string &name,
                      std::string &prefix) {
  name.clear();
  prefix.clear();
  if (path.size() <= kNameMax) {
    name.assign(path);
    return true;
  }
  // Prefer splitting on a path separator so name fits in 100 bytes.
  const size_t max_prefix = std::min(path.size() - 1, kPrefixMax);
  for (size_t cut = max_prefix; cut > 0; --cut) {
    if (path[cut] != '/')
      continue;
    if (path.size() - (cut + 1) > kNameMax)
      continue;
    if (cut > kPrefixMax)
      continue;
    prefix.assign(path.data(), cut);
    name.assign(path.data() + cut + 1, path.size() - cut - 1);
    return true;
  }
  return false;
}

std::string build_pax_records(std::string_view path, uint64_t size,
                              bool need_path, bool need_size) {
  std::string body;
  auto append_record = [&](std::string_view key, std::string_view value) {
    // "LEN key=value\n" where LEN includes the length digits and newline.
    for (int len_digits = 1;; ++len_digits) {
      const size_t len = static_cast<size_t>(len_digits) + 1 + key.size() + 1 +
                         value.size() + 1;
      std::string record = std::to_string(len);
      if (static_cast<int>(record.size()) != len_digits)
        continue;
      record.push_back(' ');
      record.append(key);
      record.push_back('=');
      record.append(value);
      record.push_back('\n');
      body.append(record);
      return;
    }
  };
  if (need_path)
    append_record("path", path);
  if (need_size)
    append_record("size", std::to_string(size));
  return body;
}

void parse_pax_records(std::string_view body, std::string &path, uint64_t &size,
                       bool &have_size) {
  size_t pos = 0;
  while (pos < body.size()) {
    size_t digits_end = pos;
    while (digits_end < body.size() && body[digits_end] >= '0' &&
           body[digits_end] <= '9')
      ++digits_end;
    if (digits_end == pos || digits_end >= body.size() ||
        body[digits_end] != ' ') {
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
      path.assign(value);
    } else if (key == "size") {
      size = static_cast<uint64_t>(std::stoull(std::string(value)));
      have_size = true;
    }
    pos += record_len;
  }
}

std::array<char, kBlock> make_ustar_header(std::string_view name,
                                           std::string_view prefix,
                                           uint64_t size, char typeflag,
                                           uint32_t mode) {
  std::array<char, kBlock> header{};
  if (name.size() > kNameMax || prefix.size() > kPrefixMax) {
    throw std::runtime_error("ustar name/prefix exceeds field width.");
  }
  std::memcpy(header.data(), name.data(), name.size());
  write_octal(header.data() + 100, 8, mode);
  write_octal(header.data() + 108, 8, 0); // uid
  write_octal(header.data() + 116, 8, 0); // gid
  write_octal(header.data() + 124, 12, size);
  write_octal(header.data() + 136, 12, 0); // mtime
  header[156] = typeflag;
  std::memcpy(header.data() + 257, "ustar", 5);
  header[262] = '0';
  header[263] = '0';
  if (!prefix.empty()) {
    std::memcpy(header.data() + 345, prefix.data(), prefix.size());
  }
  const uint32_t sum = checksum_header(header);
  // Checksum field: 6 octal digits, NUL, space (common ustar layout).
  std::snprintf(header.data() + 148, 8, "%06o", sum);
  header[154] = '\0';
  header[155] = ' ';
  return header;
}

} // namespace

Writer::Writer(std::string *memory_out) : memory_out_(memory_out) {
  if (memory_out_ == nullptr) {
    throw std::runtime_error("Tar writer requires a memory sink.");
  }
}

Writer::Writer(const FromFile &disk_path)
    : disk_path_(disk_path.path), file_(std::fopen(disk_path_.c_str(), "wb")) {
  if (file_ == nullptr) {
    throw std::runtime_error("Failed to open archive for writing: " +
                             disk_path_);
  }
}

Writer::~Writer() {
  if (file_ != nullptr) {
    std::fclose(static_cast<FILE *>(file_));
    file_ = nullptr;
  }
}

void Writer::write_raw(const void *data, size_t n) {
  if (n == 0)
    return;
  if (memory_out_ != nullptr) {
    memory_out_->append(static_cast<const char *>(data), n);
    return;
  }
  if (std::fwrite(data, 1, n, static_cast<FILE *>(file_)) != n) {
    throw std::runtime_error("Failed writing tar archive data.");
  }
}

void Writer::write_padding(uint64_t payload_size) {
  const uint64_t rem = payload_size % kBlock;
  if (rem == 0)
    return;
  std::array<char, kBlock> pad{};
  write_raw(pad.data(), static_cast<size_t>(kBlock - rem));
}

void Writer::write_file_entry(std::string_view archive_path, uint64_t size,
                              const std::function<void()> &write_payload) {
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
      pax_name.append(name.substr(0, std::min(name.size(), size_t{80})));
    }
    if (pax_name.size() > kNameMax)
      pax_name.resize(kNameMax);
    const auto pax_header = make_ustar_header(
        pax_name, {}, static_cast<uint64_t>(pax.size()), 'x', 0644);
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
  const auto header = make_ustar_header(name, prefix, ustar_size, '0', 0644);
  write_raw(header.data(), kBlock);
  write_payload();
  write_padding(size);
}

void Writer::add_file_bytes(std::string_view archive_path,
                            std::string_view contents) {
  write_file_entry(archive_path, static_cast<uint64_t>(contents.size()),
                   [&] { write_raw(contents.data(), contents.size()); });
}

void Writer::add_file_path(std::string_view archive_path,
                           const std::string &disk_path) {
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
  write_file_entry(archive_path, file_size, [&] {
    std::vector<char> buffer(1 << 20);
    uint64_t written = 0;
    while (input) {
      input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      const std::streamsize n = input.gcount();
      if (n <= 0)
        break;
      write_raw(buffer.data(), static_cast<size_t>(n));
      written += static_cast<uint64_t>(n);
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
  if (finished_)
    return;
  std::array<char, kBlock> zero{};
  write_raw(zero.data(), kBlock);
  write_raw(zero.data(), kBlock);
  if (file_ != nullptr) {
    if (std::fclose(static_cast<FILE *>(file_)) != 0) {
      file_ = nullptr;
      throw std::runtime_error("Failed to close tar archive.");
    }
    file_ = nullptr;
  }
  finished_ = true;
}

Reader::Reader(const FromMemory &memory) : memory_(memory.bytes) {}

Reader::Reader(const FromFile &disk_path)
    : file_(std::fopen(disk_path.path.c_str(), "rb")) {
  if (file_ == nullptr) {
    throw std::runtime_error("Failed to open archive: " + disk_path.path);
  }
}

Reader::Reader(ByteSource source) : source_(std::move(source)) {
  if (!source_) {
    throw std::runtime_error("Tar reader requires a byte source.");
  }
}

Reader::~Reader() {
  if (file_ != nullptr) {
    std::fclose(static_cast<FILE *>(file_));
    file_ = nullptr;
  }
}

size_t Reader::read_raw(char *dst, size_t n) {
  if (n == 0)
    return 0;
  if (source_) {
    return source_(dst, n);
  }
  if (file_ != nullptr) {
    return std::fread(dst, 1, n, static_cast<FILE *>(file_));
  }
  if (memory_pos_ >= memory_.size())
    return 0;
  const size_t avail = memory_.size() - memory_pos_;
  const size_t take = std::min(avail, n);
  std::memcpy(dst, memory_.data() + memory_pos_, take);
  memory_pos_ += take;
  return take;
}

void Reader::read_exact(char *dst, size_t n) {
  size_t got = 0;
  while (got < n) {
    const size_t r = read_raw(dst + got, n - got);
    if (r == 0) {
      throw std::runtime_error("Unexpected EOF in tar archive.");
    }
    got += r;
  }
}

void Reader::consume_padding(uint64_t payload_size) {
  const uint64_t rem = payload_size % kBlock;
  if (rem == 0)
    return;
  std::array<char, kBlock> pad{};
  read_exact(pad.data(), static_cast<size_t>(kBlock - rem));
}

bool Reader::parse_header(Entry &entry, uint64_t &payload_size) {
  std::array<char, kBlock> header{};
  const size_t n = read_raw(header.data(), kBlock);
  if (n == 0) {
    at_end_ = true;
    return false;
  }
  if (n != kBlock) {
    throw std::runtime_error("Truncated tar header.");
  }
  if (is_zero_block(header)) {
    // Consume optional second zero block; either way, EOF.
    std::array<char, kBlock> second{};
    const size_t n2 = read_raw(second.data(), kBlock);
    (void)n2;
    at_end_ = true;
    return false;
  }

  const uint32_t expected = checksum_header(header);
  const uint32_t actual =
      static_cast<uint32_t>(parse_octal(header.data() + 148, 8));
  if (expected != actual) {
    throw std::runtime_error("Tar header checksum mismatch.");
  }

  const char typeflag = header[156];
  payload_size = parse_octal(header.data() + 124, 12);
  entry.mode = static_cast<uint32_t>(parse_octal(header.data() + 100, 8));
  entry.size = payload_size;

  std::string name(header.data(), strnlen(header.data(), kNameMax));
  const char *prefix_field = header.data() + 345;
  const size_t prefix_len = strnlen(prefix_field, kPrefixMax);
  if (prefix_len > 0) {
    entry.path.assign(prefix_field, prefix_len);
    entry.path.push_back('/');
    entry.path.append(name);
  } else {
    entry.path = std::move(name);
  }

  if (typeflag == '5') {
    entry.type = EntryType::Directory;
  } else if (typeflag == '0' || typeflag == '\0') {
    entry.type = EntryType::Regular;
  } else if (typeflag == 'x' || typeflag == 'g') {
    // Pax extended / global header: load body and apply to the next file
    // header. Global ('g') is accepted but only path/size are honored.
    std::string pax_body(static_cast<size_t>(payload_size), '\0');
    if (payload_size > 0) {
      read_exact(pax_body.data(), static_cast<size_t>(payload_size));
    }
    consume_padding(payload_size);
    std::string pax_path;
    uint64_t pax_size = 0;
    bool have_size = false;
    parse_pax_records(pax_body, pax_path, pax_size, have_size);

    Entry next;
    uint64_t next_size = 0;
    if (!parse_header(next, next_size)) {
      throw std::runtime_error("pax header not followed by a file entry.");
    }
    if (!pax_path.empty())
      next.path = std::move(pax_path);
    if (have_size) {
      next.size = pax_size;
      next_size = pax_size;
    }
    entry = std::move(next);
    payload_size = next_size;
    return true;
  } else if (typeflag == 'L') { // GNU long name
    std::string long_name(static_cast<size_t>(payload_size), '\0');
    if (payload_size > 0) {
      read_exact(long_name.data(), static_cast<size_t>(payload_size));
    }
    consume_padding(payload_size);
    while (!long_name.empty() && long_name.back() == '\0')
      long_name.pop_back();
    Entry next;
    uint64_t next_size = 0;
    if (!parse_header(next, next_size)) {
      throw std::runtime_error("GNU long-name header not followed by entry.");
    }
    next.path = std::move(long_name);
    entry = std::move(next);
    payload_size = next_size;
    return true;
  } else {
    entry.type = EntryType::Other;
  }
  return true;
}

bool Reader::next(Entry &entry) {
  if (at_end_)
    return false;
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

std::string Reader::read_payload() {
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

size_t Reader::read_payload_chunk(char *dst, size_t n) {
  if (!have_entry_ || payload_finished_)
    return 0;
  if (remaining_payload_ == 0) {
    finish_payload();
    return 0;
  }
  const size_t take =
      static_cast<size_t>(std::min<uint64_t>(remaining_payload_, n));
  read_exact(dst, take);
  remaining_payload_ -= take;
  if (remaining_payload_ == 0) {
    finish_payload();
  }
  return take;
}

void Reader::finish_payload() {
  if (!have_entry_ || payload_finished_)
    return;
  if (remaining_payload_ != 0) {
    throw std::runtime_error("finish_payload called with unread payload.");
  }
  consume_padding(entry_payload_size_);
  payload_finished_ = true;
  have_entry_ = false;
}

void Reader::skip_payload() {
  if (!have_entry_)
    return;
  if (payload_finished_) {
    have_entry_ = false;
    return;
  }
  std::array<char, 65536> buf{};
  while (remaining_payload_ > 0) {
    const size_t chunk =
        static_cast<size_t>(std::min<uint64_t>(remaining_payload_, buf.size()));
    read_exact(buf.data(), chunk);
    remaining_payload_ -= chunk;
  }
  finish_payload();
}

} // namespace spring::tar
