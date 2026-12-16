// Implements DNA sequence helpers for reverse
// complements and packed read serialization used throughout compression and
// decompression.

#include "dna_utils.h"

#include "bounded_access.h"

#include <array>
#include <cstddef>
#include <span>
#include <string>

namespace spring {

// Indexed by uppercase A/C/G/T/N only. Callers must uppercase first (see
// complement_base); size 128 keeps ASCII lookups in-bounds after that.
const std::array<char, 128> chartorevchar = {
    0, 0,   0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0,   0, 0, 0,
    0, 0,   0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0,   0, 0, 0,
    0, 0,   0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0,   0, 0, 'T',
    0, 'G', 0, 0, 0, 'C', 0, 0, 0, 0, 0, 0, 'N', 0, 0, 0, 0, 0, 'A', 0, 0, 0,
    0, 0,   0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0,   0, 0, 0,
    0, 0,   0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0,
};

namespace {

void fill_reverse_complement(std::span<const char> input_bases,
                             std::span<char> output_bases) {
  const std::size_t readlen = input_bases.size();
  for (std::size_t index = 0; index < readlen; ++index) {
    spring::at(output_bases, readlen - 1 - index) =
        complement_base(spring::at(input_bases, index));
  }
}

} // namespace

void reverse_complement(const char *input_bases, char *output_bases,
                        const int readlen) {
  const auto length = static_cast<std::size_t>(readlen);
  const std::span<char> output(output_bases, length + 1);
  fill_reverse_complement(std::span<const char>(input_bases, length),
                          output.first(length));
  spring::at(output, length) = '\0';
}

auto reverse_complement(const std::string &input_bases, const int readlen)
    -> std::string {
  const auto length = static_cast<std::size_t>(readlen);
  std::string output_bases(length, '\0');
  fill_reverse_complement(std::span<const char>(input_bases.data(), length),
                          std::span<char>(output_bases.data(), length));
  return output_bases;
}

} // namespace spring
