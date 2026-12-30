#include "benchmark_inputs.h"

#include "benchmark_context.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

namespace spring::bench {
namespace {

constexpr double kBytesPerMegabyte = 1024.0 * 1024.0;

// Google Brain NovaSeq WES IDT 50x HG001 (CC0), public AWS Open Data bucket.
constexpr std::string_view kBigInputUrl =
    "https://s3.amazonaws.com/genomics-benchmark-datasets/google-brain/fastq/"
    "novaseq/wes_idt/50x/";
constexpr std::array<std::string_view, 2> kBigInputMd5{
    "aa116578f2c69bd360027e5e43daeda0",
    "ba2d3480345391cf14f42fc9928bc101",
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
  constexpr unsigned int kMaxBackoffSeconds = 8;
  constexpr int kRangeNotSupported = 33;
  constexpr int kHttpClientError = 400;
  constexpr int kHttpRangeNotSatisfiable = 416;
  constexpr std::array<int, 7> kRetryStatuses{
      403, 408, 429, 500, 502, 503, 504,
  };
  int failures = 0;
  for (int attempt = 1;; ++attempt) {
    const std::uintmax_t offset = size_or_zero(partial);
    std::string message =
        "Downloading " + label + " (attempt " + std::to_string(attempt);
    if (offset != 0) {
      message += ", resuming at " + std::to_string(offset) + " bytes";
    }
    message += ")\n  from ";
    message += url;
    print_line(message);
    RunOptions options;
    options.echo = false;
    options.check = false;
    auto last_report = std::chrono::steady_clock::now();
    options.on_tick = [&] {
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
        {
            "curl",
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
            url,
        },
        options);

    std::string failure;
    int status = 0;
    constexpr std::string_view kStatusMarker = "HTTP_STATUS:";
    const std::size_t marker = result.output.rfind(kStatusMarker);
    if (marker != std::string::npos) {
      const auto start = marker + kStatusMarker.size();
      const auto end = result.output.find_first_of("\r\n", start);
      const std::string status_text = result.output.substr(start, end - start);
      std::size_t parsed = 0;
      try {
        status = std::stoi(status_text, &parsed);
      } catch (const std::invalid_argument &) {
        throw std::runtime_error("Invalid HTTP status from curl: " +
                                 status_text);
      } catch (const std::out_of_range &) {
        throw std::runtime_error("Invalid HTTP status from curl: " +
                                 status_text);
      }
      if (parsed != status_text.size()) {
        throw std::runtime_error("Invalid HTTP status from curl: " +
                                 status_text);
      }
    }
    if (result.return_code == 0) {
      const std::string actual = md5_of(partial);
      if (actual == expected_md5) {
        fs::rename(partial, destination);
        print_line("Downloaded " + label);
        return;
      }
      fs::remove(partial);
      failure = "Checksum mismatch for " + url + ": expected ";
      failure += expected_md5;
      failure += ", received ";
      failure += actual;
    } else {
      failure = result.output.substr(0, marker);
      if ((status == kHttpRangeNotSatisfiable && offset != 0) ||
          result.return_code == kRangeNotSupported) {
        fs::remove(partial);
      } else if (status >= kHttpClientError &&
                 std::ranges::find(kRetryStatuses, status) ==
                     kRetryStatuses.end()) {
        throw std::runtime_error("Download failed: " + failure);
      }
    }
    failures = size_or_zero(partial) > offset ? 0 : failures + 1;
    print_line("Download interrupted: " + failure);
    if (failures >= kMaxStalledAttempts) {
      throw std::runtime_error("Download failed: " + failure);
    }
    std::this_thread::sleep_for(std::chrono::seconds(
        std::min(1U << static_cast<unsigned int>(std::max(failures - 1, 0)),
                 kMaxBackoffSeconds)));
  }
}

} // namespace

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

} // namespace spring::bench
