#include "executable.h"
#include "platform.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {
namespace fs = std::filesystem;

struct MintCase {
  const char *suffix = nullptr;
  const char *assay = nullptr;
  std::array<const char *, 5> lanes{};
  bool gzip = false;
  const char *checks = nullptr;
};

constexpr std::array<MintCase, 7> kCases{{
    {"dna_se_fastq",
     "dna",
     {"fixture_4.fastq", "", "", "", ""},
     false,
     "decompress,preview,audit,reader"},
    {"dna_pe_fastq",
     "dna",
     {"fixture_4.fastq", "fixture_8.fastq", "", "", ""},
     false,
     "decompress,preview,audit"},
    {"dna_se_fasta",
     "dna",
     {"fixture_2.fasta", "", "", "", ""},
     false,
     "decompress,preview,audit"},
    {"bisulfite_pe_fastq",
     "bisulfite",
     {"fixture_10_R1.fastq.gz", "fixture_10_R2.fastq.gz", "", "", ""},
     true,
     "decompress,preview,audit,reader"},
    {"sc_atac",
     "sc-atac",
     {"fixture_11_R1.fastq.gz", "fixture_11_R2.fastq.gz",
      "fixture_11_R3.fastq.gz", "fixture_11_I1.fastq.gz", ""},
     true,
     "decompress,preview,audit"},
    {"sc_rna",
     "sc-rna",
     {"fixture_12_R1.fastq.gz", "fixture_12_R2.fastq.gz", "",
      "fixture_12_I1.fastq.gz", "fixture_12_I2.fastq.gz"},
     true,
     "decompress,preview,audit"},
    {"sc_bisulfite_pe_fastq",
     "sc-bisulfite",
     {"fixture_13_R1.fastq.gz", "fixture_13_R2.fastq.gz", "", "", ""},
     true,
     "decompress,preview,audit"},
}};
constexpr std::array kRoles{"R1", "R2", "R3", "I1", "I2"};
constexpr std::array kLegacyRows{
    "legacy_spring_se_fastq\tlegacy_spring\tlegacy/se_fastq.spring\t"
    "legacy spring\tfixture_4.fastq\t\t\t\t\t0\tdecompress,preview,reader\t",
    "legacy_spring_se_fasta\tlegacy_spring\tlegacy/se_fasta.spring\t"
    "legacy spring\tfixture_2.fasta\t\t\t\t\t0\tdecompress,preview\t",
    "legacy_spring_pe_fastq\tlegacy_spring\tlegacy/pe_fastq.spring\t"
    "legacy spring\tfixture_10_R1.fastq.gz\tfixture_10_R2.fastq.gz\t\t\t\t1\t"
    "decompress,reader\t",
};
constexpr std::string_view kManifestHeader =
    "id\tkind\tarchive\texpected_version\tref_r1\tref_r2\tref_r3\tref_i1\t"
    "ref_i2\trefs_gzipped\tchecks\texpected_assay\n";

class ProcessCapture {
public:
  ProcessCapture() {
    for (unsigned index = 0; index < 100; ++index) {
      directory_ =
          fs::temp_directory_path() /
          ("spring-mint-" + std::to_string(spring::platform::process_id()) +
           "-" + std::to_string(index));
      const auto result =
          spring::platform::create_private_directory(directory_);
      if (result.created && !result.permission_failed) {
        return;
      }
      if (result.permission_failed ||
          (result.error && result.error != std::errc::file_exists)) {
        throw std::system_error(result.error,
                                "Cannot create capture directory");
      }
    }
    throw std::runtime_error("Cannot allocate capture directory.");
  }
  ProcessCapture(const ProcessCapture &) = delete;
  auto operator=(const ProcessCapture &) -> ProcessCapture & = delete;
  ~ProcessCapture() {
    std::error_code file_error;
    std::error_code dir_error;
    fs::remove(path(), file_error);
    fs::remove(directory_, dir_error);
    if (file_error || dir_error) {
      std::cerr << "Cannot remove mint capture files: "
                << (file_error ? file_error.message() : dir_error.message())
                << '\n';
    }
  }

