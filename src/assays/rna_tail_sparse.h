// Sparse short-read RNA tail stream encoding and reconstruction.

#ifndef SPRING_RNA_TAIL_SPARSE_H_
#define SPRING_RNA_TAIL_SPARSE_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace spring {

auto encode_sparse_rna_tails(std::string_view dense, uint32_t read_count,
                             std::span<const uint32_t> reordered_positions)
    -> std::string;
void encode_sparse_rna_tails_file(
    const std::filesystem::path &input, uint32_t read_count,
    const std::filesystem::path &output,
    std::span<const uint32_t> reordered_positions);

auto encode_inferred_rna_tails(std::string_view dense, uint32_t read_count,
                               std::span<const uint32_t> reordered_positions,
                               uint16_t original_length) -> std::string;
auto encode_inferred_rna_tails_file(const std::filesystem::path &input,
                                    uint32_t read_count,
                                    uint16_t original_length) -> std::string;

class SparseRnaTailReader {
public:
  SparseRnaTailReader(std::string_view bytes, uint32_t read_count,
                      bool preserve_quality, bool full_quality = false);
  SparseRnaTailReader(std::string_view bytes, uint32_t read_count,
                      bool preserve_quality, uint32_t prefix_length);
  void add_quality_lengths(uint32_t first_read,
                           std::span<uint32_t> lengths) const;
  void restore(std::string &read, std::string *quality);
  void ensure_exhausted() const;

private:
  struct Record {
    std::size_t quality_offset;
    uint32_t read_index;
    uint16_t info;
  };
  std::string_view bytes_;
  std::vector<Record> records_;
  std::size_t next_record_ = 0;
  uint32_t next_read_ = 0;
  uint32_t read_count_;
  bool preserve_quality_;
  bool full_quality_;
  bool inferred_ = false;
  uint32_t original_length_ = 0;
  uint32_t prefix_length_ = 0;
};

} // namespace spring

#endif // SPRING_RNA_TAIL_SPARSE_H_
