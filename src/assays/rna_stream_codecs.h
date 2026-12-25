#ifndef SPRING_RNA_STREAM_CODECS_H_
#define SPRING_RNA_STREAM_CODECS_H_

#include <cstdint>
#include <span>
#include <vector>

namespace spring {

inline constexpr char RNA_LENGTH_BLOCK_SUFFIX[] = ".rna_len";
inline constexpr char RNA_POSITION_BLOCK_SUFFIX[] = ".rna_pos";

[[nodiscard]] auto encode_rna_lengths(std::span<const char> lengths,
                                      bool paired) -> std::vector<char>;
[[nodiscard]] auto decode_rna_lengths(std::span<const char> encoded,
                                      uint32_t expected_count, bool paired)
    -> std::vector<char>;

[[nodiscard]] auto encode_rna_positions(std::span<const char> positions)
    -> std::vector<char>;
[[nodiscard]] auto decode_rna_positions(std::span<const char> encoded,
                                        uint64_t max_count)
    -> std::vector<char>;

} // namespace spring

#endif // SPRING_RNA_STREAM_CODECS_H_
