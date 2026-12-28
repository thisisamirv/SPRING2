#include "decompression/workflow/archive_decompression_plan.h"
#include "archive_record_reconstruction.h"
#include "bounded_access.h"
#include "io_utils.h"
#include "legacy_assay_decode.h"
#include "params.h"

#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <exception>
#include <ios>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace spring {
namespace {

constexpr std::string_view kRc1ArchiveVersion = "1.0.0-rc.1";
constexpr std::string_view kLegacySpringVersion = "legacy spring";
constexpr int kMaxSupportedArchiveV1MinorVersion = 5;
constexpr size_t kLegacySpringCompressionParamsSize = 64;
constexpr size_t kLegacyPairedEndOffset = 0;
constexpr size_t kLegacyPreserveOrderOffset = 1;
constexpr size_t kLegacyPreserveQualityOffset = 2;
constexpr size_t kLegacyPreserveIdOffset = 3;
constexpr size_t kLegacyLongFlagOffset = 4;
constexpr size_t kLegacyIllBinFlagOffset = 6;
constexpr size_t kLegacyBinThresholdFlagOffset = 7;
constexpr size_t kLegacyBinThresholdOffset = 16;
constexpr size_t kLegacyBinHighOffset = 20;
constexpr size_t kLegacyBinLowOffset = 24;
constexpr size_t kLegacyNumReadsOffset = 28;
constexpr size_t kLegacyNumReadsCleanFirstOffset = 32;
constexpr size_t kLegacyNumReadsCleanSecondOffset = 36;
constexpr size_t kLegacyMaxReadLengthOffset = 40;
constexpr size_t kLegacyPairedIdCodeOffset = 44;
constexpr size_t kLegacyPairedIdMatchOffset = 45;
constexpr size_t kLegacyReadsPerBlockOffset = 48;
constexpr size_t kLegacyReadsPerBlockLongOffset = 52;
constexpr size_t kLegacyThreadCountOffset = 56;
constexpr int kDecimalBase = 10;

auto parse_archive_semantic_version(const std::string &version_text)
    -> archive_semantic_version {
  archive_semantic_version version;
  size_t offset = 0;

  auto const parse_component = [&](int &value) -> bool {
    if (offset >= version_text.size() ||
        !std::isdigit(static_cast<unsigned char>(version_text.at(offset)))) {
      return false;
    }

    value = 0;
    constexpr int kMaxComponent = 1000000;
    while (offset < version_text.size() &&
           std::isdigit(static_cast<unsigned char>(version_text.at(offset)))) {
      value = (value * kDecimalBase) + (version_text.at(offset) - '0');
      if (value > kMaxComponent) {
        return false;
      }
      ++offset;
    }
    return true;
  };

  if (!parse_component(version.major)) {
    return version;
  }
  if (offset >= version_text.size() || version_text.at(offset) != '.') {
    return version;
  }
  ++offset;

  if (!parse_component(version.minor)) {
    return version;
  }

  version.patch = 0;
  if (offset < version_text.size() && version_text.at(offset) == '.') {
    ++offset;
    if (!parse_component(version.patch)) {
      return version;
    }
  }

  version.valid = true;
  return version;
}

auto is_supported_archive_decompression_version(
    const archive_semantic_version &version) -> bool {
  return version.valid &&
         ((version.major == 1 && version.minor >= 0 &&
           version.minor <= kMaxSupportedArchiveV1MinorVersion) ||
          (version.major == 2 && version.minor == 0));
}

auto looks_like_legacy_spring_archive(
    const decompression_archive_artifact &artifact) -> bool {
  if (artifact.contains("read_1.0") ||
      artifact.contains("read_seq.bin.0.bsc") ||
      artifact.contains("read_seq.bin.0.tail")) {
    return true;
  }
  // When only cp.bin was selectively loaded (e.g. for --preview), detect
  // legacy archives by the fixed-size legacy cp.bin format.
  const auto it = artifact.files.find("cp.bin");
  return it != artifact.files.end() &&
         it->second.size() == kLegacySpringCompressionParamsSize;
}

auto read_legacy_bool_byte(const std::string &bytes, size_t offset,
                           const char *label) -> uint8_t {
  if (offset >= bytes.size()) {
    throw std::runtime_error(
        std::string("Legacy SPRING metadata is truncated while reading ") +
        label + ".");
  }
  return static_cast<uint8_t>(bytes.at(offset));
}

template <typename T>
auto read_legacy_trivial(const std::string &bytes, size_t offset,
                         const char *label) -> T {
  if (offset + sizeof(T) > bytes.size()) {
    throw std::runtime_error(
        std::string("Legacy SPRING metadata is truncated while reading ") +
        label + ".");
  }
  T value{};
  std::array<char, sizeof(T)> raw{};
  for (std::size_t index = 0; index < sizeof(T); ++index) {
    raw.at(index) = bytes.at(offset + index);
  }
  std::memcpy(&value, raw.data(), raw.size());
  return value;
}

auto try_read_legacy_spring_compression_params(const std::string &cp_bytes,
                                               compression_params &cp) -> bool {
  if (cp_bytes.size() != kLegacySpringCompressionParamsSize) {
    return false;
  }

  compression_params parsed{};
  parsed.encoding.paired_end =
      read_legacy_bool_byte(cp_bytes, kLegacyPairedEndOffset, "paired_end") != 0;
  parsed.encoding.preserve_order =
      read_legacy_bool_byte(cp_bytes, kLegacyPreserveOrderOffset,
                            "preserve_order") != 0;
  parsed.encoding.preserve_quality =
      read_legacy_bool_byte(cp_bytes, kLegacyPreserveQualityOffset,
                            "preserve_quality") != 0;
  parsed.encoding.preserve_id =
      read_legacy_bool_byte(cp_bytes, kLegacyPreserveIdOffset,
                            "preserve_id") != 0;
  parsed.encoding.long_flag =
      read_legacy_bool_byte(cp_bytes, kLegacyLongFlagOffset, "long_flag") != 0;
  parsed.quality.ill_bin_flag =
      read_legacy_bool_byte(cp_bytes, kLegacyIllBinFlagOffset,
                            "ill_bin_flag") != 0;
  parsed.quality.bin_thr_flag =
      read_legacy_bool_byte(cp_bytes, kLegacyBinThresholdFlagOffset,
                            "bin_thr_flag") != 0;
  // Byte 8-15 was qvz_ratio (removed); skip.
  parsed.quality.bin_thr_thr =
      read_legacy_trivial<unsigned int>(cp_bytes, kLegacyBinThresholdOffset,
                                        "bin_thr_thr");
  parsed.quality.bin_thr_high =
      read_legacy_trivial<unsigned int>(cp_bytes, kLegacyBinHighOffset,
                                        "bin_thr_high");
  parsed.quality.bin_thr_low =
      read_legacy_trivial<unsigned int>(cp_bytes, kLegacyBinLowOffset,
                                        "bin_thr_low");
  parsed.read_info.num_reads =
      read_legacy_trivial<uint32_t>(cp_bytes, kLegacyNumReadsOffset,
                                    "num_reads");
  parsed.read_info.num_reads_clean[0] =
      read_legacy_trivial<uint32_t>(cp_bytes, kLegacyNumReadsCleanFirstOffset,
                                    "num_reads_clean[0]");
  parsed.read_info.num_reads_clean[1] =
      read_legacy_trivial<uint32_t>(cp_bytes, kLegacyNumReadsCleanSecondOffset,
                                    "num_reads_clean[1]");
  parsed.read_info.max_readlen =
      read_legacy_trivial<uint32_t>(cp_bytes, kLegacyMaxReadLengthOffset,
                                    "max_readlen");
  parsed.read_info.paired_id_code = read_legacy_trivial<uint8_t>(
      cp_bytes, kLegacyPairedIdCodeOffset, "paired_id_code");
  parsed.read_info.paired_id_match =
      read_legacy_bool_byte(cp_bytes, kLegacyPairedIdMatchOffset,
                            "paired_id_match") != 0;
  parsed.encoding.num_reads_per_block =
      read_legacy_trivial<int>(cp_bytes, kLegacyReadsPerBlockOffset,
                               "num_reads_per_block");
  parsed.encoding.num_reads_per_block_long = read_legacy_trivial<int>(
      cp_bytes, kLegacyReadsPerBlockLongOffset, "num_reads_per_block_long");
  parsed.encoding.num_thr =
      read_legacy_trivial<int>(cp_bytes, kLegacyThreadCountOffset, "num_thr");

  parsed.encoding.compression_level = DEFAULT_COMPRESSION_LEVEL;
  parsed.encoding.fasta_mode = !parsed.encoding.preserve_quality;
  parsed.read_info.assay = "auto";
  parsed.read_info.assay_confidence = "N/A";
  parsed.read_info.compressor_version = std::string(kLegacySpringVersion);
  parsed.read_info.archive_format_version = LEGACY_ARCHIVE_FORMAT_VERSION;
  parsed.read_info.legacy_spring = true;

  cp = std::move(parsed);
  return true;
}

void validate_supported_archive_decompression_version(
    const compression_params &cp, const archive_semantic_version &version) {
  const bool assay_specific =
      (!cp.read_info.assay.empty() && cp.read_info.assay != "auto" &&
       cp.read_info.assay != "dna") ||
      cp.encoding.bisulfite_ternary || cp.encoding.poly_at_stripped ||
      cp.encoding.atac_adapter_stripped || cp.encoding.cb_prefix_stripped ||
      cp.encoding.index_id_suffix_reconstructed;
  const bool newer_assay =
      version.valid &&
      (version.major > 1 ||
       (version.major == 1 &&
        (version.minor > 4 || (version.minor == 4 && version.patch > 0))));
  if (assay_specific && newer_assay) {
    throw std::runtime_error(
        "Unsupported assay-specific archive (assay: " +
        (cp.read_info.assay.empty() ? std::string("unknown")
                                    : cp.read_info.assay) +
        ", SPRING2 " + cp.read_info.compressor_version + ")" +
        "; assay-specific decoding supports versions through 1.4.0.");
  }
  if (cp.read_info.legacy_spring) {
    return;
  }

  if (cp.read_info.archive_format_version == LEGACY_ARCHIVE_FORMAT_VERSION) {
    return;
  }

  if (!version.valid) {
    throw std::runtime_error(
        "Archive compressor version is missing or invalid for format version " +
        std::to_string(cp.read_info.archive_format_version) + ".");
  }

  if (is_supported_archive_decompression_version(version)) {
    return;
  }

  throw std::runtime_error("Unsupported archive compressor version: " +
                           cp.read_info.compressor_version);
}

} // namespace

