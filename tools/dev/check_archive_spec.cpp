#include "archive_spec.h"
#include "bounded_access.h"
#include "json.h"
#include "json_writer.h"
#include "platform.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace {
namespace fs = std::filesystem;
using test_support::Json;

struct Options {
  std::vector<fs::path> inputs;
  std::string spring2;
  bool json = false;
  bool help = false;
};

struct Entry {
  fs::path path;
  std::vector<archive_spec::Result> results;
  std::vector<std::string> differences;
  bool parsed = false;
  std::string status = "ok";
  std::string error;
};

auto representation(bool value) -> std::string {
  return value ? "True" : "False";
}

auto representation(std::int64_t value) -> std::string {
  return std::to_string(value);
}

auto representation(const std::string &value) -> std::string {
  std::string result = "'";
  for (const char byte : value) {
    switch (byte) {
    case '\\':
      result += "\\\\";
      break;
    case '\'':
      result += "\\'";
      break;
    case '\n':
      result += "\\n";
      break;
    case '\r':
      result += "\\r";
      break;
    case '\t':
      result += "\\t";
      break;
    default:
      result += byte;
      break;
    }
  }
  return result + "'";
}

auto representation(const std::optional<std::string> &value) -> std::string {
  return value ? representation(*value) : "None";
}

auto parse_args(std::span<char *const> arguments) -> Options {
  Options options;
  bool positional = false;
  for (std::size_t index = 1; index < arguments.size(); ++index) {
    const std::string arg(spring::at(arguments, index));
    if (!positional && (arg == "-h" || arg == "--help")) {
      options.help = true;
      return options;
    }
    if (!positional && arg == "--") {
      positional = true;
    } else if (!positional && arg == "--json") {
      options.json = true;
    } else if (!positional && arg == "--spring2") {
      if (++index >= arguments.size()) {
        throw std::runtime_error("--spring2 requires a path");
      }
      options.spring2 = spring::at(arguments, index);
    } else if (!positional && arg.starts_with("--spring2=")) {
      options.spring2 = arg.substr(std::string("--spring2=").size());
    } else if (!positional && arg.starts_with('-')) {
      throw std::runtime_error("Invalid argument: " + arg);
    } else {
      options.inputs.emplace_back(arg);
    }
  }
  if (options.inputs.empty()) {
    throw std::runtime_error("At least one archive or directory is required");
  }
  return options;
}

auto expand(const std::vector<fs::path> &inputs) -> std::vector<fs::path> {
  std::vector<fs::path> paths;
  for (const auto &input : inputs) {
    if (!fs::is_directory(input)) {
      paths.push_back(input);
      continue;
    }
    std::vector<fs::path> directory;
    for (const auto &entry : fs::recursive_directory_iterator(input)) {
      if (entry.is_regular_file() && (entry.path().extension() == ".sp" ||
                                      entry.path().extension() == ".spring")) {
        directory.push_back(entry.path());
      }
    }
    std::ranges::sort(directory);
    paths.insert(paths.end(), directory.begin(), directory.end());
  }
  if (paths.empty()) {
    throw std::runtime_error("no archives found");
  }
  return paths;
}

class Capture {
public:
  Capture()
      : directory_(fs::temp_directory_path() /
                   ("spring-spec-preview-" +
                    std::to_string(spring::platform::process_id()))) {
    const auto result = spring::platform::create_private_directory(directory_);
    if (!result.created) {
      throw std::runtime_error("Cannot create preview capture directory: " +
                               result.error.message());
    }
    path_ = directory_ / "stdout";
  }
  Capture(const Capture &) = delete;
  auto operator=(const Capture &) -> Capture & = delete;
  Capture(Capture &&) = delete;
  auto operator=(Capture &&) -> Capture & = delete;
  ~Capture() {
    if (!directory_.empty()) {
      std::error_code error;
      fs::remove(path_, error);
      if (error) {
        // Destructors must not throw while reporting cleanup failures.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
        static_cast<void>(std::fprintf(
            stderr, "Cannot remove preview capture: %d\n", error.value()));
      }
      fs::remove(directory_, error);
      if (error) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
        static_cast<void>(std::fprintf(
            stderr, "Cannot remove preview directory: %d\n", error.value()));
      }
    }
  }
  [[nodiscard]] auto path() const -> const fs::path & { return path_; }
  void close() {
    fs::remove(path_);
    if (!fs::remove(directory_)) {
      throw std::runtime_error("Cannot remove preview directory: " +
                               directory_.string());
    }
    directory_.clear();
  }

