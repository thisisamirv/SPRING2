#ifndef SPRING_RNA_SPLIT_REFERENCE_H_
#define SPRING_RNA_SPLIT_REFERENCE_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace spring {

inline constexpr char RNA_SPLIT_BLOCK_SUFFIX[] = ".rna_split";

class RnaSplitReference {
public:
  explicit RnaSplitReference(std::vector<std::string> chunks);

  [[nodiscard]] auto encode(std::span<const char> unaligned,
                            std::span<const uint16_t> lengths) const
      -> std::vector<char>;

private:
  struct Seed {
    uint32_t word = 0;
    uint64_t position = UINT64_MAX;
  };
  struct Match {
    uint64_t position = 0;
    std::size_t length = 0;
  };

  [[nodiscard]] auto longest_prefix(std::string_view read) const -> Match;
  [[nodiscard]] auto chunk_at(uint64_t position) const -> std::size_t;

  std::vector<std::string> chunks_;
  std::vector<uint64_t> offsets_;
  std::vector<Seed> seeds_;
};

[[nodiscard]] auto rna_unaligned_lengths(std::span<const char> flags,
                                         std::span<const char> lengths,
                                         bool paired) -> std::vector<uint16_t>;

using RnaReferenceReader = std::function<std::string(uint64_t, uint32_t)>;
[[nodiscard]] auto decode_rna_split_reference(
    std::span<const char> encoded, std::span<const uint16_t> lengths,
    const RnaReferenceReader &read_reference) -> std::vector<char>;

} // namespace spring

#endif // SPRING_RNA_SPLIT_REFERENCE_H_
