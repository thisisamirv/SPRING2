// Declares DNA sequence helpers for reverse complements and bit-packed read
// serialization.

#ifndef SPRING_DNA_UTILS_H_
#define SPRING_DNA_UTILS_H_

#include <string>

namespace spring {

extern const char chartorevchar[128];

// Map a/c/g/t/n to ACGTN; leave other bytes unchanged.
[[nodiscard]] inline char dna_ascii_upper(char base) {
  return (base >= 'a' && base <= 'z') ? static_cast<char>(base - ('a' - 'A'))
                                      : base;
}

// Safe RC lookup: uppercase first so lowercase FASTQ complements correctly,
// and reject high-bit bytes that would OOB the 128-entry chartorevchar table.
[[nodiscard]] inline char complement_base(char base) {
  const unsigned char upper = static_cast<unsigned char>(dna_ascii_upper(base));
  if (upper >= 128)
    return 'N';
  const char complemented = chartorevchar[upper];
  return complemented != '\0' ? complemented : 'N';
}

void reverse_complement(char *input_bases, char *output_bases, int readlen);
std::string reverse_complement(const std::string &input_bases, int readlen);

} // namespace spring

#endif // SPRING_DNA_UTILS_H_
