#ifndef SPRING_TEST_PATHS_H_
#define SPRING_TEST_PATHS_H_

#include <filesystem>
#include <string>

namespace test_support {

inline auto mint_asset_path(const std::string &relative) -> std::string {
  return (std::filesystem::path(SPRING_TEST_MINT_DIR) / relative)
      .generic_string();
}

} // namespace test_support

#endif // SPRING_TEST_PATHS_H_
