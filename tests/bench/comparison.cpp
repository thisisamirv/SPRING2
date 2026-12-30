// SPRING2 (memory and disk paths) versus Legacy SPRING comparison benchmarks.

#include "benchmark_commands.h"
#include "benchmark_context.h"
#include "benchmark_inputs.h"
#include "json.h"
#include "log_timings.h"
#include "sequence_files.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace spring::bench {
using test_support::decompressed_size;
using test_support::fastq_match;
using test_support::Json;
using test_support::max_read_length;
using test_support::parse_step_timings;
using test_support::StepTimings;

namespace {

constexpr std::string_view kLegacyEnvironment = "spring_legacy";
constexpr std::size_t kMaxShortReadLength = 511;
constexpr std::array<std::string_view, 3> kLabels{
    "current_memory",
    "current_disk",
    "legacy",
};

auto comparison_dir() -> fs::path {
  return root_dir() / "out" / "tests" / "bench" / "comparison";
}

auto display_name(const std::string &label) -> const char * {
  if (label == "current_memory") {
    return "SPRING2 (memory)";
  }
  if (label == "current_disk") {
    return "SPRING2 (disk)";
  }
  return "Legacy SPRING";
}

auto result_path(const std::string &label) -> fs::path {
  return comparison_dir() / "results" / (label + ".json");
}

// Downloads the default inputs when needed and validates custom paths.
auto ensure_inputs() -> std::vector<fs::path> {
  for (const char *name : {"logs", "runs", "results"}) {
    fs::create_directories(comparison_dir() / name);
  }
  const fs::path first =
      fs::absolute(env_or("INPUT_FASTQ_1", big_input_path(1).string()));
  const fs::path second =
      fs::absolute(env_or("INPUT_FASTQ_2", big_input_path(2).string()));
  if (first == big_input_path(1)) {
    download_big_input(1);
  }
  if (second == big_input_path(2)) {
    download_big_input(2);
  }
  if (!fs::exists(first)) {
    throw std::runtime_error("Primary INPUT_FASTQ_1 does not exist: " +
                             first.string());
  }
  if (!fs::exists(second)) {
    return {first};
  }
  return {first, second};
}

auto quiet_output(const std::vector<std::string> &command, bool check = true)
    -> CommandMetrics {
  RunOptions options;
  options.echo = false;
  options.check = check;
  return run_process(command, options);
}

auto legacy_runner() -> std::vector<std::string> {
  const auto mamba = find_executable("mamba");
  if (!mamba) {
    throw std::runtime_error("Install mamba and create the " +
                             std::string(kLegacyEnvironment) +
                             " environment for Legacy SPRING.");
  }
  if (quiet_output({mamba->string(), "env", "list"})
          .output.find(kLegacyEnvironment) == std::string::npos) {
    throw std::runtime_error(
        "Required Legacy SPRING mamba environment not found: " +
        std::string(kLegacyEnvironment));
  }
  std::vector<std::string> runner{
      mamba->string(), "run", "-n", std::string(kLegacyEnvironment), "spring",
  };
  std::vector<std::string> help = runner;
  help.emplace_back("--help");
  quiet_output(help);
  return runner;
}

auto help_contains(std::vector<std::string> command, std::string_view needle)
    -> bool {
  command.emplace_back("--help");
  const CommandMetrics result = quiet_output(command, false);
  return result.return_code == 0 &&
         result.output.find(needle) != std::string::npos;
}

auto steps_to_json(StepTimings steps, const std::string &total, double wall)
    -> Json {
  if (std::ranges::none_of(
          steps, [&total](const auto &step) { return step.first == total; })) {
    steps.emplace_back(total + " (wall)", wall);
  }
  Json::Array result;
  for (const auto &[name, seconds] : steps) {
    result.emplace_back(Json::Array{Json(name), Json(seconds)});
  }
  return Json(std::move(result));
}

auto run_benchmark(const std::string &label,
                   const std::vector<std::string> &runner,
                   const std::vector<fs::path> &inputs,
                   std::size_t longest_read) -> Json {
  const bool legacy = label == "legacy";
  const fs::path runs = comparison_dir() / "runs";
  const std::string prefix = inputs.at(0).stem().string() + "." + label;
  const fs::path archive = runs / (prefix + ".sp");
  const std::string restored = (runs / (prefix + ".roundtrip.fastq")).string();
  std::vector<fs::path> outputs{restored};
  if (inputs.size() == 2) {
    // Legacy SPRING names single-prefix restores .1/.2 instead of .R1/.R2.
    outputs = {
        restored + (legacy ? ".1" : ".R1"),
        restored + (legacy ? ".2" : ".R2"),
    };
  }
  fs::remove(archive);
  for (const fs::path &output : outputs) {
    fs::remove(output);
  }

  std::string names;
  for (const fs::path &input : inputs) {
    names += (names.empty() ? "" : ", ") + input.filename().string();
  }
  print_line("\n=== " + std::string(display_name(label)) + " ===");
  print_line("Compressing (" + names + ")");

  const std::string threads = env_or("THREADS", "8");
  std::vector<std::string> compress = runner;
  if (inputs.at(0).extension() == ".gz" &&
      help_contains(runner, "gzipped-fastq")) {
    compress.emplace_back("-g");
  }
  if (legacy) {
    compress.insert(compress.end(), {"-c", "-i"});
    std::ranges::transform(
        inputs, std::back_inserter(compress),
        [](const fs::path &input) { return input.string(); });
  } else {
    // -v enables SPRING2 step timers (progress bars are quiet-mode only).
    compress.insert(compress.end(),
                    {"-v", "-c", "--R1", inputs.at(0).string()});
    if (inputs.size() == 2) {
      compress.insert(compress.end(), {"--R2", inputs.at(1).string()});
    }
  }
  compress.insert(compress.end(),
                  {"-o", archive.string(), "-t", threads, "-q", "lossless"});
  if (legacy && longest_read > kMaxShortReadLength) {
    compress.emplace_back("-l");
  }
  if (label == "current_disk") {
    compress.insert(compress.end(), {"--compression-route", "disk"});
    if (const auto budget = env_value("SPRING_DISK_PATH_MEMORY_GB")) {
      compress.insert(compress.end(), {"-m", *budget});
    }
  } else if (label == "current_memory") {
    compress.insert(compress.end(),
                    {"-m", env_or("SPRING_MEMORY_PATH_MEMORY_GB", "1024")});
  }
  RunOptions options;
  options.log_path = comparison_dir() / "logs" / (label + "_compress.log");
  const CommandMetrics compression = run_process(compress, options);
  if (label == "current_disk" &&
      compression.output.find("Disk-backed compression path selected "
                              "(--compression-route disk).") ==
          std::string::npos) {
    throw std::runtime_error(
        "SPRING2 disk_path benchmark did not report disk-backed path "
        "selection.");
  }
  if (label == "current_memory" &&
      compression.output.find(kDiskPathSelectionMessage) != std::string::npos) {
    throw std::runtime_error("SPRING2 memory_path benchmark unexpectedly "
                             "reported disk-backed path selection.");
  }

  print_line("Decompressing " + std::string(display_name(label)));
  std::vector<std::string> decompress = runner;
  if (legacy) {
    // Legacy SPRING has no --unzip; PE takes two explicit -o paths.
    decompress.insert(decompress.end(), {"-d", "-i", archive.string(), "-o"});
    std::ranges::transform(
        outputs, std::back_inserter(decompress),
        [](const fs::path &output) { return output.string(); });
  } else {
    // Without --unzip, gzipped originals are restored as .R1.gz/.R2.gz.
    decompress.insert(decompress.end(), {
                                            "-v",
                                            "-d",
                                            "--unzip",
                                            "-i",
                                            archive.string(),
                                            "-o",
                                            restored,
                                        });
  }
  options.log_path = comparison_dir() / "logs" / (label + "_decompress.log");
  const CommandMetrics decompression = run_process(decompress, options);

  const std::int64_t input_size =
      std::accumulate(inputs.begin(), inputs.end(), std::int64_t{0},
                      [](std::int64_t size, const fs::path &input) {
                        return size + decompressed_size(input);
                      });
  const std::int64_t output_size =
      fs::exists(archive) ? static_cast<std::int64_t>(fs::file_size(archive))
                          : 0;
  const auto input_bytes = static_cast<double>(input_size);
  const auto output_bytes = static_cast<double>(output_size);

  Json result = Json::object();
  result.set("result_label", label)
      .set("label", display_name(label))
      .set("output_size", output_size)
      .set("input_size", input_size)
      .set("reduction_percent",
           input_size != 0 ? (input_bytes - output_bytes) * 100.0 / input_bytes
                           : 0.0)
      .set("compression_ratio",
           output_size != 0 ? input_bytes / output_bytes : 0.0)
      .set("compress_elapsed_seconds", compression.elapsed_seconds)
      .set("decompress_elapsed_seconds", decompression.elapsed_seconds)
      .set("compress_max_rss_kb", compression.max_rss_kb)
      .set("decompress_max_rss_kb", decompression.max_rss_kb)
      .set("roundtrip_status", fastq_match(inputs, outputs) ? "pass" : "FAIL")
      .set("compress_steps",
           steps_to_json(parse_step_timings(compression.output),
                         "TOTAL compression", compression.elapsed_seconds))
      .set("decompress_steps",
           steps_to_json(parse_step_timings(decompression.output),
                         "TOTAL decompression", decompression.elapsed_seconds));
  return result;
}

// Width in characters rather than bytes (the headers contain UTF-8).
auto display_width(const std::string &text) -> std::size_t {
  constexpr unsigned char kUtf8ContinuationMask = 0xC0U;
  constexpr unsigned char kUtf8ContinuationBits = 0x80U;
  return static_cast<std::size_t>(std::ranges::count_if(text, [](char current) {
    return (static_cast<unsigned char>(current) & kUtf8ContinuationMask) !=
           kUtf8ContinuationBits;
  }));
}

using Row = std::vector<std::string>;

void print_table(const Row &headers, const std::vector<Row> &rows) {
  std::vector<std::size_t> widths;
  std::ranges::transform(headers, std::back_inserter(widths), display_width);
  for (const Row &row : rows) {
    for (std::size_t column = 0; column < row.size(); ++column) {
      widths.at(column) =
          std::max(widths.at(column), display_width(row.at(column)));
    }
  }
  const auto print_row = [&widths](const Row &row) {
    std::string line;
    for (std::size_t column = 0; column < row.size(); ++column) {
      const std::string padding(
          widths.at(column) - display_width(row.at(column)), ' ');
      // The first column is left aligned, all others right aligned.
      line += column == 0 ? row.at(column) + padding
                          : "  " + padding + row.at(column);
    }
    print_line(line);
  };
  print_row(headers);
  Row rule;
  std::ranges::transform(
      widths, std::back_inserter(rule),
      [](std::size_t width) { return std::string(width, '-'); });
  print_row(rule);
  for (const Row &row : rows) {
    print_row(row);
  }
}

void print_comparison(const std::vector<Json> &results) {
  std::vector<Row> rows;
  std::ranges::transform(
      results, std::back_inserter(rows), [](const Json &result) -> Row {
        return {
            result.at("label").string(),
            format_thousands(result.at("output_size").integer()),
            format_fixed(result.at("compression_ratio").number(), 3) + "x",
            format_fixed(result.at("reduction_percent").number(), 2) + "%",
            format_fixed(result.at("compress_elapsed_seconds").number(), 1),
            format_fixed(result.at("decompress_elapsed_seconds").number(), 1),
            result.at("roundtrip_status").string(),
        };
      });
  print_line("\nComparison results");
  print_line("  input (uncompressed): " +
             format_thousands(results.front().at("input_size").integer()) +
             " bytes");
  print_table(
      {
          "Tool",
          "Compressed",
          "Ratio",
          "Reduce",
          "Comp (s)",
          "Decomp (s)",
          "Round-trip",
      },
      rows);
  const auto winner = [&results](const std::string &field) {
    return std::ranges::min_element(
               results,
               [&field](const Json &left, const Json &right) {
                 return left.at(field).number() < right.at(field).number();
               })
        ->at("label")
        .string();
  };
  print_line("  size winner:  " + winner("output_size"));
  print_line("  speed winner: " + winner("compress_elapsed_seconds"));
}

void print_stages(const std::vector<Json> &results, const std::string &key,
                  std::string_view title) {
  std::vector<std::string> stages;
  std::vector<std::map<std::string, double>> timings;
  Row headers{"Stage"};
  for (const Json &result : results) {
    headers.push_back(result.at("label").string());
    auto &lookup = timings.emplace_back();
    for (const Json &step : result.at(key).items()) {
      const std::string &name = step.items().at(0).string();
      lookup[name] = step.items().at(1).number();
      if (std::ranges::find(stages, name) == stages.end()) {
        stages.push_back(name);
      }
    }
  }
  headers.emplace_back("\xCE\x94 mem-legacy");

  std::vector<Row> rows;
  for (const std::string &stage : stages) {
    Row row{stage};
    std::map<std::string, double> by_label;
    for (std::size_t index = 0; index < results.size(); ++index) {
      const auto found = timings.at(index).find(stage);
      if (found == timings.at(index).end()) {
        row.emplace_back("-");
        continue;
      }
      by_label[headers.at(index + 1)] = found->second;
      row.push_back(format_fixed(found->second, 0));
    }
    const auto memory = by_label.find(display_name("current_memory"));
    const auto legacy = by_label.find(display_name("legacy"));
    if (memory != by_label.end() && legacy != by_label.end() &&
        !stage.starts_with("TOTAL")) {
      const double delta = memory->second - legacy->second;
      row.push_back((delta >= 0 ? "+" : "") + format_fixed(delta, 0));
    } else {
      row.emplace_back("-");
    }
    rows.push_back(std::move(row));
  }
  print_line("\n" + std::string(title));
  print_table(headers, rows);
}

} // namespace

