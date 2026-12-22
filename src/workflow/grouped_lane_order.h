#ifndef SPRING_GROUPED_LANE_ORDER_H_
#define SPRING_GROUPED_LANE_ORDER_H_

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace spring {

auto make_grouped_shared_order(const std::vector<uint32_t> &entries,
                               uint32_t num_reads) -> std::vector<uint32_t>;
auto make_identity_grouped_order(uint32_t num_reads) -> std::vector<uint32_t>;
auto reorder_grouped_lane_in_memory(const std::string &input,
                                    const std::vector<uint32_t> &order)
    -> std::string;
void write_grouped_shared_order(const std::vector<uint32_t> &entries,
                                const std::filesystem::path &entries_file,
                                uint32_t num_reads,
                                const std::filesystem::path &output);
void write_identity_grouped_order(uint32_t num_reads,
                                  const std::filesystem::path &output);
void stage_grouped_lane_in_shared_order(const std::string &input,
                                        const std::filesystem::path &order,
                                        const std::filesystem::path &output,
                                        const std::filesystem::path &scratch);

} // namespace spring
#endif
