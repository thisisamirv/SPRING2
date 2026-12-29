// Paths, downloads, timing-log parsing and FASTQ helpers.

#include "runner_common.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <regex>
#include <sstream>
#include <thread>

// Set by cmake/Benchmarks.cmake; editors may parse this file without it.
#ifndef SPRING_BENCH_ROOT_DIR
#define SPRING_BENCH_ROOT_DIR "."
#endif

namespace spring::bench {
namespace {

constexpr std::size_t kIoChunk = 1024 * 1024;
constexpr double kBytesPerMegabyte = 1024.0 * 1024.0;

// Google Brain NovaSeq WES IDT 50x HG001 (CC0), public AWS Open Data bucket.
constexpr std::string_view kBigInputUrl =
    "https://s3.amazonaws.com/genomics-benchmark-datasets/google-brain/fastq/"
    "novaseq/wes_idt/50x/";
constexpr std::array<std::string_view, 2> kBigInputMd5{
    "aa116578f2c69bd360027e5e43daeda0", "ba2d3480345391cf14f42fc9928bc101"};

// Reads plain or gzip-compressed files; zlib passes plain data through.
class InputFile {
public:
  explicit InputFile(const fs::path &path)
      : file_(gzopen(path.string().c_str(), "rb")), name_(path.string()) {
    if (file_ == nullptr) {
      throw std::runtime_error("Cannot open " + name_);
    }
  }
  InputFile(const InputFile &) = delete;
  auto operator=(const InputFile &) -> InputFile & = delete;
  ~InputFile() { gzclose(file_); }

  auto read(char *data, std::size_t size) -> std::size_t {
    const int count = gzread(file_, data, static_cast<unsigned>(size));
    if (count < 0) {
      throw std::runtime_error("Cannot read " + name_);
    }
    return static_cast<std::size_t>(count);
  }

