#include "tar_utils.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

void parse(std::string_view bytes) {
  try {
    spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
    spring::tar::Entry entry;
    for (unsigned index = 0; index < 128 && reader.next(entry); ++index) {
      switch (index % 3) {
      case 0:
        if (entry.size <= bytes.size()) {
          (void)reader.read_payload();
          break;
        }
        reader.skip_payload();
        break;
      case 1: {
        std::array<char, 127> buffer{};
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
  } catch (const std::invalid_argument &) {
    // Invalid pax decimal fields are rejected by std::stoull.
  } catch (const std::out_of_range &) {
    // Oversized pax decimal fields are rejected by std::stoull.
  }
}

void write_octal(std::string &bytes, std::size_t offset, std::size_t digits,
                 std::size_t value) {
  for (std::size_t i = digits; i > 0; --i) {
    bytes[offset + i - 1] = static_cast<char>('0' + (value & 7U));
    value >>= 3U;
  }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size) {
  const std::string_view bytes(reinterpret_cast<const char *>(data), size);
  parse(bytes);

  if (size >= 512) {
    std::string repaired(bytes);
    // Preserve mutations to header fields while making the first header
    // checksum valid and bounding its declared size to the supplied input.
    std::size_t declared_size = 0;
    for (std::size_t i = 124; i < 135; ++i) {
      if (repaired[i] < '0' || repaired[i] > '7') {
        break;
      }
      declared_size =
          std::min(size, declared_size * 8 +
                             static_cast<std::size_t>(repaired[i] - '0'));
    }
    write_octal(repaired, 124, 11, std::min(size - 512, declared_size));
    repaired[135] = '\0';
    repaired.replace(148, 8, 8, ' ');
    std::size_t checksum = 0;
    for (std::size_t i = 0; i < 512; ++i) {
      checksum += static_cast<unsigned char>(repaired[i]);
    }
    write_octal(repaired, 148, 6, checksum);
    repaired[154] = '\0';
    repaired[155] = ' ';
    parse(repaired);
  }
  return 0;
}
