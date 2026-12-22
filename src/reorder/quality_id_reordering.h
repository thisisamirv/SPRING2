// Declares the quality/id reordering and compression stage that follows read
// reordering during archive construction.

#ifndef SPRING_QUALITY_ID_REORDERING_H_
#define SPRING_QUALITY_ID_REORDERING_H_

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace spring {

struct compression_params;

struct post_encode_side_stream_artifact {
  std::array<std::string, 2> raw_id_streams;
  std::array<std::string, 2> raw_quality_streams;
  std::array<std::string, 2> raw_tail_streams;
  std::array<std::string, 2> compressed_atac_adapter_streams;
  std::string raw_cb_seq;
  std::string raw_cb_qual;
};

// Testable helpers used by quality/id reorder (also used internally).
namespace quality_id_detail {
[[nodiscard]] auto compute_batch_size(uint32_t num_reads,
                                      uint32_t num_reads_per_block) -> uint32_t;
void generate_order_pe(const std::vector<uint32_t> &read_order_entries,
                       std::vector<uint32_t> &reordered_positions,
                       uint32_t num_reads);
void generate_order_se(const std::vector<uint32_t> &read_order_entries,
                       std::vector<uint32_t> &reordered_positions,
                       uint32_t num_reads);
void load_partitioned_batch_from_bytes(
    const std::string &batch_bytes, uint32_t reads_in_batch,
    std::vector<std::string> &reordered_strings);
} // namespace quality_id_detail

// Reorder preserved ids and qualities to match the post-reorder read layout.
auto reorder_compress_quality_id(
    const post_encode_side_stream_artifact &artifact,
    const std::vector<uint32_t> &read_order_entries, compression_params &cp)
    -> std::unordered_map<std::string, std::string>;
auto reorder_compress_quality_id(const std::filesystem::path &artifact_root_dir,
                                 std::span<const char> read_order_entries_path,
                                 compression_params &cp,
                                 const std::string &scratch_root_dir,
                                 uint64_t memory_budget_bytes)
    -> std::unordered_map<std::string, std::string>;

} // namespace spring

#endif // SPRING_QUALITY_ID_REORDERING_H_