private:
  fs::path directory_;
  fs::path path_;
};

auto read(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot read preview output: " + path.string());
  }
  const std::string data{std::istreambuf_iterator<char>(input),
                         std::istreambuf_iterator<char>()};
  if (input.bad()) {
    throw std::runtime_error("Cannot read preview output: " + path.string());
  }
  return data;
}

auto newer_assay(const archive_spec::Params &params) -> bool {
  if (params.assay.empty() || params.assay == "auto" || params.assay == "dna") {
    return false;
  }
  const auto version =
      params.compressor_version.substr(0, params.compressor_version.find('-'));
  std::vector<unsigned int> parts;
  std::size_t pos = 0;
  for (;;) {
    const auto dot = version.find('.', pos);
    const auto token = version.substr(pos, dot - pos);
    unsigned int part = 0;
    const auto *const end =
        std::next(token.data(), static_cast<std::ptrdiff_t>(token.size()));
    const auto parsed = std::from_chars(token.data(), end, part);
    if (token.empty() || parsed.ec != std::errc{} || parsed.ptr != end) {
      return false;
    }
    parts.push_back(part);
    if (dot == std::string::npos) {
      break;
    }
    pos = dot + 1;
  }
  if (parts.size() < 2) {
    return false;
  }
  parts.resize(3, 0);
  return parts > std::vector<unsigned int>{1, 4, 0};
}

auto cross_check(const std::string &spring2, const fs::path &path,
                 const archive_spec::Params &params, const fs::path &capture)
    -> std::vector<std::string> {
  const auto result = spring::platform::run_process(
      {spring2, "-p", "--json", path.string()}, &capture, false);
  if (!result.launch_error.empty()) {
    throw std::runtime_error(result.launch_error);
  }
  const auto output = read(capture);
  if (result.status != 0) {
    if (newer_assay(params)) {
      try {
        const auto error = Json::parse(output);
        if (error.at("status").string() == "error" &&
            error.at("error").string().find(
                "Unsupported assay-specific archive") != std::string::npos) {
          return {};
        }
      } catch (const std::runtime_error &) {
        return {"spring2 preview failed: " + output};
      } catch (const std::bad_variant_access &) {
        return {"spring2 preview failed: " + output};
      } catch (const std::invalid_argument &) {
        return {"spring2 preview failed: " + output};
      } catch (const std::out_of_range &) {
        return {"spring2 preview failed: " + output};
      }
    }
    return {"spring2 preview failed: " + output};
  }
  const auto document = Json::parse(output);
  const auto &format = document.at("format");
  const auto &mode = document.at("mode");
  const auto &preserve = document.at("preserve");
  std::vector<std::string> differences;
  const auto check = [&](const std::string &name, const auto &mine,
                         const auto &theirs) {
    if (mine != theirs) {
      differences.push_back(name + ": spec reader=" + representation(mine) +
                            " spring2=" + representation(theirs));
    }
  };
  check("format.archive_format_version",
        static_cast<std::int64_t>(params.format_version),
        format.at("archive_format_version").integer());
  check("mode.paired_end", params.paired_end, mode.at("paired_end").boolean());
  check("preserve.order", params.preserve_order,
        preserve.at("order").boolean());
  check("preserve.ids", params.preserve_id, preserve.at("ids").boolean());
  check("preserve.quality", params.preserve_quality,
        preserve.at("quality").boolean());
  check("compression_level",
        static_cast<std::int64_t>(params.compression_level),
        document.at("compression_level").integer());
  check("format.digests_present", params.digests_present,
        format.at("digests_present").boolean());
  check("format.digest_length_framed", params.digest_length_framed,
        format.at("digest_length_framed").boolean());
  check("mode.fasta", params.fasta_mode, mode.at("fasta").boolean());
  check("mode.encoder", std::string(params.long_flag ? "long" : "short"),
        mode.at("encoder").string());
  if (!mode.at("grouped").boolean()) {
    check("format.compressor_version", params.compressor_version,
          format.at("compressor_version").string());
    const auto &note = document.at("note");
    const std::optional<std::string> expected =
        params.note.empty() ? std::nullopt
                            : std::optional<std::string>(params.note);
    const std::optional<std::string> actual =
        note.is_null() ? std::nullopt
                       : std::optional<std::string>(note.string());
    check("note", expected, actual);
  }
  return differences;
}

