#ifndef SPRING_DEV_EXECUTABLE_H_
#define SPRING_DEV_EXECUTABLE_H_

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace spring::dev {

inline auto find_executable(const std::string &name)
    -> std::optional<std::filesystem::path> {
  namespace fs = std::filesystem;
  const auto usable = [](const fs::path &path) {
    std::error_code error;
    return fs::is_regular_file(path, error)
#ifndef _WIN32
           && access(path.c_str(), X_OK) == 0
#endif
        ;
  };
  const fs::path requested(name);
  if (requested.has_parent_path()) {
    if (usable(requested)) {
      return fs::absolute(requested);
    }
    return std::nullopt;
  }
  const char *path = std::getenv("PATH");
  if (path == nullptr) {
    return std::nullopt;
  }
#ifdef _WIN32
  constexpr char separator = ';';
  const std::vector<std::string> executables =
      requested.has_extension() ? std::vector<std::string>{name}
                                : std::vector<std::string>{
                                      name + ".exe",
                                      name + ".com",
                                      name + ".bat",
                                      name + ".cmd",
                                  };
#else
  constexpr char separator = ':';
  const std::vector<std::string> executables{name};
#endif
  const std::string search(path);
  std::size_t start = 0;
  while (true) {
    const auto end = search.find(separator, start);
    const auto part = search.substr(start, end - start);
    const fs::path directory =
        part.empty() ? fs::current_path() : fs::path(part);
    for (const auto &executable : executables) {
      const fs::path candidate = directory / executable;
      if (usable(candidate)) {
        return fs::absolute(candidate);
      }
    }
    if (end == std::string::npos) {
      return std::nullopt;
    }
    start = end + 1;
  }
}

} // namespace spring::dev

#endif // SPRING_DEV_EXECUTABLE_H_
