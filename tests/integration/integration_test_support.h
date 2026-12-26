#ifndef SPRING2_TESTS_INTEGRATION_INTEGRATION_TEST_SUPPORT_H
#define SPRING2_TESTS_INTEGRATION_INTEGRATION_TEST_SUPPORT_H

#include "../support/doctest.h"
#include <filesystem>
#include <fstream>
#include <iosfwd>
#include <string>
#include <unordered_map>
#include <vector>

namespace spring {
struct tar_archive_source;
}

namespace integration_test_support {

inline constexpr int default_read_length = 80;
inline constexpr int kIntegrityRecords = 100;

auto data_root() -> std::string;
auto asset_path(const std::string &relative) -> std::string;
auto sample_asset_path(const std::string &name) -> std::string;

struct ScopedDirectoryCleanup {
  explicit ScopedDirectoryCleanup(std::filesystem::path cleanup_path);
  ~ScopedDirectoryCleanup() noexcept;

  ScopedDirectoryCleanup(const ScopedDirectoryCleanup &) = delete;
  auto operator=(const ScopedDirectoryCleanup &)
      -> ScopedDirectoryCleanup & = delete;
  ScopedDirectoryCleanup(ScopedDirectoryCleanup &&) = delete;
  auto operator=(ScopedDirectoryCleanup &&)
      -> ScopedDirectoryCleanup & = delete;

  std::filesystem::path path;
};

class ScopedCoutCapture {
public:
  explicit ScopedCoutCapture(std::ostream &output);
  ~ScopedCoutCapture() noexcept;
  ScopedCoutCapture(const ScopedCoutCapture &) = delete;
  auto operator=(const ScopedCoutCapture &) -> ScopedCoutCapture & = delete;
  ScopedCoutCapture(ScopedCoutCapture &&) = delete;
  auto operator=(ScopedCoutCapture &&) -> ScopedCoutCapture & = delete;

private:
  std::streambuf *previous_;
};

void corrupt_sequence_digest(
    std::unordered_map<std::string, std::string> &members);
auto memory_tar_sources(
    const std::unordered_map<std::string, std::string> &members)
    -> std::vector<spring::tar_archive_source>;

auto read_file_binary(const std::string &path) -> std::string;
auto read_gzip_file_binary(const std::string &path) -> std::string;

void write_fastq_record(std::ofstream &output, const std::string &id,
                        const std::string &sequence, const std::string &quality,
                        bool quality_header_has_id, bool use_crlf);
void create_custom_fastq(const std::string &path, int num_records,
                         bool quality_header_has_id, bool use_crlf,
                         int read_len = default_read_length);
struct LateLongFastq {
  std::string path;
  int short_records{};
  int total_records{};
  int short_len{};
  int long_len{};
};
void create_late_long_fastq(const LateLongFastq &options);

struct DelayedCrlfFastq {
  std::string path;
  int total_records{};
  int lf_records{};
  int read_len = default_read_length;
};
void create_delayed_crlf_fastq(const DelayedCrlfFastq &options);

struct PairedFastqs {
  std::string r1_path;
  std::string r2_path;
  int num_records{};
  bool r1_quality_header_has_id{};
  bool r2_quality_header_has_id{};
  bool r1_use_crlf{};
  bool r2_use_crlf{};
};
void create_custom_paired_fastqs(const PairedFastqs &options);

struct GzipCopy {
  std::string input_path;
  std::string output_path;
  int level{};
};
void create_gzip_copy(const GzipCopy &options);
void create_dummy_fastq(const std::string &path, int num_records);
void create_atac_like_fastq(const std::string &path, int num_records);
void create_sparse_atac_like_fastq(const std::string &path, int num_records);
struct GroupedRnaFastqs {
  std::string r1_path;
  std::string r2_path;
  std::string i1_path;
  std::string i2_path;
  int num_records{};
};
void create_grouped_sc_rna_like_fastqs(const GroupedRnaFastqs &options);

struct ManifestLookup {
  std::string manifest_path;
  std::string key;
};
auto read_manifest_value(const ManifestLookup &lookup) -> std::string;

struct TarEntry {
  std::string archive_path;
  std::string entry_path;
  std::string contents;
};
void create_tar_with_entry(const TarEntry &entry);

struct FileReplacement {
  std::string path;
  std::string from;
  std::string to;
};
void replace_exact_in_file(const FileReplacement &replacement);

struct ScopedCurrentPath {
  explicit ScopedCurrentPath(const std::string &path);
  ~ScopedCurrentPath() noexcept;

  ScopedCurrentPath(const ScopedCurrentPath &) = delete;
  auto operator=(const ScopedCurrentPath &) -> ScopedCurrentPath & = delete;
  ScopedCurrentPath(ScopedCurrentPath &&) = delete;
  auto operator=(ScopedCurrentPath &&) -> ScopedCurrentPath & = delete;

private:
  std::filesystem::path original;
};

// Quote one argument for the platform shell used by std::system.
auto shell_quote(const std::string &value) -> std::string;
// Quoted SPRING2_EXECUTABLE path suitable for std::system command lines.
auto spring_exe() -> std::string;
// Shorthand for shell_quote — use for every filesystem path in a shell command.
inline auto q(const std::string &value) -> std::string {
  return shell_quote(value);
}

// Build: <quoted spring2> <quoted args...>
auto spring_command(const std::vector<std::string> &args) -> std::string;

// Normalized process exit code (0 == success on Windows and POSIX).
auto system_status(const std::string &cmd) -> int;

// Temporarily set or clear an environment variable; restores prior value on
// destruction (including when the variable was previously unset).
struct EnvVar {
  const char *name;
  const char *value;
};

struct ScopedEnvVar {
  explicit ScopedEnvVar(const EnvVar &env);
  ~ScopedEnvVar() noexcept;

  ScopedEnvVar(const ScopedEnvVar &) = delete;
  auto operator=(const ScopedEnvVar &) -> ScopedEnvVar & = delete;
  ScopedEnvVar(ScopedEnvVar &&) = delete;
  auto operator=(ScopedEnvVar &&) -> ScopedEnvVar & = delete;

private:
  const char *name;
  bool had_prior;
  std::string prior;
};

// Run a spring2 subprocess, suppressing its stdout/stderr unless the command
// fails.  On failure the captured output is printed via INFO() and the test
// is aborted with REQUIRE.  Do NOT use this for commands that already redirect
// their own output (> file 2>&1) or for non-spring2 system commands (e.g. tar).
void run_spring(const std::string &cmd);

// Compare binary content without dumping file bytes to the test log on
// failure.  Use this instead of CHECK(a == b) when a and b are large strings
// (e.g. file contents), so doctest's expression decomposer does not print
// megabytes of data when the assertion fails.
inline void check_bytes_equal(const std::string &actual,
                              const std::string &expected,
                              const char *description = "") {
  const bool match = (actual == expected);
  CHECK_MESSAGE(match, "Content mismatch ["
                           << description << "]: actual=" << actual.size()
                           << " bytes, expected=" << expected.size()
                           << " bytes");
}

} // namespace integration_test_support

#endif