void report(const std::vector<Entry> &entries) {
  spring::json_writer json(std::cout);
  json.begin_array();
  for (const auto &entry : entries) {
    json.begin_object();
    json.field("archive", entry.path.string());
    if (entry.parsed) {
      json.key("cp");
      json.begin_array();
      for (const auto &result : entry.results) {
        if (result.params) {
          json.begin_object();
          json.field("label", result.label);
          json.field("format_version", result.params->format_version);
          json.end_object();
        }
      }
      json.end_array();
    }
    if (!entry.differences.empty()) {
      json.key("differences");
      json.begin_array();
      for (const auto &difference : entry.differences) {
        json.value(difference);
      }
      json.end_array();
    }
    if (entry.status == "violation") {
      json.field("error", entry.error);
    }
    json.field("status", entry.status);
    json.end_object();
  }
  json.end_array();
  json.finish();
}
} // namespace

// The standard main signature requires mutable argv.
// NOLINTNEXTLINE(misc-const-correctness)
auto main(int argc, char **argv) -> int {
  try {
    const auto options =
        parse_args(std::span(argv, static_cast<std::size_t>(argc)));
    if (options.help) {
      std::cout << "Usage: spring-check-archive-spec ARCHIVE_OR_DIR [...] "
                   "[--spring2 PATH] [--json]\n";
      return 0;
    }
    const auto paths = expand(options.inputs);
    std::optional<Capture> capture;
    if (!options.spring2.empty()) {
      capture.emplace();
    }
    std::vector<Entry> entries;
    bool failed = false;
    for (const auto &path : paths) {
      Entry entry;
      entry.path = path;
      try {
        entry.results = archive_spec::check_archive(path);
        entry.parsed = true;
        if (capture && entry.results.size() == 1) {
          const auto &params = entry.results.front().params;
          if (params) {
            entry.differences = cross_check(options.spring2, path,
                                            params.value(), capture->path());
            if (!entry.differences.empty()) {
              entry.status = "mismatch";
            }
          }
        }
      } catch (const std::exception &error) {
        entry.status = "violation";
        entry.error = error.what();
      }
      if (entry.status != "ok") {
        failed = true;
      }
      if (!options.json) {
        constexpr int kStatusWidth = 9;
        std::cout << std::left << std::setw(kStatusWidth) << entry.status << ' '
                  << path.string();
        if (!entry.error.empty()) {
          std::cout << "  " << entry.error;
        } else if (!entry.differences.empty()) {
          for (const auto &difference : entry.differences) {
            std::cout << "  " << difference;
          }
        }
        std::cout << '\n';
      }
      entries.push_back(std::move(entry));
    }
    if (options.json) {
      report(entries);
    }
    if (capture) {
      capture->close();
    }
    return failed ? 1 : 0;
  } catch (const std::exception &error) {
    static_cast<void>(std::fputs("Error: ", stderr));
    static_cast<void>(std::fputs(error.what(), stderr));
    static_cast<void>(std::fputc('\n', stderr));
    return 1;
  } catch (...) {
    static_cast<void>(std::fputs("Error: unknown exception\n", stderr));
    return 1;
  }
}
