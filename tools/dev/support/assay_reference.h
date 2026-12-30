#ifndef SPRING_DEV_ASSAY_REFERENCE_H_
#define SPRING_DEV_ASSAY_REFERENCE_H_

#include <filesystem>
#include <string>
#include <vector>

namespace assay_reference {

struct Config {
  std::vector<std::string> transcripts;
  std::vector<std::string> regions;
};

struct Inputs {
  std::filesystem::path genome;
  std::filesystem::path annotation;
};

auto build(const Inputs &inputs, const Config &config, unsigned int threads)
    -> std::string;
auto default_config() -> Config;

} // namespace assay_reference

#endif
