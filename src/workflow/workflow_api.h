// Declares Spring's CLI-facing compression and decompression entry points and
// the shared string/range aliases used to drive those workflows.

#ifndef SPRING_SPRING_H_
#define SPRING_SPRING_H_

#include "params.h"
#include "progress.h"
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace spring {

using string_list = std::vector<std::string>;
using read_range = std::vector<uint64_t>;

// Prints the archive metadata preview as text. Throws on unreadable archives.
void preview(const std::string &archive_path);

// Archive metadata as one JSON document on `out` (schema_version 1; see
// docs/user/ARCHIVE_INSPECTION.md). Throws on unreadable or corrupt archives.
void preview_json(const std::string &archive_path, std::ostream &out);

// Overall result of report_archive_audit().
enum class ArchiveAuditStatus : uint8_t {
  verified, // every verifiable channel matched its stored digest
  skipped,  // nothing could be verified (e.g. order not preserved)
  failed,   // mismatch, missing digests, container damage, or decode error
};

// Backs `--preview --audit`: verifies container integrity and record digests
// without writing outputs and reports the result as text, or as JSON when
// `json` is true. Archive problems are reported as ArchiveAuditStatus::failed
// rather than thrown.
auto report_archive_audit(const std::string &archive_path, std::ostream &out,
                          bool json) -> ArchiveAuditStatus;

// Advanced override for adaptive memory vs disk compression routing.
// automatic keeps the default planner decision; memory/disk force a route.
enum class CompressionStorageRoute : uint8_t {
  automatic = 0,
  memory = 1,
  disk = 2,
};

// Named options for compress(). Prefer setting fields by name (or C++20
// designated initializers) so strip/audit/assay arguments cannot be swapped.
struct CompressOptions {
  string_list input_paths;
  string_list output_paths;
  int num_threads = 1;
  bool strip_order = false;
  bool strip_quality = false;
  bool strip_ids = false;
  string_list quality_options;
  int compression_level = DEFAULT_COMPRESSION_LEVEL;
  std::string note;
  log_level verbosity = log_level::info;
  bool audit = false;
  std::string r3_path;
  std::string i1_path;
  std::string i2_path;
  std::string assay = "auto";
  std::string cb_source_path;
  uint32_t cb_len = 16;
  bool cb_len_was_explicit = false;
  double memory_cap_gb = 0.0;
  CompressionStorageRoute compression_route =
      CompressionStorageRoute::automatic;
  // When non-empty, disk-path workspaces (.work-tmp / .grouped-tmp) are placed
  // under this directory instead of next to the output archive (e.g. /dev/shm).
  std::string temp_dir;
};

void compress(const CompressOptions &options);

void decompress(const string_list &input_paths, const string_list &output_paths,
                int num_thr = 1, log_level verbosity_level = log_level::info,
                bool unzip_flag = false);

void perform_audit(const std::string &archive_path);

} // namespace spring

#endif // SPRING_SPRING_H_