  auto run(const std::vector<std::string> &command) const -> std::string {
    const auto capture = path();
    const auto result = spring::platform::run_process(command, &capture);
    std::ifstream input(capture, std::ios::binary);
    if (!input) {
      throw std::runtime_error("Cannot read subprocess output: " +
                               capture.string() + " " + result.launch_error);
    }
    const std::string output((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());
    if (input.bad()) {
      throw std::runtime_error("Cannot read subprocess output: " +
                               capture.string());
    }
    if (result.status != 0 || !result.launch_error.empty()) {
      throw std::runtime_error("Command failed: " + command.front() + " (" +
                               std::to_string(result.status) + ")\n" +
                               result.launch_error + output);
    }
    return output;
  }

private:
  [[nodiscard]] auto path() const -> fs::path { return directory_ / "output"; }
  fs::path directory_;
};

auto validate_version(const std::string &version) -> std::string {
  static const std::regex valid("^[0-9A-Za-z][0-9A-Za-z._+-]*$");
  if (!std::regex_match(version, valid) ||
      version.find("..") != std::string::npos) {
    throw std::runtime_error(
        "Invalid version directory name '" + version +
        "'; expected a semver-like token without path separators.");
  }
  return version;
}

auto wsl_path(const fs::path &path) -> std::string {
  std::string result = fs::weakly_canonical(path).generic_string();
  if (result.size() >= 2 && result[1] == ':') {
    const char drive =
        static_cast<char>(std::tolower(static_cast<unsigned char>(result[0])));
    return std::string("/mnt/") + drive + result.substr(2);
  }
  if (result.starts_with("//")) {
    return "/mnt/wsl/UNC/" + result.substr(result.find_first_not_of('/'));
  }
  return result;
}

auto command_for(const fs::path &spring, const std::vector<std::string> &args,
                 const std::optional<fs::path> &wsl)
    -> std::vector<std::string> {
  std::vector<std::string> command;
  if (wsl) {
    command = {wsl->string(), "-e", "env", "APPIMAGE_EXTRACT_AND_RUN=1",
               wsl_path(spring)};
  } else {
    command.push_back(spring.string());
  }
  command.insert(command.end(), args.begin(), args.end());
  return command;
}

auto detect_version(const fs::path &spring, const std::optional<fs::path> &wsl,
                    const ProcessCapture &capture) -> std::string {
  const auto output = capture.run(command_for(spring, {"-V"}, wsl));
  static const std::regex pattern(R"(\d+\.\d+\.\d+(?:-[0-9A-Za-z.]+)?)");
  std::smatch match;
  if (!std::regex_search(output, match, pattern)) {
    throw std::runtime_error("Could not parse version from: " + output);
  }
  return match.str();
}

auto read_rows(const fs::path &path) -> std::map<std::string, std::string> {
  std::map<std::string, std::string> rows;
  if (fs::exists(path)) {
    std::ifstream input(path);
    if (!input) {
      throw std::runtime_error("Cannot read manifest: " + path.string());
    }
    bool first = true;
    for (std::string row; std::getline(input, row);) {
      if (!row.empty() && row.back() == '\r') {
        row.pop_back();
      }
      const bool header = first && row.starts_with("id\t");
      first = false;
      if (header || row.empty() || row.front() == '#' ||
          row.find_first_not_of(" \t\r\n") == std::string::npos) {
        continue;
      }
      rows[row.substr(0, row.find('\t'))] = row;
    }
    if (input.bad()) {
      throw std::runtime_error("Cannot read manifest: " + path.string());
    }
  }
  for (const char *row : kLegacyRows) {
    const std::string text(row);
    rows[text.substr(0, text.find('\t'))] = text;
  }
  return rows;
}

void save_rows(const fs::path &path,
               const std::map<std::string, std::string> &rows) {
  std::array<std::vector<std::string>, 3> groups;
  for (const auto &[id, row] : rows) {
    static_cast<void>(id);
    const std::size_t group =
        row.find("\tlegacy_spring\t") != std::string::npos ? 0
        : row.find("\tspring2\t") != std::string::npos     ? 1
                                                           : 2;
    groups[group].push_back(row);
  }
  std::ofstream output(path, std::ios::trunc);
  if (!output) {
    throw std::runtime_error("Cannot write manifest: " + path.string());
  }
  output << kManifestHeader;
  for (auto &group : groups) {
    std::sort(group.begin(), group.end());
    for (const auto &row : group) {
      output << row << '\n';
    }
  }
  output.close();
  if (!output) {
    throw std::runtime_error("Cannot write manifest: " + path.string());
  }
}

void mint(const fs::path &root, const fs::path &spring,
          const std::optional<fs::path> &wsl, const std::string &version,
          const std::string &expected, const ProcessCapture &capture) {
  const fs::path fixtures = root / "data" / "fixtures";
  const fs::path mint_dir = root / "data" / "mint";
  const fs::path output_dir = mint_dir / version;
  fs::create_directories(output_dir);
  std::vector<std::string> new_rows;
  std::set<fs::path> produced;
  for (const auto &item : kCases) {
    const std::string relative = version + "/" + item.suffix + ".sp";
    const fs::path archive = mint_dir / fs::path(relative);
    std::vector<std::string> args{"-c"};
    for (std::size_t index = 0; index < item.lanes.size(); ++index) {
      if (*item.lanes[index] == '\0') {
        continue;
      }
      const fs::path input = fixtures / item.lanes[index];
      if (!fs::exists(input)) {
        throw std::runtime_error("Missing mint input: " + input.string());
      }
      args.push_back(std::string("--") + kRoles[index]);
      args.push_back(wsl ? wsl_path(input) : input.string());
    }
    args.insert(args.end(),
                {"-y", item.assay, "-o",
                 wsl ? wsl_path(archive) : archive.string(), "-t", "1"});
    const auto command = command_for(spring, args, wsl);
    std::cout << "mint:";
    for (const auto &argument : command) {
      std::cout << ' ' << argument;
    }
    std::cout << std::endl;
    static_cast<void>(capture.run(command));
    if (!fs::is_regular_file(archive) || fs::file_size(archive) == 0) {
      throw std::runtime_error("Mint failed to produce " + archive.string());
    }
    produced.insert(fs::canonical(archive));
    std::string id_version = version;
    std::replace_if(
        id_version.begin(), id_version.end(),
        [](char ch) { return ch == '.' || ch == '-'; }, '_');
    std::string row = "spring2_" + id_version + "_" + item.suffix +
                      "\tspring2\t" + relative + "\t" + expected;
    for (const char *lane : item.lanes) {
      row += '\t';
      row += lane;
    }
    row += item.gzip ? "\t1\t" : "\t0\t";
    row += item.checks;
    row += '\t';
    row += item.assay;
    new_rows.push_back(std::move(row));
  }
  for (const auto &entry : fs::directory_iterator(output_dir)) {
    if (entry.is_regular_file() && entry.path().extension() == ".sp" &&
        !produced.contains(fs::canonical(entry.path()))) {
      fs::remove(entry.path());
    }
  }
  const fs::path manifest = mint_dir / "manifest.tsv";
  auto rows = read_rows(manifest);
  for (auto it = rows.begin(); it != rows.end();) {
    if (it->second.find("\t" + version + "/") != std::string::npos) {
      it = rows.erase(it);
    } else {
      ++it;
    }
  }
  for (const auto &row : new_rows) {
    rows[row.substr(0, row.find('\t'))] = row;
  }
  save_rows(manifest, rows);
  std::cout << "Updated " << manifest.string() << " with " << new_rows.size()
            << " spring2 rows for " << version << '\n';
}
} // namespace

