// Implements the Spring command-line entrypoint, including option parsing
// and dispatch to compress/decompress modes.

#include "params.h"
#include "parse_utils.h"
#include "progress.h"
#include "version.h"
#include "workflow_api.h"
#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <limits>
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
#include <windows.h>
// omp.h (in pch.h) may pull in <windows.h> without NOMINMAX, defining
// min/max as macros.  Undefine them here so std::min/std::max work normally.
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#endif

namespace {

constexpr double kApproxMemoryCapPerThreadGiB = 1.0;
// Hard ceiling for --threads; prevents accidental OpenMP/worker blowups.
constexpr int kMaxNumThreads = 512;

int default_num_threads() {
  const unsigned int hardware_threads = std::thread::hardware_concurrency();
  if (hardware_threads == 0)
    return 8;

  const int preferred_threads = static_cast<int>(hardware_threads) - 1;
  return std::min(std::max(1, preferred_threads), 16);
}

struct command_line_options {
  bool help_flag = false;
  bool version_flag = false;
  bool preview_flag = false;
  bool compress_flag = false;
  bool decompress_flag = false;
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
  std::string assay = "auto";
  bool assay_was_explicit = false;
  uint32_t cb_len = 16;
  bool cb_len_was_explicit = false;
  spring::log_level log_level = spring::log_level::quiet;
  bool unzip_flag = false;
};

int print_invalid_mode_and_exit(const std::string &options_description) {
  std::cout << "Exactly one of compress, decompress, or preview needs to be "
               "specified \n";
  std::cout << options_description << "\n";
  return 1;
}

std::string build_options_description() {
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
      << "  -t [ --threads ] arg            number of threads (default:\n"
      << "                                  min(max(1, hw_threads - 1), 16);\n"
      << "                                  max " << kMaxNumThreads << ")\n"
      << "  -m [ --memory ] arg (=0)        approximate memory budget in GB; "
         "also\n"
      << "                                  caps threads at about 1 GB per "
         "worker (0 uses\n"
      << "                                  detected free RAM for routing and "
         "skips that\n"
      << "                                  thread cap)\n"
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
      << "  -l [ --level ] arg (=6)         compression level (1-9) to use for "
         "output\n"
      << "                                  (.gz) formatting (passed to gzip "
         "unchanged\n"
      << "                                  and scaled to Zstd 1-22 "
         "internally)\n"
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
      << "  -y [ --assay ] arg (=auto)      specify assay type. Valid "
         "choices:\n"
      << "                                  auto, dna, rna, atac, bisulfite,\n"
      << "                                  sc-rna, sc-atac, sc-bisulfite\n"
      << "  -b [ --cb-len ] arg (=16)       cellular barcode length in bases.\n"
      << "                                  With explicit -y sc-rna and no "
         "I1,\n"
      << "                                  strips that many R1 prefix bases.\n"
      << "                                  Auto-detected sc-rna also "
         "requires\n"
      << "                                  this flag (high confidence). "
         "Ignored\n"
      << "                                  when I1 is present.\n"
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
      << "* Preview Options:\n"
      << "  -p [ --preview ]                inspect archive metadata without\n"
      << "                                  decompression\n"
      << "  -i [ --input ] arg              input archive file (.sp)\n"
      << "                                  or pass <archive.sp> positionally\n"
      << "  -a [ --audit ]                  perform full archive integrity\n"
      << "                                  check without decompression\n\n"
      << "For full documentation and examples see: "
         "https://spring2.readthedocs.io/";
  return options.str();
}

std::string strip_quotes(const std::string &value) {
  if (value.size() >= 2 && ((value.front() == '"' && value.back() == '"') ||
                            (value.front() == '\'' && value.back() == '\''))) {
    return value.substr(1, value.size() - 2);
  }
  return value;
}

void require_value(const std::vector<std::string> &args, size_t index,
                   const char *option_name) {
  if (index >= args.size())
    throw std::runtime_error(std::string("Missing value for ") + option_name);
}

std::vector<std::string>
collect_option_values(const std::vector<std::string> &args, size_t &index) {
  std::vector<std::string> values;
  // Always take the first value (caller used require_value). Paths may start
  // with '-' (e.g. -out.sp); further values stop at real option tokens.
  if (index < args.size()) {
    values.push_back(args[index++]);
  }
  while (index < args.size() && !spring::is_cli_option_token(args[index])) {
    values.push_back(args[index]);
    index++;
  }
  return values;
}

bool is_verbose_level_token(const std::string &value) {
  return value == "info" || value == "debug";
}

spring::log_level parse_log_level(const std::string &value) {
  if (value == "info")
    return spring::log_level::info;
  if (value == "debug")
    return spring::log_level::debug;
  throw std::runtime_error("Invalid --verbose level: " + value +
                           ". Valid values are: info, debug.");
}

void parse_command_line(int argc, char **argv, command_line_options &options) {
  const std::vector<std::string> args(argv + 1, argv + argc);
  size_t index = 0;

  while (index < args.size()) {
    const std::string &arg = args[index++];

    if (arg == "-h" || arg == "--help") {
      options.help_flag = true;
    } else if (arg == "-V" || arg == "--version") {
      options.version_flag = true;
    } else if (arg == "-p" || arg == "--preview") {
      options.preview_flag = true;
    } else if (arg == "-c" || arg == "--compress") {
      options.compress_flag = true;
    } else if (arg == "-d" || arg == "--decompress") {
      options.decompress_flag = true;
    } else if (arg == "-s" || arg == "--strip") {
      require_value(args, index, "--strip");
      const std::string strip_options = args[index++];
      if (strip_options.empty()) {
        throw std::runtime_error("--strip requires a non-empty value. Valid "
                                 "characters are: i, o, q.");
      }
      for (const char c : strip_options) {
        switch (c) {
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
          throw std::runtime_error("Invalid character '" + std::string(1, c) +
                                   "' in --strip. Valid are: i, o, q.");
        }
      }
    } else if (arg == "-t" || arg == "--threads") {
      require_value(args, index, "--threads");
      if (options.num_threads_was_explicit) {
        throw std::runtime_error("--threads/-t can only be specified once.");
      }
      options.num_threads = spring::parse_int_or_throw(
          args[index++], "Invalid number of threads.");
      options.num_threads_was_explicit = true;
    } else if (arg == "-m" || arg == "--memory") {
      require_value(args, index, "--memory");
      if (options.memory_cap_was_explicit) {
        throw std::runtime_error("--memory/-m can only be specified once.");
      }
      options.memory_cap_gb =
          spring::parse_double_or_throw(args[index++], "Invalid memory cap.");
      options.memory_cap_was_explicit = true;
    } else if (arg == "-r" || arg == "--compression-route") {
      require_value(args, index, "--compression-route");
      if (options.compression_route_was_explicit) {
        throw std::runtime_error(
            "--compression-route/-r can only be specified once.");
      }
      const std::string route = strip_quotes(args[index++]);
      if (route == "auto") {
        options.compression_route = spring::CompressionStorageRoute::automatic;
      } else if (route == "memory") {
        options.compression_route = spring::CompressionStorageRoute::memory;
      } else if (route == "disk") {
        options.compression_route = spring::CompressionStorageRoute::disk;
      } else {
        throw std::runtime_error(
            "Invalid --compression-route/-r value: " + route +
            ". Valid values are: auto, memory, disk.");
      }
      options.compression_route_was_explicit = true;
    } else if (arg == "-w" || arg == "--tmp-dir") {
      require_value(args, index, "--tmp-dir");
      if (!options.temp_dir.empty()) {
        throw std::runtime_error("--tmp-dir/-w can only be specified once.");
      }
      options.temp_dir = strip_quotes(args[index++]);
      if (options.temp_dir.empty()) {
        throw std::runtime_error("--tmp-dir/-w requires a non-empty path.");
      }
    } else if (arg == "-l" || arg == "--level") {
      require_value(args, index, "--level");
      if (options.compression_level_was_explicit) {
        throw std::runtime_error("--level/-l can only be specified once.");
      }
      options.compression_level = spring::parse_int_or_throw(
          args[index++], "Invalid compression level.");
      if (options.compression_level < 1 || options.compression_level > 9)
        throw std::runtime_error("Compression level must be between 1 and 9.");
      options.compression_level_was_explicit = true;
    } else if (arg == "-R1" || arg == "--R1") {
      require_value(args, index, "--R1");
      if (!options.r1_path.empty())
        throw std::runtime_error("--R1 can only be specified once.");
      options.r1_path = strip_quotes(args[index++]);
    } else if (arg == "-R2" || arg == "--R2") {
      require_value(args, index, "--R2");
      if (!options.r2_path.empty())
        throw std::runtime_error("--R2 can only be specified once.");
      options.r2_path = strip_quotes(args[index++]);
    } else if (arg == "-R3" || arg == "--R3") {
      require_value(args, index, "--R3");
      if (!options.r3_path.empty())
        throw std::runtime_error("--R3 can only be specified once.");
      options.r3_path = strip_quotes(args[index++]);
    } else if (arg == "-I1" || arg == "--I1") {
      require_value(args, index, "--I1");
      if (!options.i1_path.empty())
        throw std::runtime_error("--I1 can only be specified once.");
      options.i1_path = strip_quotes(args[index++]);
    } else if (arg == "-I2" || arg == "--I2") {
      require_value(args, index, "--I2");
      if (!options.i2_path.empty())
        throw std::runtime_error("--I2 can only be specified once.");
      options.i2_path = strip_quotes(args[index++]);
    } else if (arg == "-i" || arg == "--input") {
      require_value(args, index, "--input");
      const std::vector<std::string> values =
          collect_option_values(args, index);
      if (values.empty())
        throw std::runtime_error("--input requires at least 1 value.");
      for (const std::string &value : values) {
        options.input_paths.push_back(strip_quotes(value));
      }
    } else if (arg == "-o" || arg == "--output") {
      require_value(args, index, "--output");
      const std::vector<std::string> values =
          collect_option_values(args, index);
      if (values.empty())
        throw std::runtime_error("--output requires at least 1 value.");
      for (const std::string &value : values) {
        options.output_paths.push_back(strip_quotes(value));
      }
    } else if (arg == "-q" || arg == "--qmod") {
      // Fixed arity per mode so a following path is not swallowed:
      // lossless / ill_bin take only the mode token; binary takes thr high low.
      require_value(args, index, "--qmod");
      if (!options.quality_options.empty()) {
        throw std::runtime_error("--qmod/-q can only be specified once.");
      }
      if (spring::is_cli_option_token(args[index])) {
        throw std::runtime_error(
            "--qmod requires a mode: lossless, ill_bin, or binary.");
      }
      const std::string mode = args[index++];
      if (mode == "qvz") {
        throw std::runtime_error(
            "QVZ lossy compression is no longer supported. Use ill_bin or "
            "binary quality modes instead.");
      }
      options.quality_options = {mode};
      if (mode == "lossless" || mode == "ill_bin") {
        // No further arguments.
      } else if (mode == "binary") {
        for (const char *name : {"threshold", "high", "low"}) {
          if (index >= args.size() ||
              spring::is_cli_option_token(args[index])) {
            throw std::runtime_error(
                std::string("--qmod binary requires three integers: thr high "
                            "low (missing ") +
                name + ").");
          }
          options.quality_options.push_back(args[index++]);
        }
      } else {
        throw std::runtime_error(
            "Invalid --qmod mode: " + mode +
            ". Valid modes are: lossless, ill_bin, binary.");
      }
    } else if (arg == "-n" || arg == "--note") {
      require_value(args, index, "--note");
      options.note = strip_quotes(args[index++]);
    } else if (arg == "-y" || arg == "--assay") {
      require_value(args, index, "--assay");
      if (options.assay_was_explicit) {
        throw std::runtime_error("--assay/-y can only be specified once.");
      }
      options.assay = strip_quotes(args[index++]);
      const std::vector<std::string> valid_assays = {
          "auto",      "dna",    "rna",     "atac",
          "bisulfite", "sc-rna", "sc-atac", "sc-bisulfite"};
      if (std::ranges::find(valid_assays, options.assay) ==
          valid_assays.end()) {
        throw std::runtime_error("Invalid --assay value: " + options.assay +
                                 ". Valid choices: auto, dna, rna, atac, "
                                 "bisulfite, sc-rna, sc-atac, sc-bisulfite.");
      }
      options.assay_was_explicit = true;
    } else if (arg == "-b" || arg == "--cb-len") {
      require_value(args, index, "--cb-len");
      if (options.cb_len_was_explicit) {
        throw std::runtime_error("--cb-len/-b can only be specified once.");
      }
      const int raw = spring::parse_int_or_throw(
          strip_quotes(args[index++]),
          "Invalid --cb-len value. Expected an integer between 1 and 64.");
      if (raw < 1 || raw > 64)
        throw std::runtime_error("--cb-len must be between 1 and 64.");
      options.cb_len = static_cast<uint32_t>(raw);
      options.cb_len_was_explicit = true;
    } else if (arg == "-v" || arg == "--verbose") {
      // Optional level arg: only consume the next token when it is a known
      // level. Otherwise leave it as a positional path so
      // `spring -d -v sample.sp` still treats sample.sp as the archive.
      options.log_level = spring::log_level::info;
      if (index < args.size() && !spring::is_cli_option_token(args[index]) &&
          is_verbose_level_token(args[index])) {
        options.log_level = parse_log_level(args[index++]);
      }
    } else if (arg == "-a" || arg == "--audit") {
      options.audit_flag = true;
    } else if (arg == "-u" || arg == "--unzip") {
      options.unzip_flag = true;
    } else if (!arg.empty() && arg[0] != '-') {
      options.input_paths.push_back(strip_quotes(arg));
    } else {
      throw std::runtime_error(std::string("Unknown option: ") + arg);
    }
  }

  if (options.decompress_flag && !options.compress_flag &&
      options.output_paths.size() > 5) {
    throw std::runtime_error("Decompression accepts at most 5 output files.");
  }
}

bool has_exactly_one_mode(const command_line_options &options) {
  const int mode_count = static_cast<int>(options.compress_flag) +
                         static_cast<int>(options.decompress_flag) +
                         static_cast<int>(options.preview_flag);
  return mode_count == 1;
}

bool has_valid_thread_count(const command_line_options &options) {
  return options.num_threads > 0 && options.num_threads <= kMaxNumThreads;
}

bool has_valid_memory_cap(const command_line_options &options) {
  return std::isfinite(options.memory_cap_gb) && options.memory_cap_gb >= 0.0;
}

void reject_flag(const char *flag_name, const char *mode_name) {
  throw std::runtime_error(std::string(flag_name) + " is not valid in " +
                           mode_name + " mode.");
}

void validate_mode_specific_flags(const command_line_options &options) {
  if (options.compress_flag) {
    if (options.unzip_flag) {
      reject_flag("--unzip/-u", "compress");
    }
    return;
  }

  if (options.decompress_flag) {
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
    if (options.assay_was_explicit) {
      reject_flag("--assay/-y", "decompress");
    }
    if (options.cb_len_was_explicit) {
      reject_flag("--cb-len/-b", "decompress");
    }
    if (options.compression_route_was_explicit) {
      reject_flag("--compression-route/-r", "decompress");
    }
    if (!options.temp_dir.empty()) {
      reject_flag("--tmp-dir/-w", "decompress");
    }
    return;
  }

  // Preview mode.
  if (options.unzip_flag) {
    reject_flag("--unzip/-u", "preview");
  }
  if (options.pairing_only_flag || options.no_quality_flag ||
      options.no_ids_flag) {
    reject_flag("--strip/-s", "preview");
  }
  if (!options.quality_options.empty()) {
    reject_flag("--qmod/-q", "preview");
  }
  if (!options.note.empty()) {
    reject_flag("--note/-n", "preview");
  }
  if (options.compression_level_was_explicit) {
    reject_flag("--level/-l", "preview");
  }
  if (options.assay_was_explicit) {
    reject_flag("--assay/-y", "preview");
  }
  if (options.cb_len_was_explicit) {
    reject_flag("--cb-len/-b", "preview");
  }
  if (options.compression_route_was_explicit) {
    reject_flag("--compression-route/-r", "preview");
  }
  if (!options.temp_dir.empty()) {
    reject_flag("--tmp-dir/-w", "preview");
  }
}

void normalize_mode_specific_inputs(command_line_options &options) {
  validate_mode_specific_flags(options);

  if (options.preview_flag) {
    if (!options.r1_path.empty() || !options.r2_path.empty() ||
        !options.r3_path.empty() || !options.i1_path.empty() ||
        !options.i2_path.empty()) {
      throw std::runtime_error(
          "Preview mode does not use --R1/--R2/--R3/--I1/--I2. Use --input "
          "<archive.sp> or pass the archive path positionally.");
    }
    if (!options.output_paths.empty()) {
      throw std::runtime_error(
          "Preview mode does not produce output files. Omit --output.");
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
      (options.input_paths.size() < 1 || options.input_paths.size() > 5)) {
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

int max_threads_for_memory_cap_gb(const double memory_cap_gb) {
  if (!(memory_cap_gb > 0.0) || !std::isfinite(memory_cap_gb))
    return 0;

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
      options.num_threads <= memory_capped_threads)
    return;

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

int print_unexpected_error_and_exit(const std::string &error_message) {
  std::cout << error_message << "\n";
  return 1;
}

void run_requested_mode(const command_line_options &options) {
  if (options.preview_flag) {
    spring::preview(options.input_paths.front(), options.audit_flag);
    return;
  }

  if (options.compress_flag) {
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
        .assay = options.assay,
        // Use I1 lane for SC barcode extraction when present.
        .cb_source_path = options.i1_path,
        .cb_len = options.cb_len,
        .cb_len_was_explicit = options.cb_len_was_explicit,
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
    spring::perform_audit(options.input_paths.front());
  }
  spring::decompress(options.input_paths, options.output_paths,
                     options.num_threads, options.log_level,
                     options.unzip_flag);
}

void log_options_for_debugging(const command_line_options &options) {
  if (!spring::Logger::is_debug_enabled())
    return;

  SPRING_LOG_DEBUG("CLI mode: " + std::string(options.compress_flag ? "compress"
                                              : options.decompress_flag
                                                  ? "decompress"
                                                  : "preview"));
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

int print_interrupt_and_exit() {
  std::cerr << "Interrupted.\n";
  return 130; // conventional 128 + SIGINT
}

int handle_run_exception(const std::exception &e) {
  if (spring::interrupt_requested()) {
    return print_interrupt_and_exit();
  }
  return print_unexpected_error_and_exit(
      std::string("Program terminated unexpectedly with error: ") + e.what());
}

// Async-signal-safe: only touch an atomic flag. A second Ctrl+C restores the
// default handler and re-raises so the process can be force-killed.
void signal_handler(int signum) {
  if (spring::interrupt_requested()) {
    std::signal(signum, SIG_DFL);
    std::raise(signum);
    return;
  }
  spring::request_interrupt();
}

} // namespace

int main(int argc, char **argv) {
  if (argc <= 0 || argv == nullptr) {
    std::cerr << "Invalid argument vector.\n";
    return 1;
  }

  spring::clear_interrupt();
  std::signal(SIGINT, signal_handler);
#ifdef _WIN32
  std::signal(SIGBREAK, signal_handler);
#else
  std::signal(SIGTERM, signal_handler);
#endif

#ifdef _WIN32
  // Make stdout/stderr fully unbuffered so every write is immediately
  // committed to the file handle before any potential crash.
  setvbuf(stdout, nullptr, _IONBF, 0);
  setvbuf(stderr, nullptr, _IONBF, 0);
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;
  // Prefer UTF-8 console I/O; the embedded UTF-8 activeCodePage manifest
  // also makes narrow main() argv UTF-8 on Windows 10 1903+.
  SetConsoleCP(CP_UTF8);
  SetConsoleOutputCP(CP_UTF8);
  // Set the LLVM libomp worker-thread stack size via the Windows env API.
  // libomp reads env vars through GetEnvironmentVariableW (not the CRT's
  // getenv), so _putenv_s has no effect; SetEnvironmentVariableA must be
  // used.  64 MiB gives ample headroom when /Od enlarges stack frames.
  // Do not clobber a user/parent KMP_STACKSIZE already present in the process.
  if (GetEnvironmentVariableA("KMP_STACKSIZE", nullptr, 0) == 0 &&
      GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
    SetEnvironmentVariableA("KMP_STACKSIZE", "67108864");
  }
#endif

  command_line_options options;
  const std::string options_description = build_options_description();

  try {
    parse_command_line(argc, argv, options);
    spring::Logger::set_level(options.log_level);
  } catch (const std::exception &e) {
    std::cout << e.what() << "\n";
    std::cout << options_description << "\n";
    return 1;
  }

  if (options.help_flag) {
    std::cout << options_description << "\n";
    return 0;
  }
  if (options.version_flag) {
    std::cout << "spring2 version " << spring::VERSION << "\n";
    return 0;
  }

  if (!has_exactly_one_mode(options))
    return print_invalid_mode_and_exit(options_description);

  if (!has_valid_thread_count(options)) {
    std::cout << "Number of threads must be between 1 and " << kMaxNumThreads
              << ".\n";
    return 1;
  }

  if (!has_valid_memory_cap(options)) {
    std::cout << "Memory cap must be a finite non-negative value.\n";
    return 1;
  }

  try {
    normalize_mode_specific_inputs(options);
  } catch (const std::exception &e) {
    std::cout << e.what() << "\n";
    std::cout << options_description << "\n";
    return 1;
  }

  // Validate I/O parameters early: input files exist, output paths are valid.
  // This ensures any error during run_requested_mode is a true runtime error,
  // not a parameter issue.
  try {
    validate_io_parameters(options);
  } catch (const std::exception &e) {
    std::cout << e.what() << "\n";
    std::cout << options_description << "\n";
    return 1;
  }

  if (options.preview_flag) {
    try {
      spring::clear_interrupt();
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

  apply_memory_cap(options);
  log_options_for_debugging(options);
  try {
    spring::clear_interrupt();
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
