#ifndef SPRING_RNA_SEGMENT_DICTIONARY_H_
#define SPRING_RNA_SEGMENT_DICTIONARY_H_

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace spring {

inline constexpr std::size_t RNA_SEGMENT_LENGTH = 32;
inline constexpr std::size_t RNA_SEGMENT_MAX_ENTRIES = 2048;
inline constexpr std::size_t RNA_SEGMENT_SAMPLE_SLOTS = 1U << 18U;
inline constexpr char RNA_SEGMENT_MEMBER[] = "rna_segments.bin";
inline constexpr char RNA_SEGMENT_BLOCK_SUFFIX[] = ".rna";

class RnaSegmentSampler {
public:
  RnaSegmentSampler();
  void observe(std::string_view read);
  [[nodiscard]] auto finish() -> std::vector<uint64_t>;

private:
  struct Slot {
    uint64_t word = 0;
    uint32_t count = 0;
  };
  std::vector<Slot> slots_;
  uint64_t reads_seen_ = 0;
};

class RnaSegmentDictionary {
public:
  explicit RnaSegmentDictionary(std::span<const uint64_t> words);
  [[nodiscard]] auto serialize() const -> std::vector<char>;
  [[nodiscard]] auto encode(std::span<const char> bytes) const
      -> std::vector<char>;

  [[nodiscard]] static auto parse(std::string_view bytes)
      -> RnaSegmentDictionary;
  [[nodiscard]] auto decode(std::span<const char> bytes,
                            uint64_t maximum_output) const -> std::vector<char>;
  [[nodiscard]] auto empty() const -> bool { return words_.empty(); }

private:
  std::vector<uint64_t> words_;
  std::unordered_map<uint64_t, uint16_t> indices_;
};

} // namespace spring

#endif // SPRING_RNA_SEGMENT_DICTIONARY_H_