  // Reads one line without its terminator; false at end of file.
  auto line(std::string &out) -> bool {
    out.clear();
    bool any = false;
    while (true) {
      if (position_ == length_) {
        length_ = read(buffer_.data(), buffer_.size());
        position_ = 0;
        if (length_ == 0) {
          break;
        }
      }
      any = true;
      const char current = buffer_[position_++];
      if (current == '\n') {
        break;
      }
      out += current;
    }
    while (!out.empty() && out.back() == '\r') {
      out.pop_back();
    }
    return any;
  }

private:
  gzFile file_;
  std::string name_;
  std::vector<char> buffer_ = std::vector<char>(kIoChunk);
  std::size_t position_ = 0;
  std::size_t length_ = 0;
};

auto md5_of(const fs::path &path) -> std::string {
  RunOptions options;
  options.echo = false;
  const std::string output =
      run_process({"cmake", "-E", "md5sum", path.string()}, options).output;
  return output.substr(0, output.find(' '));
}

auto size_or_zero(const fs::path &path) -> std::uintmax_t {
  std::error_code error;
  const std::uintmax_t size = fs::file_size(path, error);
  return error ? 0 : size;
}

// Resumes checksummed downloads and promotes the file only once verified.
void download_file(const std::string &url, const fs::path &destination,
                   std::string_view expected_md5) {
  if (fs::exists(destination)) {
    return;
  }
  fs::create_directories(destination.parent_path());
  fs::path partial = destination;
  partial += ".part";
  const std::string label = destination.filename().string();
  if (fs::exists(partial) && md5_of(partial) == expected_md5) {
    fs::rename(partial, destination);
    print_line("Downloaded " + label + " (verified partial file)");
    return;
  }

  constexpr int kMaxStalledAttempts = 4;
  constexpr int kMaxBackoffSeconds = 8;
  constexpr int kRangeNotSupported = 33;
  constexpr std::array<int, 7> kRetryStatuses{403, 408, 429, 500,
                                              502, 503, 504};
  int failures = 0;
  for (int attempt = 1;; ++attempt) {
    const std::uintmax_t offset = size_or_zero(partial);
    print_line("Downloading " + label + " (attempt " + std::to_string(attempt) +
               (offset != 0
                    ? ", resuming at " + std::to_string(offset) + " bytes"
                    : std::string()) +
               ")\n  from " + url);
    RunOptions options;
    options.echo = false;
    options.check = false;
    auto last_report = std::chrono::steady_clock::now();
    options.on_tick = [&]() {
      const auto now = std::chrono::steady_clock::now();
      if (now - last_report < std::chrono::seconds(2)) {
        return;
      }
      last_report = now;
      print_line("  " + label + ": " +
                 format_fixed(static_cast<double>(size_or_zero(partial)) /
                                  kBytesPerMegabyte,
                              0) +
                 " MB");
    };
    const CommandMetrics result = run_process(
        {"curl",
         "--fail",
         "--location",
         "--silent",
         "--show-error",
         "--connect-timeout",
         "60",
         "--speed-limit",
         "1",
         "--speed-time",
         "120",
         "--continue-at",
         "-",
         "--user-agent",
         "SPRING2-benchmark/1.0 (+https://github.com/thisisamirv/SPRING2)",
         "--output",
         partial.string(),
         "--write-out",
         "\nHTTP_STATUS:%{http_code}\n",
         url},
        options);

    std::string failure;
    int status = 0;
    const std::size_t marker = result.output.rfind("HTTP_STATUS:");
    if (marker != std::string::npos) {
      status = std::atoi(result.output.c_str() +
                         result.output.find(':', marker) + 1);
    }
    if (result.return_code == 0) {
      const std::string actual = md5_of(partial);
      if (actual == expected_md5) {
        fs::rename(partial, destination);
        print_line("Downloaded " + label);
        return;
      }
      fs::remove(partial);
      failure = "Checksum mismatch for " + url + ": expected " +
                std::string(expected_md5) + ", received " + actual;
    } else {
      failure = result.output.substr(0, marker);
      if ((status == 416 && offset != 0) ||
          result.return_code == kRangeNotSupported) {
        fs::remove(partial);
      } else if (status >= 400 &&
                 std::find(kRetryStatuses.begin(), kRetryStatuses.end(),
                           status) == kRetryStatuses.end()) {
        throw std::runtime_error("Download failed: " + failure);
      }
    }
    failures = size_or_zero(partial) > offset ? 0 : failures + 1;
    print_line("Download interrupted: " + failure);
    if (failures >= kMaxStalledAttempts) {
      throw std::runtime_error("Download failed: " + failure);
    }
    std::this_thread::sleep_for(std::chrono::seconds(
        std::min(1 << std::max(failures - 1, 0), kMaxBackoffSeconds)));
  }
}

auto trim(const std::string &text) -> std::string {
  const auto is_space = [](char current) {
    return std::isspace(static_cast<unsigned char>(current)) != 0;
  };
  const auto begin = std::find_if_not(text.begin(), text.end(), is_space);
  const auto end =
      std::find_if_not(text.rbegin(), text.rend(), is_space).base();
  return begin < end ? std::string(begin, end) : std::string();
}

} // namespace

auto root_dir() -> fs::path {
  return env_or("SPRING_BENCH_ROOT", SPRING_BENCH_ROOT_DIR);
}

auto env_value(const char *name) -> std::optional<std::string> {
  const char *value = std::getenv(name);
  if (value == nullptr || *value == '\0') {
    return std::nullopt;
  }
  return std::string(value);
}

auto env_or(const char *name, const std::string &fallback) -> std::string {
  return env_value(name).value_or(fallback);
}

auto spring_binary() -> fs::path {
  if (const auto configured = env_value("SPRING_BIN")) {
    return fs::absolute(*configured);
  }
#ifdef _WIN32
  const std::string name = "spring2.exe";
#else
  const std::string name = "spring2";
#endif
  const fs::path build = root_dir() / "out" / "build";
  if (!fs::exists(build / name)) {
    // Multi-config generators place binaries in a config subdirectory.
    for (const char *config :
         {"Debug", "Release", "RelWithDebInfo", "MinSizeRel"}) {
      if (fs::exists(build / config / name)) {
        return build / config / name;
      }
    }
  }
  return build / name;
}

void ensure_spring_binary(const fs::path &binary) {
  if (fs::exists(binary)) {
    return;
  }
  const std::string build = (root_dir() / "out" / "build").string();
  std::vector<std::string> configure{"cmake", "-S", root_dir().string(), "-B",
                                     build};
  if (find_executable("ninja")) {
    configure.insert(configure.end(), {"-G", "Ninja"});
  }
  run_process(configure);
  run_process({"cmake", "--build", build, "--target", "spring2", "--parallel"});
}

void print_line(std::string_view text) { std::cout << text << std::endl; }

auto format_fixed(double value, int decimals) -> std::string {
  std::ostringstream out;
  out.setf(std::ios::fixed);
  out.precision(decimals);
  out << value;
  return out.str();
}

auto format_thousands(std::int64_t value) -> std::string {
  std::string digits = std::to_string(value);
  for (auto position = static_cast<std::ptrdiff_t>(digits.size()) - 3;
       position > 0; position -= 3) {
    digits.insert(static_cast<std::size_t>(position), 1, ',');
  }
  return digits;
}

auto parse_step_timings(const std::string &output) -> StepTimings {
  constexpr auto kFlags = std::regex::ECMAScript | std::regex::icase;
  static const std::regex step(
      R"(^(Time for this step|Total time for compression|)"
      R"(Total time for decompression|Staging done\. Time):\s*)"
      R"((\d+(\.\d+)?)\s*s$)",
      kFlags);
  static const std::regex substage(
      R"(^(Reorder dictionary stage time|Dictionary stage time|)"
      R"(Reorder pass time|Reorder write time|MPHF build time|)"
      R"(Hash pass time):\s*(\d+(\.\d+)?)\s*s$)",
      kFlags);
  static const std::regex done(R"(^(.+?) done!$)");

  StepTimings steps;
  std::optional<std::string> pending;
  std::istringstream lines(output);
  std::string raw;
  while (std::getline(lines, raw)) {
    const std::string line = trim(raw);
    std::smatch match;
    // "Compression done!" is the overall banner, not a timed step.
    if (std::regex_match(line, match, done) &&
        line.rfind("Compression done", 0) != 0) {
      pending = trim(match[1].str());
    } else if (std::regex_match(line, match, substage)) {
      steps.emplace_back(match[1].str(), std::stod(match[2].str()));
    } else if (std::regex_match(line, match, step)) {
      std::string lower = match[1].str();
      std::transform(lower.begin(), lower.end(), lower.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      });
      std::optional<std::string> name = pending;
      if (lower == "total time for compression") {
        name = "TOTAL compression";
      } else if (lower == "total time for decompression") {
        name = "TOTAL decompression";
      } else if (lower.rfind("staging done", 0) == 0) {
        name = "Staging preprocess members";
      }
      if (name) {
        steps.emplace_back(*name, std::stod(match[2].str()));
        pending.reset();
      }
    }
  }
  return steps;
}

