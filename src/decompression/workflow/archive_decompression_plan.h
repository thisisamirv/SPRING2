// Declares the archive format compatibility and decoding plan.

#ifndef SPRING_ARCHIVE_DECOMPRESSION_PLAN_H_
#define SPRING_ARCHIVE_DECOMPRESSION_PLAN_H_

#include "archive_record_reconstruction.h"
#include "params.h"
#include <cstdint>
#include <optional>
#include <string>

namespace spring {

struct archive_semantic_version {
  int major = -1;
  int minor = -1;
  int patch = -1;
  bool valid = false;
};

struct archive_decompression_plan {
  uint32_t archive_format_version = LEGACY_ARCHIVE_FORMAT_VERSION;
  std::string compressor_version;
  archive_semantic_version archive_version;
  bool is_legacy_spring = false;
  bool is_v1_0_0_rc1 = true;
};

void read_archive_compression_params(
    const decompression_archive_artifact &artifact, compression_params &cp);
void ensure_archive_decompression_plan_supported(
    const archive_decompression_plan &decompression_plan);
auto build_archive_decompression_plan(const compression_params &cp)
    -> archive_decompression_plan;
auto archive_decompression_route_name(
    const archive_decompression_plan &decompression_plan) -> std::string;
// Block ranges emit canonical records without restoring whole-stream text
// exceptions or verifying whole-stream record digests.
void execute_archive_decompression_plan(
    const decompression_archive_artifact &artifact, DecompressionSink &sink,
    const compression_params &cp,
    const archive_decompression_plan &decompression_plan,
    int decoding_thread_count = 0, bool first_block_only = false,
    std::optional<decompression_block_range> blocks = {});

} // namespace spring

#endif // SPRING_ARCHIVE_DECOMPRESSION_PLAN_H_