void read_archive_compression_params(
    const decompression_archive_artifact &artifact, compression_params &cp) {
  const std::string &cp_bytes = artifact.require("cp.bin");

  try {
    compression_params parsed{};
    std::istringstream input(cp_bytes, std::ios::binary);
    read_compression_params(input, parsed);
    // Format v1 trailers end by peeking EOF, which sets eofbit. Treat that as
    // success; only failbit/badbit mean a truncated or corrupt parse.
    if (input.bad() || (input.fail() && !input.eof())) {
      throw std::runtime_error("Can't read compression parameters.");
    }
    cp = std::move(parsed);
    return;
  } catch (const std::exception &) {
    compression_params legacy_cp{};
    if (looks_like_legacy_spring_archive(artifact) &&
        try_read_legacy_spring_compression_params(cp_bytes, legacy_cp)) {
      cp = std::move(legacy_cp);
      return;
    }
    throw;
  }
}

void ensure_archive_decompression_plan_supported(
    const archive_decompression_plan &decompression_plan) {
  if (decompression_plan.is_legacy_spring || decompression_plan.is_v1_0_0_rc1 ||
      is_supported_archive_decompression_version(
          decompression_plan.archive_version)) {
    return;
  }

  throw std::runtime_error(
      "Unsupported archive decompression route: " +
      archive_decompression_route_name(decompression_plan));
}

