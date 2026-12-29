#include "bounded_access.h"
#include "tar_utils.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

constexpr std::size_t kTarBlockSize = 512;
constexpr std::size_t kSizeOffset = 124;
constexpr std::size_t kSizeDigits = 11;
constexpr std::size_t kChecksumOffset = 148;
constexpr std::size_t kChecksumWidth = 8;
constexpr std::size_t kChecksumDigits = 6;
constexpr unsigned kMaxEntries = 128;
constexpr std::size_t kPayloadChunkSize = 127;
constexpr unsigned kOctalDigitMask = 7U;
constexpr std::size_t kOctalBase = 8;

void parse(std::string_view bytes) {
  try {
    spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
    spring::tar::Entry entry;
    for (unsigned index = 0; index < kMaxEntries && reader.next(entry);
         ++index) {
      switch (index % 3) {
      case 0:
        if (entry.size <= bytes.size()) {
          (void)reader.read_payload();
          break;
        }
        reader.skip_payload();
        break;
      case 1: {
        std::array<char, kPayloadChunkSize> buffer{};
        while (reader.read_payload_chunk(buffer.data(), buffer.size()) != 0) {
        }
        break;
      }
      default:
        reader.skip_payload();
        break;
      }
    }
  } catch (const std::runtime_error &) {
    // Malformed or truncated archives are expected inputs.
    return;
  } catch (const std::invalid_argument &) {
    // Invalid pax decimal fields are rejected by std::stoull.
    return;
  } catch (const std::out_of_range &) {
    // Oversized pax decimal fields are rejected by std::stoull.
    return;
  }
}

void write_octal(std::span<char> field, std::size_t value) {
  for (std::size_t i = field.size(); i > 0; --i) {
    spring::at(field, i - 1) =
        static_cast<char>('0' + (value & kOctalDigitMask));
    value >>= 3U;
  }
}

} // namespace

extern "C" auto LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
    -> int {
  std::string bytes(size, '\0');
  if (size != 0) {
    std::memcpy(bytes.data(), data, size);
  }
  parse(bytes);

  if (size >= kTarBlockSize) {
    std::string repaired(bytes);
    // Preserve mutations to header fields while making the first header
    // checksum valid and bounding its declared size to the supplied input.
    std::size_t declared_size = 0;
    for (std::size_t i = kSizeOffset; i < kSizeOffset + kSizeDigits; ++i) {
      if (repaired.at(i) < '0' || repaired.at(i) > '7') {
        break;
      }
      declared_size =
          std::min(size, (declared_size * kOctalBase) +
                             static_cast<std::size_t>(repaired.at(i) - '0'));
    }
    write_octal(std::span<char>(repaired).subspan(kSizeOffset, kSizeDigits),
                std::min(size - kTarBlockSize, declared_size));
    repaired.at(kSizeOffset + kSizeDigits) = '\0';
    repaired.replace(kChecksumOffset, kChecksumWidth, kChecksumWidth, ' ');
    std::size_t checksum = 0;
    for (std::size_t i = 0; i < kTarBlockSize; ++i) {
      checksum += static_cast<unsigned char>(repaired.at(i));
    }
    write_octal(
        std::span<char>(repaired).subspan(kChecksumOffset, kChecksumDigits),
        checksum);
    repaired.at(kChecksumOffset + kChecksumDigits) = '\0';
    repaired.at(kChecksumOffset + kChecksumWidth - 1) = ' ';
    parse(repaired);
  }
  return 0;
}
