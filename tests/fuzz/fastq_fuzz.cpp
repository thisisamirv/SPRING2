#include "io_utils.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <numeric>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

void parse(const std::string &bytes, bool fasta, bool validate_quality) {
  std::istringstream input(bytes);
  constexpr uint32_t kBatchSize = 4;
  constexpr unsigned kMaxBatches = 32;
  std::array<std::string, kBatchSize> ids;
  std::array<std::string, kBatchSize> reads;
  std::array<std::string, kBatchSize> qualities;
  std::array<uint32_t, kBatchSize> lengths{};
  std::array<uint8_t, kBatchSize> contains_n{};
  uint32_t sequence_crc = 0;
  uint32_t quality_crc = 0;
  uint32_t id_crc = 0;
  bool saw_crlf = false;
  spring::FastaLineSegments segments;

  try {
    for (unsigned batch = 0; batch < kMaxBatches; ++batch) {
      const uint32_t count = spring::read_fastq_block(
          &input, ids.data(), reads.data(), qualities.data(), kBatchSize, fasta,
          lengths.data(), contains_n.data(), &sequence_crc, &quality_crc,
          &id_crc, validate_quality, &saw_crlf, fasta ? &segments : nullptr);
      for (uint32_t i = 0; i < count; ++i) {
        if (lengths.at(i) != reads.at(i).size() ||
            contains_n.at(i) !=
                static_cast<uint8_t>(reads.at(i).find_first_of("Nn") !=
                                     std::string::npos) ||
            (!fasta && validate_quality &&
             reads.at(i).size() != qualities.at(i).size())) {
          std::abort();
        }
        if (fasta) {
          const auto &record_segments = segments.at(i);
          const std::size_t total = std::accumulate(
              record_segments.begin(), record_segments.end(), std::size_t{0});
          if (total != reads.at(i).size()) {
            std::abort();
          }
        }
      }
      if (count < kBatchSize) {
        break;
      }
    }
  } catch (const std::runtime_error &) {
    // Malformed or truncated records are expected inputs.
    return;
  }
}

} // namespace

extern "C" auto LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
    -> int {
  const std::span<const uint8_t> input(data, size);
  const std::string bytes(input.begin(), input.end());
  parse(bytes, false, false);
  parse(bytes, false, true);
  parse(bytes, true, false);
  return 0;
}