auto build_archive_decompression_plan(const compression_params &cp)
    -> archive_decompression_plan {
  archive_decompression_plan plan;
  plan.archive_format_version = cp.read_info.archive_format_version;
  plan.compressor_version = cp.read_info.compressor_version;
  plan.archive_version =
      parse_archive_semantic_version(plan.compressor_version);
  plan.is_legacy_spring = cp.read_info.legacy_spring;
  plan.is_v1_0_0_rc1 =
      cp.read_info.archive_format_version == LEGACY_ARCHIVE_FORMAT_VERSION &&
      !cp.read_info.legacy_spring;
  validate_supported_archive_decompression_version(cp, plan.archive_version);
  return plan;
}

auto archive_decompression_route_name(
    const archive_decompression_plan &decompression_plan) -> std::string {
  if (decompression_plan.is_legacy_spring) {
    return std::string(kLegacySpringVersion);
  }

  if (!decompression_plan.compressor_version.empty()) {
    return decompression_plan.compressor_version;
  }

  if (decompression_plan.is_v1_0_0_rc1) {
    return std::string(kRc1ArchiveVersion);
  }

  return std::string(kRc1ArchiveVersion);
}

namespace {

void load_text_formats(const decompression_archive_artifact &artifact,
                       DecompressionSink &sink, const compression_params &cp) {
  if (!cp.encoding.has_text_format) {
    return;
  }
  for (int stream = 0; stream < (cp.encoding.paired_end ? 2 : 1); ++stream) {
    const std::string member = "format_" + std::to_string(stream + 1) + ".bsc";
    if (!artifact.contains(member)) {
      continue;
    }
    const std::string &compressed = artifact.require(member);
    const std::vector<char> bytes = bsc_decompress_bytes(
        std::vector<char>(compressed.begin(), compressed.end()));
    const auto index = static_cast<std::size_t>(stream);
    const output_text_form form{
        .use_crlf = spring::at(cp.encoding.use_crlf_by_stream, index),
        .fasta_mode = cp.encoding.fasta_mode,
        .quality_header_has_id =
            spring::at(cp.read_info.quality_header_has_id_by_stream, index),
    };
    sink.set_text_format(
        stream, form,
        text_format_restorer(std::string(bytes.begin(), bytes.end()),
                             form.use_crlf, form.quality_header_has_id));
  }
}

} // namespace

void execute_archive_decompression_plan(
    const decompression_archive_artifact &artifact, DecompressionSink &sink,
    const compression_params &cp,
    const archive_decompression_plan &decompression_plan,
    const int decoding_thread_count, const bool first_block_only) {
  ensure_archive_decompression_plan_supported(decompression_plan);
  reject_unsupported_assay_extensions(artifact, cp);
  load_text_formats(artifact, sink, cp);

  if (decompression_plan.is_legacy_spring || decompression_plan.is_v1_0_0_rc1 ||
      is_supported_archive_decompression_version(
          decompression_plan.archive_version)) {
    if (cp.encoding.long_flag) {
      decompress_long(artifact, sink, cp, decoding_thread_count,
                      first_block_only);
    } else {
      decompress_short(artifact, sink, cp, decoding_thread_count,
                       first_block_only);
    }
    return;
  }

  throw std::runtime_error(
      "Unsupported archive decompression route: " +
      archive_decompression_route_name(decompression_plan));
}

} // namespace spring
