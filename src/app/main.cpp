// DNA/archive I/O / pipeline TUs Implements the Spring command-line entrypoint,
// including option parsing and dispatch to compress/decompress modes.

#include "app/command_api.h"
#include "archive/inspection/archive_audit.h"
#include "archive/inspection/archive_preview.h"
#include "bounded_access.h"
#include "interrupt.h"
#include "interrupt_watchdog.h"
#include "json_writer.h"
#include "params.h"
#include "parse_utils.h"
#include "progress.h"
#include "version.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// Leaf Win32 headers are not self-contained; windows.h supplies their types.
// The APIs used below are declared in the headers included after it.
#include <windows.h> // IWYU pragma: keep
// Windows SDK declares SetConsoleCP here. MinGW puts it in wincon.h (pulled
// in by windows.h) and does not ship this header.
#if __has_include(<consoleapi2.h>)
#include <consoleapi2.h>
#endif
// include-cleaner attributes SIGBREAK to <signal.h>; <csignal> works at runtime
// but is not recognized as its provider.
// NOLINTNEXTLINE(modernize-deprecated-headers)
#include <signal.h>
#include <winnls.h>
// Some Windows headers define min/max as macros; clear them so
// std::min/std::max work normally.
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#endif

namespace {

constexpr double kApproxMemoryCapPerThreadGiB = 1.0;
// Hard ceiling for --threads; prevents accidental worker blowups.
constexpr int kMaxNumThreads = 512;
// Conventional shell status for Ctrl+C: 128 + SIGINT.
constexpr int kInterruptExitCode = 130;
// Leave headroom for polling within the requested one-second response budget.
constexpr auto kInterruptWatchdogTimeout = std::chrono::milliseconds(850);

void force_interrupt_exit() noexcept { std::_Exit(kInterruptExitCode); }

auto default_num_threads() -> int {
  const unsigned int hardware_threads = std::thread::hardware_concurrency();
  if (hardware_threads == 0) {
    return 8;
  }

  const int preferred_threads = static_cast<int>(hardware_threads) - 1;
  return std::min(std::max(1, preferred_threads), 16);
}

struct command_line_options {
  bool help_flag = false;
  bool version_flag = false;
  bool preview_flag = false;
  bool assay_flag = false;
  bool json_flag = false;
  bool compress_flag = false;
  bool decompress_flag = false;
  bool upgrade_flag = false;
  bool format_flag = false;
  bool pairing_only_flag = false;
  bool no_quality_flag = false;
  bool no_ids_flag = false;
  bool audit_flag = false;
  std::string r1_path;
  std::string r2_path;
  std::string r3_path;
  std::string i1_path;
  std::string i2_path;
  std::vector<std::string> input_paths;
  std::vector<std::string> output_paths;
  std::vector<std::string> quality_options;
  int num_threads = default_num_threads();
  bool num_threads_was_explicit = false;
  double memory_cap_gb = 0.0;
  bool memory_cap_was_explicit = false;
  spring::CompressionStorageRoute compression_route =
      spring::CompressionStorageRoute::automatic;
  bool compression_route_was_explicit = false;
  std::string temp_dir;
  int compression_level = spring::DEFAULT_COMPRESSION_LEVEL;
  bool compression_level_was_explicit = false;
  std::string note;
  bool note_was_explicit = false;
  spring::log_level log_level = spring::log_level::quiet;
  bool unzip_flag = false;
};

auto print_invalid_mode_and_exit(const std::string &options_description)
    -> int {
  std::cout
      << "Exactly one of compress, decompress, update, or preview needs to "
         "be specified \n";
  std::cout << options_description << "\n";
  return 1;
}

auto build_options_description() -> std::string {
  std::ostringstream options;
  options
      << "Allowed options:\n\n"
      << "* General Options:\n"
      << "  -h [ --help ]                   produce help message\n"
      << "  -V [ --version ]                produce version information\n"
      << "  -o [ --output ] arg             output file name\n"
      << "                                    - if not specified, it uses "
         "original input\n"
      << "                                      filenames (swapping extension "
         "to .sp during\n"
      << "                                      compression)\n"
      << "                                    - decompress with one "
         "-o <prefix>:\n"
      << "                                      paired-end writes "
         "<prefix>.R1 / .R2;\n"
      << "                                      grouped also adds optional "
         ".R3 / .I1 / .I2\n"
      << "  -t [ --threads ] arg            number of worker threads (" << 1
      << "-" << kMaxNumThreads << ";\n"
      << "                                  default: leave one CPU core free,\n"
      << "                                  up to 16; 8 if unavailable)\n"
      << "  -m [ --memory ] arg (=0)        strict tracked-heap budget in GB; "
         "also\n"
      << "                                  caps threads at about 1 GB per "
         "worker (0 uses\n"
      << "                                  detected available RAM)\n"
      << "  -v [ --verbose ] [arg (=info)]  logging level: info or debug "
         "(default\n"
      << "                                  without -v: progress bar)\n"
      << "---------------------------------------------------------------------"
         "-----------\n"
      << "* Compression Options:\n"
      << "  -c [ --compress ]               compress\n"
      << "  -R1 [ --R1 ] arg                input read-1 file (required)\n"
      << "  -R2 [ --R2 ] arg                input read-2 file (optional; "
         "enables paired-end mode)\n"
      << "  -R3 [ --R3 ] arg                input read-3 file (optional; "
         "requires --R2)\n"
      << "  -I1 [ --I1 ] arg                input index-read-1 file (optional; "
         "requires --R2)\n"
      << "  -I2 [ --I2 ] arg                input index-read-2 file (optional; "
         "requires --I1)\n"
      << "  -l [ --level ] arg (=6)         compression level (1-9) for gzip "
         "output\n"
      << "                                  and read-reordering search\n"
      << "  -s [ --strip ] arg              discard data: i (ids), o (order), "
         "q (quality)\n"
      << "                                  Example: --strip io to drop ids "
         "and order.\n"
      << "  -q [ --qmod ] arg               quality mode: possible modes are\n"
      << "                                    1. -q lossless (default)\n"
      << "                                    2. -q ill_bin (Illumina 8-level "
         "binning)\n"
      << "                                    3. -q binary thr high low "
         "(binary (2-level)\n"
      << "                                      thresholding, quality binned "
         "to high if >=\n"
      << "                                      thr and to low if < thr)\n"
      << "  -n [ --note ] arg               add a custom note to the archive\n"
      << "  -r [ --compression-route ] arg (=auto)\n"
      << "                                  advanced: force compression route\n"
      << "                                  auto | memory | disk (default:\n"
      << "                                  auto)\n"
      << "  -w [ --tmp-dir ] arg            advanced: directory for disk-path\n"
      << "                                  workspaces (.work-tmp /\n"
      << "                                  .grouped-tmp); default is beside\n"
      << "                                  the output archive\n"
      << "  -a [ --audit ]                  enable integrity verification; "
         "with --preview,\n"
      << "                                  perform full archive audit\n"
      << "---------------------------------------------------------------------"
         "-----------\n"
      << "* Decompression Options:\n"
      << "  -d [ --decompress ]             decompress\n"
      << "  -i [ --input ] arg              input archive file (.sp)\n"
      << "                                  or pass <archive.sp> positionally\n"
      << "  -a [ --audit ]                  run a full archive integrity "
         "audit\n"
      << "                                  before writing outputs\n"
      << "  -u [ --unzip ]                  during decompression, force\n"
      << "                                  plain-text output (and strip .gz\n"
      << "                                  from generated default/prefix "
         "names)\n"
      << "---------------------------------------------------------------------"
         "-----------\n"
      << "* Update Options:\n"
      << "  --update                        update an archive\n"
      << "  --format                        convert to the current archive "
         "format\n"
      << "  -i [ --input ] arg              source archive\n"
      << "  -o [ --output ] arg             output archive (default: input)\n"
      << "  -n, -l, -s, -q, -r, -w, -a      compression and audit options\n"
      << "---------------------------------------------------------------------"
         "-----------\n"
      << "* Preview Options:\n"
      << "  -p [ --preview ]                inspect archive metadata without\n"
      << "                                  decompression\n"
      << "  -i [ --input ] arg              input archive file (.sp)\n"
      << "                                  or pass <archive.sp> positionally\n"
      << "  -y [ --assay ]                  report recorded assay or detect "
         "it\n"
      << "                                  from one decoded read block\n"
      << "  -a [ --audit ]                  verify the archive without "
         "writing\n"
      << "                                  output (container integrity plus\n"
      << "                                  record digests) instead of\n"
      << "                                  printing metadata; reports\n"
      << "                                  VERIFIED, SKIPPED or FAILED and\n"
      << "                                  exits non-zero on FAILED\n"
      << "  -j [ --json ]                   print the metadata (or, with\n"
      << "                                  --audit, the audit result) as one\n"
      << "                                  JSON document on stdout\n\n"
      << "For full documentation and examples see: "
         "https://spring2.readthedocs.io/";
  return options.str();
}

auto strip_quotes(const std::string &value) -> std::string {
  if (value.size() >= 2 && ((value.front() == '"' && value.back() == '"') ||
                            (value.front() == '\'' && value.back() == '\''))) {
    return value.substr(1, value.size() - 2);
  }
  return value;
}

void require_value(const std::vector<std::string> &args, size_t index,
                   const char *option_name) {
  if (index >= args.size()) {
    throw std::runtime_error(std::string("Missing value for ") + option_name);
  }
}

auto collect_option_values(const std::vector<std::string> &args, size_t &index)
    -> std::vector<std::string> {
  std::vector<std::string> values;
  // Always take the first value (caller used require_value). Paths may start
  // with '-' (e.g. -out.sp); further values stop at real option tokens.
  if (index < args.size()) {
    values.push_back(args.at(index++));
  }
  while (index < args.size() && !spring::is_cli_option_token(args.at(index))) {
    values.push_back(args.at(index));
    index++;
  }
  return values;
}

auto is_verbose_level_token(const std::string &value) -> bool {
  return value == "info" || value == "debug";
}

auto parse_log_level(const std::string &value) -> spring::log_level {
  if (value == "info") {
    return spring::log_level::info;
  }
  if (value == "debug") {
    return spring::log_level::debug;
  }
  throw std::runtime_error("Invalid --verbose level: " + value +
                           ". Valid values are: info, debug.");
}

auto collect_program_arguments(int argc, char **argv)
    -> std::vector<std::string> {
  std::vector<std::string> args;
  if (argc <= 1 || argv == nullptr) {
    return args;
  }
  const std::span<char *> argv_span(argv, static_cast<std::size_t>(argc));
  args.reserve(argv_span.size() - 1);
  for (std::size_t arg_index = 1; arg_index < argv_span.size(); ++arg_index) {
    args.emplace_back(spring::at(argv_span, arg_index));
  }
  return args;
}

auto matches_option(const std::string &arg, const char *short_name,
                    const char *long_name) -> bool {
  return arg == short_name || arg == long_name;
}

void assign_unique_string(std::string &slot, const std::string &value,
                          const char *once_message) {
  if (!slot.empty()) {
    throw std::runtime_error(once_message);
  }
  slot = value;
}

auto parse_switch_flags(const std::string &arg, command_line_options &options)
    -> bool {
  if (matches_option(arg, "-h", "--help")) {
    options.help_flag = true;
    return true;
  }
  if (matches_option(arg, "-V", "--version")) {
    options.version_flag = true;
    return true;
  }
  if (matches_option(arg, "-p", "--preview")) {
    options.preview_flag = true;
    return true;
  }
  if (matches_option(arg, "-y", "--assay")) {
    options.assay_flag = true;
    return true;
  }
  if (matches_option(arg, "-j", "--json")) {
    options.json_flag = true;
    return true;
  }
  if (matches_option(arg, "-c", "--compress")) {
    options.compress_flag = true;
    return true;
  }
  if (matches_option(arg, "-d", "--decompress")) {
    options.decompress_flag = true;
    return true;
  }
  if (arg == "--update") {
    options.upgrade_flag = true;
    return true;
  }
  if (arg == "--format") {
    options.format_flag = true;
    return true;
  }
  if (matches_option(arg, "-a", "--audit")) {
    options.audit_flag = true;
    return true;
  }
  if (matches_option(arg, "-u", "--unzip")) {
    options.unzip_flag = true;
    return true;
  }
  return false;
}

auto parse_strip_option(const std::string &arg,
                        const std::vector<std::string> &args, size_t &index,
                        command_line_options &options) -> bool {
  if (!matches_option(arg, "-s", "--strip")) {
    return false;
  }
  require_value(args, index, "--strip");
  const std::string &strip_options = args.at(index++);
  if (strip_options.empty()) {
    throw std::runtime_error("--strip requires a non-empty value. Valid "
                             "characters are: i, o, q.");
  }
  for (const char strip_char : strip_options) {
    switch (strip_char) {
    case 'i':
      options.no_ids_flag = true;
      break;
    case 'o':
      options.pairing_only_flag = true;
      break;
    case 'q':
      options.no_quality_flag = true;
      break;
    default:
      throw std::runtime_error("Invalid character '" +
                               std::string(1, strip_char) +
                               "' in --strip. Valid are: i, o, q.");
    }
  }
  return true;
}

auto parse_thread_option(const std::string &arg,
                         const std::vector<std::string> &args, size_t &index,
                         command_line_options &options) -> bool {
  if (!matches_option(arg, "-t", "--threads")) {
    return false;
  }
  require_value(args, index, "--threads");
  if (options.num_threads_was_explicit) {
    throw std::runtime_error("--threads/-t can only be specified once.");
  }
  options.num_threads = spring::parse_int_or_throw(
      args.at(index++), "Invalid number of threads.");
  options.num_threads_was_explicit = true;
  return true;
}

auto parse_memory_option(const std::string &arg,
                         const std::vector<std::string> &args, size_t &index,
                         command_line_options &options) -> bool {
  if (!matches_option(arg, "-m", "--memory")) {
    return false;
  }
  require_value(args, index, "--memory");
  if (options.memory_cap_was_explicit) {
    throw std::runtime_error("--memory/-m can only be specified once.");
  }
  options.memory_cap_gb =
      spring::parse_double_or_throw(args.at(index++), "Invalid memory cap.");
  options.memory_cap_was_explicit = true;
  return true;
}

auto parse_route_option(const std::string &arg,
                        const std::vector<std::string> &args, size_t &index,
                        command_line_options &options) -> bool {
  if (!matches_option(arg, "-r", "--compression-route")) {
    return false;
  }
  require_value(args, index, "--compression-route");
  if (options.compression_route_was_explicit) {
    throw std::runtime_error(
        "--compression-route/-r can only be specified once.");
  }
  const std::string route = strip_quotes(args.at(index++));
  if (route == "auto") {
    options.compression_route = spring::CompressionStorageRoute::automatic;
  } else if (route == "memory") {
    options.compression_route = spring::CompressionStorageRoute::memory;
  } else if (route == "disk") {
    options.compression_route = spring::CompressionStorageRoute::disk;
  } else {
    throw std::runtime_error("Invalid --compression-route/-r value: " + route +
                             ". Valid values are: auto, memory, disk.");
  }
  options.compression_route_was_explicit = true;
  return true;
}

auto parse_temp_dir_option(const std::string &arg,
                           const std::vector<std::string> &args, size_t &index,
                           command_line_options &options) -> bool {
  if (!matches_option(arg, "-w", "--tmp-dir")) {
    return false;
  }
  require_value(args, index, "--tmp-dir");
  if (!options.temp_dir.empty()) {
    throw std::runtime_error("--tmp-dir/-w can only be specified once.");
  }
  options.temp_dir = strip_quotes(args.at(index++));
  if (options.temp_dir.empty()) {
    throw std::runtime_error("--tmp-dir/-w requires a non-empty path.");
  }
  return true;
}

auto parse_level_option(const std::string &arg,
                        const std::vector<std::string> &args, size_t &index,
                        command_line_options &options) -> bool {
  if (!matches_option(arg, "-l", "--level")) {
    return false;
  }
  require_value(args, index, "--level");
  if (options.compression_level_was_explicit) {
    throw std::runtime_error("--level/-l can only be specified once.");
  }
  options.compression_level = spring::parse_int_or_throw(
      args.at(index++), "Invalid compression level.");
  if (options.compression_level < 1 || options.compression_level > 9) {
    throw std::runtime_error("Compression level must be between 1 and 9.");
  }
  options.compression_level_was_explicit = true;
  return true;
}

auto parse_lane_path_option(const std::string &arg,
                            const std::vector<std::string> &args, size_t &index,
                            command_line_options &options) -> bool {
  if (matches_option(arg, "-R1", "--R1")) {
    require_value(args, index, "--R1");
    assign_unique_string(options.r1_path, strip_quotes(args.at(index++)),
                         "--R1 can only be specified once.");
    return true;
  }
  if (matches_option(arg, "-R2", "--R2")) {
    require_value(args, index, "--R2");
    assign_unique_string(options.r2_path, strip_quotes(args.at(index++)),
                         "--R2 can only be specified once.");
    return true;
  }
  if (matches_option(arg, "-R3", "--R3")) {
    require_value(args, index, "--R3");
    assign_unique_string(options.r3_path, strip_quotes(args.at(index++)),
                         "--R3 can only be specified once.");
    return true;
  }
  if (matches_option(arg, "-I1", "--I1")) {
    require_value(args, index, "--I1");
    assign_unique_string(options.i1_path, strip_quotes(args.at(index++)),
                         "--I1 can only be specified once.");
    return true;
  }
  if (matches_option(arg, "-I2", "--I2")) {
    require_value(args, index, "--I2");
    assign_unique_string(options.i2_path, strip_quotes(args.at(index++)),
                         "--I2 can only be specified once.");
    return true;
  }
  return false;
}

auto append_quoted_values(std::vector<std::string> &destination,
                          const std::vector<std::string> &values) -> void {
  for (const std::string &value : values) {
    destination.push_back(strip_quotes(value));
  }
}

auto parse_input_option(const std::string &arg,
                        const std::vector<std::string> &args, size_t &index,
                        command_line_options &options) -> bool {
  if (!matches_option(arg, "-i", "--input")) {
    return false;
  }
  require_value(args, index, "--input");
  const std::vector<std::string> values = collect_option_values(args, index);
  if (values.empty()) {
    throw std::runtime_error("--input requires at least 1 value.");
  }
  append_quoted_values(options.input_paths, values);
  return true;
}

auto parse_output_option(const std::string &arg,
                         const std::vector<std::string> &args, size_t &index,
                         command_line_options &options) -> bool {
  if (!matches_option(arg, "-o", "--output")) {
    return false;
  }
  require_value(args, index, "--output");
  const std::vector<std::string> values = collect_option_values(args, index);
  if (values.empty()) {
    throw std::runtime_error("--output requires at least 1 value.");
  }
  append_quoted_values(options.output_paths, values);
  return true;
}

auto parse_qmod_option(const std::string &arg,
                       const std::vector<std::string> &args, size_t &index,
                       command_line_options &options) -> bool {
  // Fixed arity per mode so a following path is not swallowed:
  // lossless / ill_bin take only the mode token; binary takes thr high low.
  if (!matches_option(arg, "-q", "--qmod")) {
    return false;
  }
  require_value(args, index, "--qmod");
  if (!options.quality_options.empty()) {
    throw std::runtime_error("--qmod/-q can only be specified once.");
  }
  if (spring::is_cli_option_token(args.at(index))) {
    throw std::runtime_error(
        "--qmod requires a mode: lossless, ill_bin, or binary.");
  }
  const std::string &mode = args.at(index++);
  if (mode == "qvz") {
    throw std::runtime_error(
        "QVZ lossy compression is no longer supported. Use ill_bin or "
        "binary quality modes instead.");
  }
  options.quality_options = {mode};
  if (mode == "lossless" || mode == "ill_bin") {
    return true;
  }
  if (mode != "binary") {
    throw std::runtime_error("Invalid --qmod mode: " + mode +
                             ". Valid modes are: lossless, ill_bin, binary.");
  }
  for (const char *name : {"threshold", "high", "low"}) {
    if (index >= args.size() || spring::is_cli_option_token(args.at(index))) {
      throw std::runtime_error(
          std::string("--qmod binary requires three integers: thr high "
                      "low (missing ") +
          name + ").");
    }
    options.quality_options.push_back(args.at(index++));
  }
  return true;
}

auto parse_note_option(const std::string &arg,
                       const std::vector<std::string> &args, size_t &index,
                       command_line_options &options) -> bool {
  if (!matches_option(arg, "-n", "--note")) {
    return false;
  }
  require_value(args, index, "--note");
  options.note = strip_quotes(args.at(index++));
  options.note_was_explicit = true;
  return true;
}

auto parse_verbose_option(const std::string &arg,
                          const std::vector<std::string> &args, size_t &index,
                          command_line_options &options) -> bool {
  // Optional level arg: only consume the next token when it is a known
  // level. Otherwise leave it as a positional path so
  // `spring -d -v sample.sp` still treats sample.sp as the archive.
  if (!matches_option(arg, "-v", "--verbose")) {
    return false;
  }
  options.log_level = spring::log_level::info;
  if (index < args.size() && !spring::is_cli_option_token(args.at(index)) &&
      is_verbose_level_token(args.at(index))) {
    options.log_level = parse_log_level(args.at(index++));
  }
  return true;
}

void apply_command_line_argument(const std::string &arg,
                                 const std::vector<std::string> &args,
                                 size_t &index, command_line_options &options) {
  if (parse_switch_flags(arg, options) ||
      parse_strip_option(arg, args, index, options) ||
      parse_thread_option(arg, args, index, options) ||
      parse_memory_option(arg, args, index, options) ||
      parse_route_option(arg, args, index, options) ||
      parse_temp_dir_option(arg, args, index, options) ||
      parse_level_option(arg, args, index, options) ||
      parse_lane_path_option(arg, args, index, options) ||
      parse_input_option(arg, args, index, options) ||
      parse_output_option(arg, args, index, options) ||
      parse_qmod_option(arg, args, index, options) ||
      parse_note_option(arg, args, index, options) ||
      parse_verbose_option(arg, args, index, options)) {
    return;
  }
  if (!arg.empty() && arg.at(0) != '-') {
    options.input_paths.push_back(strip_quotes(arg));
    return;
  }
  throw std::runtime_error(std::string("Unknown option: ") + arg);
}

void parse_command_line(int argc, char **argv, command_line_options &options) {
  const std::vector<std::string> args = collect_program_arguments(argc, argv);
  size_t index = 0;
  while (index < args.size()) {
    const std::string &arg = args.at(index++);
    apply_command_line_argument(arg, args, index, options);
  }

  if (options.decompress_flag && !options.compress_flag &&
      options.output_paths.size() > 5) {
    throw std::runtime_error("Decompression accepts at most 5 output files.");
  }
}

auto has_exactly_one_mode(const command_line_options &options) -> bool {
  const int mode_count = static_cast<int>(options.compress_flag) +
                         static_cast<int>(options.decompress_flag) +
                         static_cast<int>(options.upgrade_flag) +
                         static_cast<int>(options.preview_flag);
  return mode_count == 1;
}

auto has_valid_thread_count(const command_line_options &options) -> bool {
  return options.num_threads > 0 && options.num_threads <= kMaxNumThreads;
}

auto has_valid_memory_cap(const command_line_options &options) -> bool {
  return std::isfinite(options.memory_cap_gb) && options.memory_cap_gb >= 0.0;
}

void reject_flag(const char *flag_name, const char *mode_name) {
  throw std::runtime_error(std::string(flag_name) + " is not valid in " +
                           mode_name + " mode.");
}

void validate_mode_specific_flags(const command_line_options &options) {
  if (options.format_flag && !options.upgrade_flag) {
    reject_flag("--format", "non-update");
  }
  if (options.upgrade_flag) {
    if (options.assay_flag) {
      reject_flag("--assay", "update");
    }
    if (options.unzip_flag) {
      reject_flag("--unzip/-u", "update");
    }
    if (options.json_flag) {
      reject_flag("--json", "update");
    }
    return;
  }
  if (options.compress_flag) {
    if (options.unzip_flag) {
      reject_flag("--unzip/-u", "compress");
    }
    if (options.json_flag) {
      reject_flag("--json", "compress");
    }
    return;
  }

  if (options.decompress_flag) {
    if (options.assay_flag) {
      reject_flag("--assay", "decompress");
    }
    if (options.json_flag) {
      reject_flag("--json", "decompress");
    }
    if (options.pairing_only_flag || options.no_quality_flag ||
        options.no_ids_flag) {
      reject_flag("--strip/-s", "decompress");
    }
    if (!options.quality_options.empty()) {
      reject_flag("--qmod/-q", "decompress");
    }
    if (!options.note.empty()) {
      reject_flag("--note/-n", "decompress");
    }
    if (options.compression_level_was_explicit) {
      reject_flag("--level/-l", "decompress");
    }
    if (options.compression_route_was_explicit) {
      reject_flag("--compression-route/-r", "decompress");
    }
    if (!options.temp_dir.empty()) {
      reject_flag("--tmp-dir/-w", "decompress");
    }
    return;
  }

  // Preview mode (with or without --audit) is read-only.
  const char *const inspection_mode = "preview";
  if (options.unzip_flag) {
    reject_flag("--unzip/-u", inspection_mode);
  }
  if (options.pairing_only_flag || options.no_quality_flag ||
      options.no_ids_flag) {
    reject_flag("--strip/-s", inspection_mode);
  }
  if (!options.quality_options.empty()) {
    reject_flag("--qmod/-q", inspection_mode);
  }
  if (!options.note.empty()) {
    reject_flag("--note/-n", inspection_mode);
  }
  if (options.compression_level_was_explicit) {
    reject_flag("--level/-l", inspection_mode);
  }
  if (options.compression_route_was_explicit) {
    reject_flag("--compression-route/-r", inspection_mode);
  }
  if (!options.temp_dir.empty()) {
    reject_flag("--tmp-dir/-w", inspection_mode);
  }
}

void normalize_mode_specific_inputs(command_line_options &options) {
  validate_mode_specific_flags(options);

  if (options.upgrade_flag) {
    if (!options.r1_path.empty() || !options.r2_path.empty() ||
        !options.r3_path.empty() || !options.i1_path.empty() ||
        !options.i2_path.empty()) {
      throw std::runtime_error(
          "Update uses --input <archive.sp>, not --R1/--R2/--R3/--I1/--I2.");
    }
    if (options.input_paths.size() != 1 || options.output_paths.size() > 1) {
      throw std::runtime_error(
          "Update requires one input archive and at most one output archive.");
    }
    return;
  }
  if (options.preview_flag) {
    const char *const mode_title = "Preview";
    if (!options.r1_path.empty() || !options.r2_path.empty() ||
        !options.r3_path.empty() || !options.i1_path.empty() ||
        !options.i2_path.empty()) {
      throw std::runtime_error(
          std::string(mode_title) +
          " mode does not use --R1/--R2/--R3/--I1/--I2. Use --input "
          "<archive.sp> or pass the archive path positionally.");
    }
    if (!options.output_paths.empty()) {
      throw std::runtime_error(std::string(mode_title) +
                               " mode does not produce output files. Omit "
                               "--output.");
    }
    return;
  }

  if (options.compress_flag) {
    if (!options.input_paths.empty()) {
      throw std::runtime_error(
          "Compression does not accept positional paths or --input. Use "
          "--R1 (required) and --R2 (optional).");
    }
    if (options.r1_path.empty()) {
      throw std::runtime_error(
          "Compression requires --R1 <file>. Optionally provide --R2 <file> "
          "for paired-end mode and --R3/--I1/--I2 for extra lanes.");
    }
    if (!options.r3_path.empty() && options.r2_path.empty()) {
      throw std::runtime_error("--R3 requires --R2.");
    }
    if (!options.i2_path.empty() && options.i1_path.empty()) {
      throw std::runtime_error("--I2 requires --I1.");
    }
    if (!options.i1_path.empty() && options.r2_path.empty()) {
      throw std::runtime_error(
          "--I1/--I2 currently require paired-end reads (--R2).");
    }
    options.input_paths.push_back(options.r1_path);
    if (!options.r2_path.empty()) {
      options.input_paths.push_back(options.r2_path);
    }
    if (!options.r3_path.empty()) {
      options.input_paths.push_back(options.r3_path);
    }
    if (!options.i1_path.empty()) {
      options.input_paths.push_back(options.i1_path);
    }
    if (!options.i2_path.empty()) {
      options.input_paths.push_back(options.i2_path);
    }
    return;
  }

  if (!options.r1_path.empty() || !options.r2_path.empty() ||
      !options.r3_path.empty() || !options.i1_path.empty() ||
      !options.i2_path.empty()) {
    throw std::runtime_error(
        "Decompression does not use --R1/--R2/--R3/--I1/--I2. Use --input "
        "<archive.sp>.");
  }
}

void validate_io_parameters(const command_line_options &options) {
  // Validate input files: must exist and be readable
  if (options.input_paths.empty()) {
    throw std::runtime_error("No input files specified.");
  }

  if (options.preview_flag && options.input_paths.size() != 1) {
    throw std::runtime_error("Preview requires exactly 1 input archive, but " +
                             std::to_string(options.input_paths.size()) +
                             " provided.");
  }

  for (const auto &path : options.input_paths) {
    if (path.empty()) {
      throw std::runtime_error("Input path cannot be empty.");
    }
    std::error_code exists_ec;
    const bool input_exists = std::filesystem::exists(path, exists_ec);
    if (exists_ec) {
      throw std::runtime_error("Unable to access input path: " + path + " (" +
                               exists_ec.message() + ")");
    }
    if (!input_exists) {
      throw std::runtime_error("Input file does not exist: " + path);
    }
    std::error_code regular_ec;
    const bool input_regular =
        std::filesystem::is_regular_file(path, regular_ec);
    if (regular_ec) {
      throw std::runtime_error("Unable to access input path: " + path + " (" +
                               regular_ec.message() + ")");
    }
    if (!input_regular) {
      throw std::runtime_error("Input path is not a regular file: " + path);
    }
  }

  // Validate output paths: directories must exist or be creatable
  if (!options.output_paths.empty()) {
    for (const auto &path : options.output_paths) {
      if (path.empty()) {
        throw std::runtime_error("Output path cannot be empty.");
      }
      const std::filesystem::path output_path(path);
      const std::filesystem::path parent_dir = output_path.parent_path();
      if (!parent_dir.empty()) {
        std::error_code parent_ec;
        const bool parent_exists =
            std::filesystem::exists(parent_dir, parent_ec);
        if (parent_ec) {
          throw std::runtime_error("Unable to access output directory: " +
                                   parent_dir.generic_string() + " (" +
                                   parent_ec.message() + ")");
        }
        if (!parent_exists) {
          throw std::runtime_error("Output directory does not exist: " +
                                   parent_dir.generic_string());
        }
      }
    }
  }

  // Validate compression input count: supports 1 to 5 files depending
  // on whether index reads are provided.
  if (options.compress_flag &&
      (options.input_paths.empty() || options.input_paths.size() > 5)) {
    throw std::runtime_error(
        "Compression accepts between 1 and 5 input files, but " +
        std::to_string(options.input_paths.size()) + " provided.");
  }

  if (options.compress_flag && options.output_paths.size() > 1) {
    throw std::runtime_error(
        "Compression accepts at most 1 output archive, but " +
        std::to_string(options.output_paths.size()) + " specified.");
  }

  if (options.decompress_flag && options.input_paths.size() != 1) {
    throw std::runtime_error(
        "Decompression requires exactly 1 input archive, but " +
        std::to_string(options.input_paths.size()) + " provided.");
  }

  // Validate decompression output count: grouped archives may require up to 5
  // outputs (R1, R2, R3, I1, I2).
  if (options.decompress_flag && options.output_paths.size() > 5) {
    throw std::runtime_error(
        "Decompression accepts at most 5 output files, but " +
        std::to_string(options.output_paths.size()) + " specified.");
  }
}

auto max_threads_for_memory_cap_gb(const double memory_cap_gb) -> int {
  if (!(memory_cap_gb > 0.0) || !std::isfinite(memory_cap_gb)) {
    return 0;
  }

  const double capped_threads =
      std::floor(memory_cap_gb / kApproxMemoryCapPerThreadGiB);
  // Avoid UB from casting values outside the int range (e.g. --memory 1e20).
  if (capped_threads >= static_cast<double>(std::numeric_limits<int>::max())) {
    return std::numeric_limits<int>::max();
  }
  return std::max(1, static_cast<int>(capped_threads));
}

void apply_memory_cap(command_line_options &options) {
  const int memory_capped_threads =
      max_threads_for_memory_cap_gb(options.memory_cap_gb);
  if (memory_capped_threads == 0 ||
      options.num_threads <= memory_capped_threads) {
    return;
  }

  if (options.num_threads_was_explicit) {
    std::cout << "Memory cap detected; reducing requested thread count from "
              << options.num_threads << " to " << memory_capped_threads
              << ".\n";
  } else {
    std::cout << "Memory cap detected; reducing default thread count from "
              << options.num_threads << " to " << memory_capped_threads
              << ".\n";
  }
  options.num_threads = memory_capped_threads;
}

auto print_unexpected_error_and_exit(const std::string &error_message) -> int {
  std::cout << error_message << "\n";
  return 1;
}

void run_requested_mode(const command_line_options &options) {
  if (options.upgrade_flag) {
    spring::UpdateOptions update;
    update.input_path = options.input_paths.at(0);
    update.output_path = options.output_paths.empty()
                             ? update.input_path
                             : options.output_paths.at(0);
    update.num_threads = options.num_threads;
    update.memory_cap_gb = options.memory_cap_gb;
    update.compression_route = options.compression_route;
    update.compression_level = options.compression_level;
    update.temp_dir = options.temp_dir;
    update.verbosity = options.log_level;
    update.format = options.format_flag;
    update.audit = options.audit_flag;
    update.level_explicit = options.compression_level_was_explicit;
    update.route_explicit = options.compression_route_was_explicit;
    update.strip_order = options.pairing_only_flag;
    update.strip_quality = options.no_quality_flag;
    update.strip_ids = options.no_ids_flag;
    update.quality_options = options.quality_options;
    if (options.note_was_explicit) {
      update.note = options.note;
    }
    spring::update(update);
    return;
  }
  if (options.compress_flag) {
    if (options.assay_flag) {
      std::cerr << "Warning: --assay is deprecated and has no effect during "
                   "compression.\n";
    }
    spring::compress({
        .input_paths = options.input_paths,
        .output_paths = options.output_paths,
        .num_threads = options.num_threads,
        .strip_order = options.pairing_only_flag,
        .strip_quality = options.no_quality_flag,
        .strip_ids = options.no_ids_flag,
        .quality_options = options.quality_options,
        .compression_level = options.compression_level,
        .note = options.note,
        .verbosity = options.log_level,
        .audit = options.audit_flag,
        .r3_path = options.r3_path,
        .i1_path = options.i1_path,
        .i2_path = options.i2_path,
        .memory_cap_gb = options.memory_cap_gb,
        .compression_route = options.compression_route,
        .temp_dir = options.temp_dir,
    });
    return;
  }

  // Honor -a/--audit with decompress: full in-memory audit first so a corrupt
  // archive fails before outputs are written. Decompress still runs its own
  // per-stream CRC check while writing.
  if (options.audit_flag) {
    spring::perform_audit(options.input_paths.front(), options.num_threads);
  }
  spring::decompress(options.input_paths, options.output_paths,
                     options.num_threads, options.log_level,
                     options.unzip_flag);
}

void log_options_for_debugging(const command_line_options &options) {
  if (!spring::Logger::is_debug_enabled()) {
    return;
  }

  SPRING_LOG_DEBUG("CLI mode: " +
                   std::string(options.compress_flag     ? "compress"
                               : options.decompress_flag ? "decompress"
                               : options.upgrade_flag    ? "update"
                                                         : "preview/test"));
  const char *compression_route_name = "auto";
  if (options.compression_route == spring::CompressionStorageRoute::memory) {
    compression_route_name = "memory";
  } else if (options.compression_route ==
             spring::CompressionStorageRoute::disk) {
    compression_route_name = "disk";
  }
  SPRING_LOG_DEBUG(
      "CLI settings: threads=" + std::to_string(options.num_threads) +
      ", memory_cap_gb=" + std::to_string(options.memory_cap_gb) +
      ", compression_route=" + std::string(compression_route_name) +
      ", temp_dir=" +
      (options.temp_dir.empty() ? std::string("<default>") : options.temp_dir) +
      ", level=" + std::to_string(options.compression_level) + ", log_level=" +
      std::string(options.log_level == spring::log_level::debug ? "debug"
                                                                : "info") +
      ", audit=" + std::string(options.audit_flag ? "true" : "false") +
      ", unzip=" + std::string(options.unzip_flag ? "true" : "false"));

  SPRING_LOG_DEBUG(
      "CLI strip flags: order=" +
      std::string(options.pairing_only_flag ? "true" : "false") +
      ", quality=" + std::string(options.no_quality_flag ? "true" : "false") +
      ", ids=" + std::string(options.no_ids_flag ? "true" : "false"));

  SPRING_LOG_DEBUG(
      "CLI paths: inputs=" + std::to_string(options.input_paths.size()) +
      ", outputs=" + std::to_string(options.output_paths.size()));
}

auto print_interrupt_and_exit() -> int {
  std::cerr << "Interrupted.\n";
  return kInterruptExitCode;
}

auto handle_run_exception(const std::exception &error) -> int {
  if (spring::interrupt_requested()) {
    return print_interrupt_and_exit();
  }
  return print_unexpected_error_and_exit(
      std::string("Program terminated unexpectedly with error: ") +
      error.what());
}

constexpr int kJsonSchemaVersion = 1;

// In JSON mode stdout must stay one valid document, so failures are reported
// as a JSON error object there and as plain text on stderr.
auto report_inspection_error(const command_line_options &options,
                             const std::string &message) -> int {
  if (!options.json_flag) {
    return print_unexpected_error_and_exit(message);
  }
  spring::json_writer writer(std::cout);
  writer.begin_object();
  writer.field("schema_version", options.audit_flag
                                     ? kJsonSchemaVersion
                                     : spring::kPreviewJsonSchemaVersion);
  writer.field("command", options.audit_flag ? "audit" : "preview");
  writer.field("status", "error");
  writer.field("error", message);
  writer.end_object();
  writer.finish();
  std::cerr << message << '\n';
  return 1;
}

// Runs preview mode. Returns the process exit code: 0 on success (or an audit
// that verified or had nothing to verify), 1 on any error or failed audit.
auto run_inspection_mode(const command_line_options &options) -> int {
  const std::string &archive_path = options.input_paths.front();
  try {
    int exit_code = 0;
    std::optional<spring::archive_assay_result> assay;
    if (options.assay_flag) {
      assay = spring::inspect_archive_assay(archive_path, options.num_threads);
    }
    const auto *assay_result = assay ? &*assay : nullptr;
    if (options.audit_flag) {
      const spring::ArchiveAuditStatus status = spring::report_archive_audit(
          archive_path, std::cout, options.json_flag, assay_result,
          options.num_threads);
      exit_code = status == spring::ArchiveAuditStatus::failed ? 1 : 0;
    } else if (options.json_flag) {
      spring::preview_json(archive_path, std::cout, assay_result);
    } else {
      spring::preview(archive_path, assay_result);
    }
    if (spring::interrupt_requested()) {
      return print_interrupt_and_exit();
    }
    return exit_code;
  } catch (const std::exception &error) {
    if (spring::interrupt_requested()) {
      return print_interrupt_and_exit();
    }
    return report_inspection_error(
        options, std::string("Program terminated unexpectedly with error: ") +
                     error.what());
  } catch (...) {
    if (spring::interrupt_requested()) {
      return print_interrupt_and_exit();
    }
    return report_inspection_error(options, "Program terminated unexpectedly");
  }
}

// Async-signal-safe: only touch an atomic flag. A second Ctrl+C restores the
// default handler and re-raises so the process can be force-killed.
void signal_handler(int signum) {
  if (spring::interrupt_requested()) {
    if (std::signal(signum, SIG_DFL) == SIG_ERR || std::raise(signum) != 0) {
      std::_Exit(kInterruptExitCode);
    }
    return;
  }
  spring::request_interrupt();
}

auto run_command_line(int argc, char **argv) -> int {
  if (argc <= 0 || argv == nullptr) {
    std::cerr << "Invalid argument vector.\n";
    return 1;
  }

  spring::clear_interrupt();
  if (std::signal(SIGINT, signal_handler) == SIG_ERR) {
    return print_unexpected_error_and_exit("Cannot install SIGINT handler");
  }
#ifdef _WIN32
  if (std::signal(SIGBREAK, signal_handler) == SIG_ERR) {
    return print_unexpected_error_and_exit("Cannot install SIGBREAK handler");
  }
#else
  if (std::signal(SIGTERM, signal_handler) == SIG_ERR) {
    return print_unexpected_error_and_exit("Cannot install SIGTERM handler");
  }
#endif
  const spring::InterruptWatchdog watchdog(kInterruptWatchdogTimeout,
                                           force_interrupt_exit);

#ifdef _WIN32
  // Make stdout/stderr fully unbuffered so every write is immediately
  // committed to the file handle before any potential crash.
  const int stdout_status = setvbuf(stdout, nullptr, _IONBF, 0);
  const int stderr_status = setvbuf(stderr, nullptr, _IONBF, 0);
  if (stdout_status != 0) {
    std::cerr << "Warning: cannot disable stdout buffering.\n";
  }
  if (stderr_status != 0) {
    std::cerr << "Warning: cannot disable stderr buffering.\n";
  }
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;
  // Prefer UTF-8 console I/O; the embedded UTF-8 activeCodePage manifest
  // also makes narrow main() argv UTF-8 on Windows 10 1903+.
  SetConsoleCP(CP_UTF8);
  SetConsoleOutputCP(CP_UTF8);
#endif

  command_line_options options;
  const std::string options_description = build_options_description();

  // With `-p --json` stdout must stay a single JSON document even when an
  // option is rejected.
  auto const report_option_error = [&](const std::string &message,
                                       const bool with_usage) -> int {
    if (options.json_flag && options.preview_flag) {
      return report_inspection_error(options, message);
    }
    std::cout << message << "\n";
    if (with_usage) {
      std::cout << options_description << "\n";
    }
    return 1;
  };

  try {
    parse_command_line(argc, argv, options);
    // JSON mode keeps stdout a single document, so -v logging is ignored.
    spring::Logger::set_level(options.json_flag ? spring::log_level::quiet
                                                : options.log_level);
  } catch (const std::exception &e) {
    return report_option_error(e.what(), true);
  }

  if (options.help_flag) {
    std::cout << options_description << "\n";
    return 0;
  }
  if (options.version_flag) {
    std::cout << "spring2 version " << spring::VERSION << "\n";
    return 0;
  }

  if (!has_exactly_one_mode(options)) {
    return print_invalid_mode_and_exit(options_description);
  }

  if (!has_valid_thread_count(options)) {
    return report_option_error("Number of threads must be between 1 and " +
                                   std::to_string(kMaxNumThreads) + ".",
                               false);
  }

  if (!has_valid_memory_cap(options)) {
    return report_option_error(
        "Memory cap must be a finite non-negative value.", false);
  }

  try {
    normalize_mode_specific_inputs(options);
  } catch (const std::exception &e) {
    return report_option_error(e.what(), true);
  }

  // Validate I/O parameters early: input files exist, output paths are valid.
  // This ensures any error during run_requested_mode is a true runtime error,
  // not a parameter issue.
  try {
    validate_io_parameters(options);
  } catch (const std::exception &e) {
    return report_option_error(e.what(), true);
  }

  if (options.preview_flag) {
    return run_inspection_mode(options);
  }

  apply_memory_cap(options);
  log_options_for_debugging(options);
  try {
    run_requested_mode(options);
    if (spring::interrupt_requested()) {
      return print_interrupt_and_exit();
    }
  } catch (const std::exception &e) {
    return handle_run_exception(e);
  } catch (...) {
    if (spring::interrupt_requested()) {
      return print_interrupt_and_exit();
    }
    return print_unexpected_error_and_exit("Program terminated unexpectedly");
  }
  return 0;
}

} // namespace

auto main(int argc, char **argv) -> int {
  try {
    return run_command_line(argc, argv);
  } catch (const std::exception &e) {
    try {
      return handle_run_exception(e);
    } catch (...) {
      return 1;
    }
  } catch (...) {
    try {
      if (spring::interrupt_requested()) {
        return print_interrupt_and_exit();
      }
      return print_unexpected_error_and_exit("Program terminated unexpectedly");
    } catch (...) {
      return 1;
    }
  }
}