auto main(int argc, char **argv) -> int {
  try {
    fs::path spring;
    std::string version;
    std::string expected;
    bool use_wsl = false;
    for (int index = 1; index < argc; ++index) {
      const std::string arg(argv[index]);
      if (arg == "--help" || arg == "-h") {
        std::cout
            << "Usage: spring-mint-fixtures --spring2 PATH "
               "[--version VERSION] [--expected-version VERSION] [--wsl]\n";
        return 0;
      }
      if (arg == "--wsl") {
        use_wsl = true;
      } else {
        const auto equal = arg.find('=');
        const std::string option = arg.substr(0, equal);
        if (option != "--spring2" && option != "--version" &&
            option != "--expected-version") {
          throw std::runtime_error("Invalid argument: " + arg);
        }
        std::string value;
        if (equal != std::string::npos) {
          value = arg.substr(equal + 1);
        } else if (index + 1 < argc) {
          value = argv[++index];
        } else {
          throw std::runtime_error("Missing value for " + option);
        }
        if (option == "--spring2") {
          spring = value;
        } else if (option == "--version") {
          version = value;
        } else {
          expected = value;
        }
      }
    }
    if (spring.empty()) {
      throw std::runtime_error("--spring2 is required.");
    }
    spring = fs::weakly_canonical(spring);
    if (!fs::exists(spring)) {
      throw std::runtime_error("spring2 not found: " + spring.string());
    }
    std::optional<fs::path> wsl;
    if (use_wsl) {
      wsl = spring::dev::find_executable("wsl");
      if (!wsl) {
        throw std::runtime_error(
            "--wsl requires the Windows 'wsl' command on PATH");
      }
    }
    ProcessCapture capture;
    version = validate_version(
        version.empty() ? detect_version(spring, wsl, capture) : version);
    expected = validate_version(expected.empty() ? version : expected);
    mint(fs::path(SPRING_DEV_ROOT_DIR), spring, wsl, version, expected,
         capture);
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
