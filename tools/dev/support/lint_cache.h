#ifndef SPRING_DEV_LINT_CACHE_H_
#define SPRING_DEV_LINT_CACHE_H_

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace spring::dev::tidy {

struct LintJob {
  std::string label;
  std::vector<std::string> command;
  bool cacheable = false;
  std::string cache_salt;
  bool msvc_driver = false;
};

auto parse_dependency_file(std::string_view text)
    -> std::vector<std::filesystem::path>;
auto dependency_tracking_args(const std::filesystem::path &path,
                              bool msvc_driver) -> std::vector<std::string>;

class LintCache {
public:
  LintCache(std::filesystem::path directory, std::string fingerprint);

  [[nodiscard]] auto key_for(const LintJob &job) const -> std::string;
  [[nodiscard]] auto dependency_path(const std::string &key) const
      -> std::filesystem::path;
  [[nodiscard]] auto is_fresh(const std::string &key) const -> bool;
  void record(const std::string &key) const;

private:
  std::filesystem::path directory_;
  std::string fingerprint_;
};

} // namespace spring::dev::tidy

#endif
