#include "lint_cache.h"
#include "json.h"
#include "platform.h"
#include "sha256.h"

#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h> // IWYU pragma: keep

#include <errhandlingapi.h>
#include <winbase.h>
#endif

namespace spring::dev::tidy {
namespace {
namespace fs = std::filesystem;
using test_support::Json;

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot read " + path.string());
  }
  const std::string result{std::istreambuf_iterator<char>(input),
                           std::istreambuf_iterator<char>()};
  if (input.bad()) {
    throw std::runtime_error("Cannot read " + path.string());
  }
  return result;
}

auto timestamp(const fs::path &path) -> std::int64_t {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             fs::last_write_time(path).time_since_epoch())
      .count();
}

void write_atomic(const fs::path &target, const Json &entry) {
  const fs::path temporary =
      target.parent_path() / (target.stem().string() + "." +
                              std::to_string(platform::process_id()) + ".tmp");
  entry.save(temporary);
#ifdef _WIN32
  if (MoveFileExW(temporary.c_str(), target.c_str(),
                  MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
    const auto error =
        std::system_category().message(static_cast<int>(GetLastError()));
    throw std::runtime_error("Cannot replace cache entry: " + error);
  }
#else
  fs::rename(temporary, target);
#endif
}

void warn(const std::string &message) {
  std::cerr << "Warning: clang-tidy cache: " << message << '\n';
}
} // namespace

auto parse_dependency_file(std::string_view text) -> std::vector<fs::path> {
  std::vector<std::string> tokens;
  std::string token;
  const auto finish = [&] {
    if (!token.empty()) {
      tokens.push_back(std::move(token));
      token.clear();
    }
  };
  for (std::size_t index = 0; index < text.size();) {
    const char ch = text.at(index);
    const char following = index + 1 < text.size() ? text.at(index + 1) : '\0';
    if (ch == '\\' && following == ' ') {
      token += ' ';
      index += 2;
    } else if (ch == '\\' && (following == '\n' || following == '\r')) {
      finish();
      index += following == '\r' && index + 2 < text.size() &&
                       text.at(index + 2) == '\n'
                   ? 3
                   : 2;
    } else if (ch == '$' && following == '$') {
      token += '$';
      index += 2;
    } else if (std::isspace(static_cast<unsigned char>(ch)) != 0) {
      finish();
      ++index;
    } else {
      token += ch;
      ++index;
    }
  }
  finish();
  std::vector<fs::path> dependencies;
  for (std::size_t index = 1; index < tokens.size(); ++index) {
    dependencies.emplace_back(tokens.at(index));
  }
  return dependencies;
}

auto dependency_tracking_args(const fs::path &path, bool msvc_driver)
    -> std::vector<std::string> {
  if (msvc_driver) {
    return {
        "--extra-arg=-Xclang", "--extra-arg=-MT",
        "--extra-arg=-Xclang", "--extra-arg=spring-tidy",
        "--extra-arg=-Xclang", "--extra-arg=-sys-header-deps",
        "--extra-arg=-Xclang", "--extra-arg=-dependency-file",
        "--extra-arg=-Xclang", "--extra-arg=" + path.string(),
    };
  }
  return {
      "--extra-arg=-Wp,-MD,spring-tidy.d", "--extra-arg=-Xclang",
      "--extra-arg=-dependency-file",      "--extra-arg=-Xclang",
      "--extra-arg=" + path.string(),
  };
}

LintCache::LintCache(fs::path directory, std::string fingerprint)
    : directory_(std::move(directory)), fingerprint_(std::move(fingerprint)) {
  fs::create_directories(directory_);
}

auto LintCache::key_for(const LintJob &job) const -> std::string {
  Sha256 digest;
  const auto add = [&](std::string_view part) {
    digest.update(part);
    digest.update(std::string_view("\0", 1));
  };
  add("1");
  add(fingerprint_);
  add(job.cache_salt);
  for (const auto &argument : job.command) {
    add(argument);
  }
  return sha256_to_hex(digest.final());
}

auto LintCache::dependency_path(const std::string &key) const -> fs::path {
  return directory_ /
         (key + "." + std::to_string(platform::process_id()) + ".d");
}

auto LintCache::is_fresh(const std::string &key) const -> bool {
  const auto target = directory_ / (key + ".json");
  if (!fs::exists(target)) {
    return false;
  }
  try {
    auto entry = Json::parse(read(target));
    auto records = entry.at("dependencies").items();
    if (records.empty()) {
      return false;
    }
    bool refreshed = false;
    for (auto &dependency : records) {
      const fs::path path(dependency.at("path").string());
      const auto size = fs::file_size(path);
      const auto mtime = timestamp(path);
      if (std::cmp_equal(size, dependency.at("size").integer()) &&
          mtime == dependency.at("mtime_ns").integer()) {
        continue;
      }
      if (sha256_to_hex(sha256_file(path.string())) !=
          dependency.at("sha256").string()) {
        return false;
      }
      dependency.set("size", static_cast<std::uint64_t>(size));
      dependency.set("mtime_ns", mtime);
      refreshed = true;
    }
    if (refreshed) {
      entry.set("dependencies", Json(std::move(records)));
      write_atomic(target, entry);
    }
    return true;
  } catch (const std::runtime_error &error) {
    warn(error.what());
  } catch (const std::logic_error &error) {
    warn(error.what());
  } catch (const std::bad_variant_access &error) {
    warn(error.what());
  }
  return false;
}

void LintCache::record(const std::string &key) const {
  try {
    const auto dependencies = parse_dependency_file(read(dependency_path(key)));
    Json::Array records;
    for (const auto &path : dependencies) {
      Json dependency = Json::object();
      dependency.set("path", path.string());
      dependency.set("size", static_cast<std::uint64_t>(fs::file_size(path)));
      dependency.set("mtime_ns", timestamp(path));
      dependency.set("sha256", sha256_to_hex(sha256_file(path.string())));
      records.push_back(std::move(dependency));
    }
    if (!records.empty()) {
      Json entry = Json::object();
      entry.set("dependencies", Json(std::move(records)));
      write_atomic(directory_ / (key + ".json"), entry);
    }
  } catch (const std::runtime_error &error) {
    warn(error.what());
  } catch (const std::logic_error &error) {
    warn(error.what());
  }
}
} // namespace spring::dev::tidy