auto big_input_path(int mate) -> fs::path {
  return root_dir() / "out" / "tests" / "fixtures" / "input" /
         ("HG001.novaseq.wes_idt.50x.R" + std::to_string(mate) + ".fastq.gz");
}

void download_big_input(int mate) {
  const fs::path destination = big_input_path(mate);
  download_file(std::string(kBigInputUrl) + destination.filename().string(),
                destination,
                kBigInputMd5.at(static_cast<std::size_t>(mate - 1)));
}

auto max_read_length(const fs::path &fastq) -> std::size_t {
  InputFile input(fastq);
  std::string line;
  std::size_t longest = 0;
  for (std::size_t index = 0; input.line(line); ++index) {
    if (index % 4 == 1) {
      longest = std::max(longest, line.size());
    }
  }
  return longest;
}

auto decompressed_size(const fs::path &path) -> std::int64_t {
  if (path.extension() != ".gz") {
    return static_cast<std::int64_t>(fs::file_size(path));
  }
  InputFile input(path);
  std::vector<char> buffer(kIoChunk);
  std::int64_t total = 0;
  while (const std::size_t count = input.read(buffer.data(), buffer.size())) {
    total += static_cast<std::int64_t>(count);
  }
  return total;
}

auto fastq_match(const std::vector<fs::path> &inputs,
                 const std::vector<fs::path> &outputs) -> bool {
  if (inputs.size() != outputs.size()) {
    return false;
  }
  for (std::size_t file = 0; file < inputs.size(); ++file) {
    if (!fs::exists(outputs[file])) {
      return false;
    }
    InputFile expected(inputs[file]);
    InputFile actual(outputs[file]);
    std::string left;
    std::string right;
    for (std::size_t index = 0;; ++index) {
      const bool has_left = expected.line(left);
      if (has_left != actual.line(right)) {
        return false;
      }
      if (!has_left) {
        break;
      }
      const bool separators = index % 4 == 2 && !left.empty() &&
                              !right.empty() && left[0] == '+' &&
                              right[0] == '+';
      if (!separators && left != right) {
        return false;
      }
    }
  }
  return true;
}

} // namespace spring::bench
