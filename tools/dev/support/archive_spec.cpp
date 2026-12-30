#include "archive_spec.h"
#include "archive_spec_digest.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace archive_spec {
namespace {
constexpr std::size_t kBlock = 512;
constexpr std::size_t kMaxString = std::size_t{16} * 1024U * 1024U;
constexpr std::uint32_t kMagic = 0x32505343;
constexpr int kOctalBase = 8;
constexpr int kDecimalBase = 10;
constexpr unsigned char kAsciiLimit = 0x80U;
constexpr unsigned char kUtf8TwoByteFirst = 0xc2U;
constexpr unsigned char kUtf8TwoByteLast = 0xdfU;
constexpr unsigned char kUtf8ThreeByteFirst = 0xe0U;
constexpr unsigned char kUtf8ThreeByteLast = 0xefU;
constexpr unsigned char kUtf8FourByteFirst = 0xf0U;
constexpr unsigned char kUtf8FourByteLast = 0xf4U;
constexpr unsigned char kUtf8ContinuationLast = 0xbfU;
constexpr unsigned char kUtf8ThreeByteMinimumSecond = 0xa0U;
constexpr unsigned char kUtf8SurrogateLead = 0xedU;
constexpr unsigned char kUtf8SurrogateMaximumSecond = 0x9fU;
constexpr unsigned char kUtf8FourByteMinimumSecond = 0x90U;
constexpr unsigned char kUtf8MaximumSecond = 0x8fU;
constexpr std::size_t kTarChecksumOffset = 148;
constexpr std::size_t kTarChecksumBytes = 8;
constexpr std::size_t kTarSizeOffset = 124;
constexpr std::size_t kTarSizeBytes = 12;
constexpr std::size_t kTarTypeOffset = kTarChecksumOffset + kTarChecksumBytes;
constexpr std::uint64_t kTarChecksumSpace = 0x20U;
constexpr std::size_t kLegacyHeaderFieldsBytes =
    8 + 12 + 4 + 8 + 4 + 2 + 4 + 4 + 4;
constexpr std::size_t kQualityTableBytes = std::size_t{8} * 1024 * 2;
constexpr std::size_t kLegacyReadFieldsBytes = 2 + 2 + 8 + 2 + 2;
constexpr std::size_t kLegacyReadNamesBytes = 2 + 4 + 16 + 16 + 8;
constexpr std::size_t kDigestBytes = 24;
constexpr std::size_t kLegacyEmptyCpBytes = 64;
constexpr std::size_t kMaxArchiveDepth = 100;
constexpr unsigned int kBitsPerByte = 8;
using Members = std::map<std::string, std::string_view>;

[[noreturn]] void fail(const std::string &message) {
  throw std::runtime_error(message);
}

auto trim(std::string_view text) -> std::string_view {
  while (!text.empty() &&
         std::isspace(static_cast<unsigned char>(text.front())) != 0) {
    text.remove_prefix(1);
  }
  while (!text.empty() &&
         std::isspace(static_cast<unsigned char>(text.back())) != 0) {
    text.remove_suffix(1);
  }
  return text;
}

auto integer(std::string_view text, int base) -> std::uint64_t {
  if (text.empty()) {
    fail("Invalid integer in archive metadata");
  }
  std::uint64_t result = 0;
  const auto *const begin = std::to_address(text.begin());
  const auto *const end = std::to_address(text.end());
  const auto parsed = std::from_chars(begin, end, result, base);
  if (parsed.ec != std::errc{} || parsed.ptr != end) {
    fail("Invalid integer in archive metadata");
  }
  return result;
}

auto utf8(std::string_view text, bool replace_invalid) -> std::string {
  std::string result;
  for (std::size_t pos = 0; pos < text.size();) {
    const auto lead = static_cast<unsigned char>(text.at(pos));
    std::size_t length = 0;
    if (lead < kAsciiLimit) {
      length = 1;
    } else if (lead >= kUtf8TwoByteFirst && lead <= kUtf8TwoByteLast) {
      length = 2;
    } else if (lead >= kUtf8ThreeByteFirst && lead <= kUtf8ThreeByteLast) {
      length = 3;
    } else if (lead >= kUtf8FourByteFirst && lead <= kUtf8FourByteLast) {
      length = 4;
    }
    std::size_t valid = length == 0 ? 0 : 1;
    while (valid < length && pos + valid < text.size()) {
      const auto next = static_cast<unsigned char>(text.at(pos + valid));
      if (next < kAsciiLimit || next > kUtf8ContinuationLast ||
          (valid == 1 &&
           ((lead == kUtf8ThreeByteFirst &&
             next < kUtf8ThreeByteMinimumSecond) ||
            (lead == kUtf8SurrogateLead &&
             next > kUtf8SurrogateMaximumSecond) ||
            (lead == kUtf8FourByteFirst && next < kUtf8FourByteMinimumSecond) ||
            (lead == kUtf8FourByteLast && next > kUtf8MaximumSecond)))) {
        break;
      }
      ++valid;
    }
    if (length != 0 && valid == length) {
      result.append(text.substr(pos, length));
      pos += length;
    } else {
      if (!replace_invalid) {
        fail("Invalid UTF-8 in archive metadata");
      }
      result += "\xef\xbf\xbd";
      pos += std::max<std::size_t>(valid, 1);
    }
  }
  return result;
}

auto octal(std::string_view field) -> std::uint64_t {
  field = field.substr(0, field.find('\0'));
  field = trim(field);
  return field.empty() ? 0 : integer(field, kOctalBase);
}

auto pax_records(std::string_view payload)
    -> std::map<std::string, std::string> {
  std::map<std::string, std::string> records;
  std::size_t pos = 0;
  while (pos < payload.size()) {
    const auto space = payload.find(' ', pos);
    if (space == std::string_view::npos) {
      fail("malformed pax record");
    }
    const auto length = integer(payload.substr(pos, space - pos), kDecimalBase);
    if (length <= space - pos + 1 || length > payload.size() - pos) {
      fail("malformed pax record");
    }
    auto record = payload.substr(space + 1, pos + length - space - 1);
    if (record.back() != '\n') {
      fail("malformed pax record");
    }
    record.remove_suffix(1);
    const auto equals = record.find('=');
    records[utf8(record.substr(0, equals), false)] =
        equals == std::string_view::npos
            ? ""
            : utf8(record.substr(equals + 1), false);
    pos += static_cast<std::size_t>(length);
  }
  return records;
}

auto read_tar(std::string_view data) -> Members {
  Members members;
  std::map<std::string, std::string> pax;
  std::size_t pos = 0;
  while (data.size() - pos >= kBlock) {
    const auto header = data.substr(pos, kBlock);
    if (header.find_first_not_of('\0') == std::string_view::npos) {
      return members;
    }
    std::uint64_t checksum = kTarChecksumBytes * kTarChecksumSpace;
    for (std::size_t index = 0; index < header.size(); ++index) {
      if (index < kTarChecksumOffset || index >= kTarTypeOffset) {
        checksum += static_cast<unsigned char>(header.at(index));
      }
    }
    if (octal(header.substr(kTarChecksumOffset, kTarChecksumBytes)) !=
        checksum) {
      fail("tar header checksum mismatch at offset " + std::to_string(pos));
    }
    const auto name_field = header.substr(0, 100);
    std::string name = utf8(name_field.substr(0, name_field.find('\0')), false);
    auto size = octal(header.substr(kTarSizeOffset, kTarSizeBytes));
    const char type = header.at(kTarTypeOffset);
    pos += kBlock;
    if (type == 'x' || type == 'g') {
      if (size > data.size() - pos) {
        fail("truncated pax member");
      }
      if (type == 'x') {
        pax = pax_records(data.substr(pos, static_cast<std::size_t>(size)));
      }
    } else {
      if (pax.contains("size")) {
        size = integer(pax.at("size"), kDecimalBase);
      }
      if (pax.contains("path")) {
        name = pax.at("path");
      }
      pax.clear();
      while (name.starts_with("./")) {
        name.erase(0, 2);
      }
      if (type == '5') {
        continue;
      }
      if (type != '0' && type != '\0') {
        fail("unsupported tar typeflag for " + name);
      }
      if (size > data.size() - pos) {
        fail("truncated tar member " + name);
      }
      if (!members
               .emplace(name, data.substr(pos, static_cast<std::size_t>(size)))
               .second) {
        fail("duplicate member names");
      }
    }
    if (size > data.size() - pos) {
      fail("truncated tar member");
    }
    const auto padding = (kBlock - (size % kBlock)) % kBlock;
    if (padding > data.size() - pos - size) {
      fail("truncated tar member padding");
    }
    pos += static_cast<std::size_t>(size + padding);
  }
  fail("missing tar end-of-archive marker");
}

auto lines(std::string_view text) -> std::vector<std::string_view> {
  std::vector<std::string_view> result;
  while (!text.empty()) {
    const auto end = text.find('\n');
    auto line = text.substr(0, end);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    result.push_back(line);
    if (end == std::string_view::npos) {
      break;
    }
    text.remove_prefix(end + 1);
  }
  return result;
}

void check_integrity(const Members &members) {
  const auto content = members.at("integrity.meta");
  if (std::ranges::any_of(content, [](char byte) {
        return static_cast<unsigned char>(byte) >= kAsciiLimit;
      })) {
    fail("integrity.meta is not ASCII");
  }
  const auto meta = lines(content);
  if (meta.empty() || meta.front() != "version=SPRING2_INTEGRITY_V1") {
    fail("integrity.meta has an unknown version line");
  }
  if (meta.size() < 2 || !meta.at(1).starts_with("root=")) {
    fail("integrity.meta lacks a root line");
  }
  const auto root = meta.at(1).substr(5);
  std::map<std::string, std::string> declared;
  std::string previous;
  for (std::size_t index = 2; index < meta.size(); ++index) {
    auto line = meta.at(index);
    if (!line.starts_with("member=")) {
      fail("unexpected integrity.meta line");
    }
    line.remove_prefix(std::string_view("member=").size());
    const auto tab = line.find('\t');
    const std::string name(line.substr(0, tab));
    const std::string digest(
        tab == std::string_view::npos ? "" : line.substr(tab + 1));
    if (!declared.emplace(name, digest).second) {
      fail("duplicate integrity entry: " + name);
    }
    if (index > 2 && name < previous) {
      fail("integrity.meta members are not sorted");
    }
    previous = name;
  }
  if (declared.size() + 1 != members.size()) {
    fail("integrity.meta member set differs from archive");
  }
  std::string combined;
  for (const auto &[name, digest] : declared) {
    if (std::ranges::any_of(name, [](char byte) {
          return static_cast<unsigned char>(byte) >= kAsciiLimit;
        })) {
      fail("integrity member name is not ASCII");
    }
    const auto member = members.find(name);
    if (member == members.end() || name == "integrity.meta") {
      fail("integrity.meta member set differs from archive");
    }
    if (sha256(member->second) != digest) {
      fail("SHA-256 mismatch for " + name);
    }
    combined += name;
    combined += '\n';
    combined += digest;
    combined += '\n';
  }
  if (sha256(combined) != root) {
    fail("integrity root digest mismatch");
  }
}

auto check_bundle(const Members &members)
    -> std::map<std::string, std::string> {
  std::map<std::string, std::string> bundle;
  const auto content = utf8(members.at("bundle.meta"), false);
  for (const auto line : lines(content)) {
    const auto equals = line.find('=');
    if (equals != std::string_view::npos) {
      bundle[std::string(trim(line.substr(0, equals)))] =
          std::string(trim(line.substr(equals + 1)));
    }
  }
  const auto value = [&](const std::string &key) -> std::string {
    const auto found = bundle.find(key);
    return found == bundle.end() ? "" : found->second;
  };
  const auto flag = [&](const std::string &key) { return value(key) == "1"; };
  if (value("version") != "SPRING2_BUNDLE_V1") {
    fail("bundle.meta has an unknown version");
  }
  for (const auto *key : {"read_archive", "r1_name"}) {
    if (value(key).empty()) {
      fail(std::string("bundle.meta lacks ") + key);
    }
  }
  const auto alias = value("read3_alias_source");
  if (!alias.empty() && alias != "R1" && alias != "R2") {
    fail("bundle.meta read3_alias_source must be R1 or R2");
  }
  const std::array<std::string, 3> crcs = {
      value("read3_alias_sequence_crc"),
      value("read3_alias_quality_crc"),
      value("read3_alias_id_crc"),
  };
  if (flag("read3_alias_digests") ||
      std::ranges::any_of(crcs, [](const auto &crc) { return !crc.empty(); })) {
    for (const auto &crc : crcs) {
      if (crc.empty()) {
        fail("bundle.meta alias digests need all three CRCs");
      }
      if (integer(crc, kDecimalBase) >
          std::numeric_limits<std::uint32_t>::max()) {
        fail("bundle.meta alias CRCs must be uint32 decimals");
      }
    }
    if (alias.empty()) {
      fail("bundle.meta alias digests need an alias source");
    }
  }
  if (flag("has_r3")) {
    if (value("r3_name").empty()) {
      fail("bundle.meta has_r3 without r3_name");
    }
    if (value("read3_archive").empty() == alias.empty()) {
      fail("bundle.meta R3 needs exactly one of archive or alias");
    }
  }
  if (flag("has_i2") && !flag("has_index")) {
    fail("bundle.meta has_i2 without has_index");
  }
  if (flag("has_index") &&
      (value("index_archive").empty() || value("i1_name").empty())) {
    fail("bundle.meta has_index without index_archive or i1_name");
  }
  if (flag("has_i2") && value("i2_name").empty()) {
    fail("bundle.meta has_i2 without i2_name");
  }
  std::vector<std::string> referenced{value("read_archive")};
  if (flag("has_r3") && !value("read3_archive").empty()) {
    referenced.push_back(value("read3_archive"));
  }
  if (flag("has_index")) {
    referenced.push_back(value("index_archive"));
  }
  for (const auto &name : referenced) {
    if (!members.contains(name)) {
      fail("bundle.meta references missing member " + name);
    }
  }
  return bundle;
}

class Cursor {
public:
  explicit Cursor(std::string_view bytes) : bytes_(bytes) {}
  [[nodiscard]] auto remaining() const -> std::size_t {
    return bytes_.size() - pos_;
  }
  auto take(std::size_t count) -> std::string_view {
    if (count > remaining()) {
      fail("cp.bin is truncated");
    }
    const auto result = bytes_.substr(pos_, count);
    pos_ += count;
    return result;
  }
  auto byte() -> unsigned char {
    return static_cast<unsigned char>(take(1).front());
  }
  auto boolean() -> bool { return byte() != 0; }
  auto u32() -> std::uint32_t {
    const auto data = take(4);
    std::uint32_t result = 0;
    for (std::size_t index = 0; index < 4; ++index) {
      result |=
          static_cast<std::uint32_t>(static_cast<unsigned char>(data.at(index)))
          << (index * kBitsPerByte);
    }
    return result;
  }
  auto text() -> std::string {
    const auto size = u32();
    if (size > kMaxString) {
      fail("string length exceeds 16 MiB");
    }
    return utf8(take(size), true);
  }

private:
  std::string_view bytes_;
  std::size_t pos_ = 0;
};

auto parse_cp(std::string_view data) -> Params {
  Params params;
  Cursor cursor(data);
  if (data.size() >= 4) {
    Cursor probe(data);
    if (probe.u32() == kMagic) {
      cursor.take(4);
      params.format_version = cursor.u32();
    }
  }
  if (params.format_version > 3) {
    fail("unsupported cp.bin format version " +
         std::to_string(params.format_version));
  }
  params.paired_end = cursor.boolean();
  params.preserve_order = cursor.boolean();
  params.preserve_quality = cursor.boolean();
  params.preserve_id = cursor.boolean();
  params.long_flag = cursor.boolean();
  cursor.take(3);
  cursor.take(kLegacyHeaderFieldsBytes);
  params.compression_level = static_cast<std::int32_t>(cursor.u32());
  cursor.take(kQualityTableBytes);
  cursor.take(1);
  cursor.text();
  cursor.text();
  params.note = cursor.text();
  params.fasta_mode = cursor.boolean();
  cursor.take(kLegacyReadFieldsBytes);
  cursor.text();
  cursor.text();
  cursor.take(kLegacyReadNamesBytes);

  if (params.format_version >= 2) {
    const auto length = cursor.u32();
    if (length > kMaxString) {
      fail("extension trailer exceeds 16 MiB");
    }
    Cursor trailer(cursor.take(length));
    if (cursor.remaining() != 0) {
      fail("bytes follow the v2 extension trailer");
    }
    if (trailer.boolean()) {
      trailer.take(kDigestBytes);
      params.digests_present = true;
    }
    params.assay = trailer.text();
    trailer.text();
    params.compressor_version = trailer.text();
    trailer.take(1 + 4 + 1 + 1 + 1 + 1 + 4 + 1 + 1 + 1 + 2 + 2);
    params.digest_length_framed = trailer.boolean();
    if (trailer.remaining() != 0) {
      trailer.take(1);
    }
    if (trailer.remaining() != 0) {
      const auto escape = trailer.take(1);
      if (escape != "C" && escape != "G") {
        fail("invalid bisulfite ternary escape base");
      }
    }
    if (trailer.remaining() != 0) {
      fail("extension trailer has trailing junk");
    }
  } else if (cursor.remaining() != 0) {
    cursor.take(kDigestBytes);
    params.digests_present = true;
    if (cursor.remaining() != 0) {
      params.assay = cursor.text();
    }
    if (cursor.remaining() != 0) {
      cursor.text();
    }
    if (cursor.remaining() != 0) {
      params.compressor_version = cursor.text();
    }
    for (const auto size : {5U, 1U, 1U, 1U, 5U, 1U, 1U, 1U, 4U}) {
      if (cursor.remaining() == 0) {
        return params;
      }
      cursor.take(size);
    }
    if (cursor.remaining() != 0) {
      params.digest_length_framed = cursor.boolean();
    }
  }
  return params;
}

void check_members(std::string_view data, const std::string &label,
                   std::vector<Result> &results) {
  struct PendingMember {
    std::string_view data;
    std::string label;
    std::size_t depth{};
  };
  std::vector<PendingMember> pending{
      {.data = data, .label = label, .depth = 0},
  };
  while (!pending.empty()) {
    const auto current = std::move(pending.back());
    pending.pop_back();
    if (current.depth > kMaxArchiveDepth) {
      fail("archive nesting is too deep");
    }
    const auto members = read_tar(current.data);
    if (members.contains("bundle.meta")) {
      const auto bundle = check_bundle(members);
      if (members.contains("integrity.meta")) {
        check_integrity(members);
      }
      // The stack visits reads, read3, and index in that order.
      for (const auto *key :
           {"index_archive", "read3_archive", "read_archive"}) {
        const auto entry = bundle.find(key);
        if (entry != bundle.end()) {
          const auto member = members.find(entry->second);
          if (member != members.end()) {
            pending.push_back({
                .data = member->second,
                .label = current.label + "/" + entry->second,
                .depth = current.depth + 1,
            });
          }
        }
      }
      continue;
    }
    const auto cp = members.find("cp.bin");
    if (cp == members.end()) {
      fail(current.label + ": no cp.bin member");
    }
    if (members.contains("integrity.meta")) {
      check_integrity(members);
    }
    results.push_back({
        .label = current.label,
        .params = cp->second.size() == kLegacyEmptyCpBytes
                      ? std::nullopt
                      : std::optional<Params>(parse_cp(cp->second)),
    });
  }
}
} // namespace

auto check_archive(const std::filesystem::path &path) -> std::vector<Result> {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    fail("Cannot open archive: " + path.string());
  }
  const std::string data{std::istreambuf_iterator<char>(input),
                         std::istreambuf_iterator<char>()};
  if (input.bad()) {
    fail("Cannot read archive: " + path.string());
  }
  std::vector<Result> results;
  check_members(data, path.filename().string(), results);
  return results;
}
} // namespace archive_spec
