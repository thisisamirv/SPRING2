// Declares DNA sequence helpers for reverse complements and bit-packed read
// serialization.

#ifndef SPRING_DNA_UTILS_H_
#define SPRING_DNA_UTILS_H_

#include <array>
#include <string>

namespace spring {

extern const std::array<char, 128> chartorevchar;

// Map a/c/g/t/n to ACGTN; leave other bytes unchanged.
[[nodiscard]] inline auto dna_ascii_upper(char base) -> char {
  return (base >= 'a' && base <= 'z') ? static_cast<char>(base - ('a' - 'A'))
                                      : base;
}

// Safe RC lookup: uppercase first so lowercase FASTQ complements correctly,
// and reject high-bit bytes that would OOB the 128-entry chartorevchar table.
[[nodiscard]] inline auto complement_base(char base) -> char {
  const auto upper = static_cast<unsigned char>(dna_ascii_upper(base));
  if (upper >= chartorevchar.size()) {
    return 'N';
  }
  const char complemented = chartorevchar.at(upper);
  return complemented != '\0' ? complemented : 'N';
}

void reverse_complement(const char *input_bases, char *output_bases,
                        int readlen);
auto reverse_complement(const std::string &input_bases, int readlen)
    -> std::string;

} // namespace spring

#endif // SPRING_DNA_UTILS_H_
