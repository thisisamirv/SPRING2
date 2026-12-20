#include "decompress_archive_io.h"
#include "io_utils.h"

#include "bounded_access.h"
#include <algorithm>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr uint32_t kMaxFuzzStrings = 100;
constexpr uint32_t kFuzzStringLength = 100;
constexpr uint32_t kSingleStringCount = 1;
constexpr uint32_t kEncodedLengthPrefixBytes = kMaxFuzzStrings;

void check_string_array(std::string_view bytes, uint32_t count,
                        const uint32_t *source_lengths) {
  std::array<std::string, kMaxFuzzStrings> strings;
  std::array<uint32_t, kMaxFuzzStrings> lengths{};
  std::copy_n(source_lengths, count, lengths.begin());
  try {
    spring::safe_bsc_str_array_decompress_bytes(bytes, "fuzz", strings.data(),
                                                count, lengths.data());
    for (uint32_t index = 0; index < count; ++index) {
      if (strings.at(index).size() != lengths.at(index)) {
        std::abort();
      }
    }
  } catch (const std::runtime_error &error) {
    // Malformed compressed blocks are expected fuzz inputs.
    static_cast<void>(error);
  }
}

} // namespace

extern "C" auto LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
    -> int {
  std::string input_bytes(size, '\0');
  if (size > 0) {
    std::memcpy(input_bytes.data(), data, size);
  }
  const std::string_view bytes(input_bytes);
  const std::vector<char> input(bytes.begin(), bytes.end());

  for (const uint32_t count : {kSingleStringCount, kMaxFuzzStrings}) {
    std::array<std::string, kMaxFuzzStrings> ids;
    for (const bool pack_only : {false, true}) {
      try {
        spring::decompress_id_block_bytes(bytes, "fuzz", ids.data(), count,
                                          pack_only);
      } catch (const std::runtime_error &error) {
        // Malformed ID blocks are expected fuzz inputs.
        static_cast<void>(error);
      }
    }

    std::array<uint32_t, kMaxFuzzStrings> fixed_lengths{};
    fixed_lengths.fill(kFuzzStringLength);
    check_string_array(bytes, count, fixed_lengths.data());

    try {
      spring::FastaLineSegments segments;
      spring::decode_fasta_layout_block_bytes(bytes, segments, count);
      if (spring::build_fasta_layout_block_bytes(segments, 0, count) != input) {
        std::abort();
      }
    } catch (const std::runtime_error &error) {
      // Malformed FASTA layouts are expected fuzz inputs.
      static_cast<void>(error);
    }
  }

  // Treat the first bytes as per-string lengths so payload mutations can
  // reach the decoder without being rejected by a fixed length table.
  if (size > kEncodedLengthPrefixBytes) {
    std::array<uint32_t, kMaxFuzzStrings> lengths{};
    const std::span<const uint8_t> data_bytes(data, size);
    for (std::size_t index = 0; index < lengths.size(); ++index) {
      lengths.at(index) = spring::at(data_bytes, index);
    }
    check_string_array(bytes.substr(lengths.size()), kMaxFuzzStrings,
                       lengths.data());
  }

  try {
    (void)spring::bsc_decompress_bytes(input);
  } catch (const std::runtime_error &error) {
    // Malformed BSC blocks are expected fuzz inputs.
    static_cast<void>(error);
  }

  // Bound requested output independently of archive-controlled lengths. The
  // byte is widened unsigned so high-bit values cannot sign-extend to ~2^64.
  const uint64_t bases = size == 0 ? 0 : static_cast<uint8_t>(bytes.front());
  for (const bool ternary : {false, true}) {
    try {
      const std::string decoded = spring::decode_packed_sequence_chunk_bytes(
          input, 0, bases, ternary, 'C');
      if (decoded.size() != bases) {
        std::abort();
      }
    } catch (const std::runtime_error &error) {
      // Malformed packed sequence chunks are expected fuzz inputs.
      static_cast<void>(error);
    }
  }
  return 0;
}
