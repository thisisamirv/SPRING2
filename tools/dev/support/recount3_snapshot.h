#ifndef SPRING_DEV_RECOUNT3_SNAPSHOT_H_
#define SPRING_DEV_RECOUNT3_SNAPSHOT_H_

#include <cstddef>
#include <filesystem>
#include <istream>
#include <string>
#include <vector>

namespace recount3_snapshot {

struct Region {
  std::string transcript;
  std::string chromosome;
  std::size_t start{};
  std::size_t end{};
  std::string strand;
};

struct Snapshot {
  std::string text;
  std::size_t rows{};
  std::size_t skipped{};
};

auto read_regions(const std::filesystem::path &annotation,
                  const std::vector<std::string> &transcripts)
    -> std::vector<Region>;
auto read_samples(std::istream &input) -> std::vector<std::size_t>;
auto request_path(const std::vector<Region> &regions,
                  const std::vector<std::size_t> &samples) -> std::string;
auto annotate(std::istream &input, const std::vector<Region> &regions)
    -> Snapshot;

} // namespace recount3_snapshot

#endif