auto run_prepare_inputs() -> int {
  ensure_inputs();
  return 0;
}

auto run_comparison(const std::string &label) -> int {
  const bool legacy = label == "legacy";
  std::vector<std::string> runner;
  if (legacy) {
    runner = legacy_runner();
  } else {
    ensure_spring_binary(spring_binary());
    runner = {spring_binary().string()};
  }
  const std::vector<fs::path> inputs = ensure_inputs();
  const std::size_t longest_read = max_read_length(inputs.at(0));
  std::string names;
  for (const fs::path &input : inputs) {
    names += (names.empty() ? "" : ", ") + input.filename().string();
  }
  print_line("Comparison inputs: " + names + " (max read length " +
             std::to_string(longest_read) + ")");

  const Json result = run_benchmark(label, runner, inputs, longest_read);
  result.save(result_path(label));
  print_line("Stored result: " + result_path(label).string());
  // Keep the stored result for inspection, but make the job fail.
  if (!legacy && result.at("roundtrip_status").string() != "pass") {
    throw std::runtime_error(
        label + ": SPRING2 round trip did not reproduce the input");
  }
  return 0;
}

auto run_report() -> int {
  std::vector<Json> results;
  for (const std::string_view label : kLabels) {
    const fs::path path = result_path(std::string(label));
    std::ifstream input(path, std::ios::binary);
    if (!input) {
      throw std::runtime_error("Missing comparison result for " +
                               std::string(display_name(std::string(label))) +
                               ": " + path.string());
    }
    results.push_back(
        Json::parse(std::string(std::istreambuf_iterator<char>(input),
                                std::istreambuf_iterator<char>())));
  }
  print_comparison(results);
  print_stages(results, "compress_steps",
               "Compression stage timings (seconds; SPRING2 -v / Legacy SPRING "
               "defaults)");
  print_stages(results, "decompress_steps",
               "Decompression stage timings (seconds; SPRING2 -v / Legacy "
               "SPRING defaults)");
  print_line("  Note: SPRING2 step clocks are whole seconds; quiet progress "
             "bars are");
  print_line("  replaced by -v step logs here so stage costs are visible in "
             "CI.");
  return 0;
}

} // namespace spring::bench
