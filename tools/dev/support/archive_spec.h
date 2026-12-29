#ifndef SPRING_DEV_ARCHIVE_SPEC_H_
#define SPRING_DEV_ARCHIVE_SPEC_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace archive_spec {

struct Params {
  std::uint32_t format_version = 0;
  bool paired_end = false;
  bool preserve_order = false;
  bool preserve_quality = false;
  bool preserve_id = false;
  bool long_flag = false;
  bool fasta_mode = false;
  bool digests_present = false;
  bool digest_length_framed = false;
  std::int32_t compression_level = 0;
  std::string note;
  std::string assay = "auto";
  std::string compressor_version = "1.0.0-rc.1";
};

struct Result {
  std::string label;
  std::optional<Params> params;
};

auto check_archive(const std::filesystem::path &path) -> std::vector<Result>;

} // namespace archive_spec

#endif
