// Implements archive preview helpers used by the spring2 --preview mode.

#include "archive_preview.h"
#include "archive_record_reconstruction.h"
#include "archive_stream_reader.h"
#include "assay_detector.h"
#include "bounded_access.h"
#include "bundle_manifest.h"
#include "common/sra_accessions.h"
#include "decompression/workflow/archive_decompression_plan.h"
#include "fs_utils.h"
#include "json_writer.h"
#include "params.h"
#include "sra_metadata.h"
#include "version.h"
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spring {

namespace {

auto preview_archive_version(const compression_params &cp) -> std::string {
  if (cp.read_info.legacy_spring) {
    return "legacy spring";
  }

  return cp.read_info.compressor_version.empty()
             ? "1.0.0-rc.1"
             : cp.read_info.compressor_version;
}

auto preview_archive_format(const compression_params &cp) -> std::string {
  return cp.read_info.legacy_spring
             ? "legacy"
             : std::to_string(cp.read_info.archive_format_version);
}

[[nodiscard]] auto archive_file_size_or_throw(const std::string &path)
    -> uint64_t {
  std::error_code file_ec;
  const uint64_t size = std::filesystem::file_size(path, file_ec);
  if (file_ec) {
    throw std::runtime_error("Failed to stat archive '" + path +
                             "': " + file_ec.message());
  }
  return size;
}

constexpr double kBytesPerMebibyte = 1024.0 * 1024.0;
constexpr unsigned kGzipFnameFlag = 0x08U;
constexpr unsigned kGzipOsUnknown = 255U;

auto bytes_to_mebibytes(std::uint64_t bytes) -> double {
  return static_cast<double>(bytes) / kBytesPerMebibyte;
}

auto mebibytes_to_whole(double mebibytes) -> std::uint64_t {
  return static_cast<std::uint64_t>(mebibytes);
}

void print_gzip_compression_info(
    const std::string &filename,
    const compression_params::GzipMetadata::Stream &stream) {
  if (!stream.was_gzipped) {
    return;
  }

  const auto to_mb = [](std::uint64_t bytes) -> double {
    return bytes_to_mebibytes(bytes);
  };

  const auto get_suggested_uncomp_name =
      [](const std::string &path) -> std::string {
    if (path_has_gzip_suffix(path)) {
      return path.substr(0, path.size() - 3);
    }
    return path;
  };

  std::cout << "--------------------------------\n";
  std::cout << filename << " Original Compression:\n";
  std::string profile = "UNKNOWN";
  if (stream.is_bgzf) {
    profile = "BGZF (Default)";
  } else if (stream.xfl == 2) {
    profile = "MAX (Slowest)";
  } else if (stream.xfl == 4) {
    profile = "FAST (Fastest)";
  } else {
    profile = "DEFAULT/OTHER";
  }

  std::cout << "  Profile:         " << profile << "\n";
  std::cout << "  Format:          "
            << (stream.is_bgzf ? "BGZF (Block Gzip)" : "Standard Gzip") << "\n";
  if (stream.is_bgzf) {
    std::cout << "  Block Size:      " << stream.bgzf_block_size << "\n";
  }
  const std::string suggested = get_suggested_uncomp_name(filename);
  std::cout << "  Uncompressed Name: "
            << (stream.name.empty() ? suggested : stream.name)
            << (stream.name.empty() ? "" : " (from header)") << "\n";
  std::cout << "  Gzip Header:     FLG=0x" << std::hex
            << static_cast<int>(stream.flg) << std::dec
            << ", MTIME=" << stream.mtime
            << ", OS=" << static_cast<int>(stream.os) << "\n";
  std::cout << "  Member Count:    " << stream.member_count << "\n";
  if (stream.compressed_size > 0) {
    const double ratio = bytes_to_mebibytes(stream.uncompressed_size) /
                         bytes_to_mebibytes(stream.compressed_size);
    std::cout << "  Original Ratio:  " << std::fixed << std::setprecision(2)
              << ratio << "x ("
              << mebibytes_to_whole(to_mb(stream.uncompressed_size)) << " / "
              << mebibytes_to_whole(to_mb(stream.compressed_size)) << " MB)\n";
  }

  std::string origin = "Unknown";
  if (stream.is_bgzf) {
    origin = "htslib/samtools/clib";
  } else if (stream.mtime == 0 && stream.os == kGzipOsUnknown) {
    origin = "Modern pipeline/programmatic";
  } else if ((static_cast<unsigned>(stream.flg) & kGzipFnameFlag) == 0U) {
    origin = "Programmatic (No filename)";
  }
  std::cout << "  Likely Origin:   " << origin << "\n";
}

auto read_single_archive_params(const std::string &archive_path)
    -> compression_params {
  auto contents = read_files_from_tar_memory(
      archive_path, {"cp.bin", std::string(kSraAccessionsMember)});

  if (!contents.contains("cp.bin")) {
    throw std::runtime_error("Could not find cp.bin in the archive.");
  }

  decompression_archive_artifact artifact;
  artifact.files = std::move(contents);
  artifact.scratch_dir.clear();

  compression_params cp{};
  try {
    read_archive_compression_params(artifact, cp);
  } catch (const std::exception &) {
    throw std::runtime_error("Could not parse cp.bin from the archive.");
  }
  if (const auto sra = artifact.files.find(std::string(kSraAccessionsMember));
      sra != artifact.files.end()) {
    cp.read_info.sra_accessions = parse_sra_accessions(sra->second);
  }
  build_archive_decompression_plan(cp);
  return cp;
}

void print_sra_accessions(const sra_accession_set &accessions) {
  if (accessions.empty()) {
    return;
  }
  std::cout << "Sequence Read Archive (SRA) Number"
            << (accessions.size() == 1 ? ": " : "s: ");
  bool first = true;
  for (const auto &accession : accessions) {
    if (!first) {
      std::cout << ", ";
    }
    std::cout << accession;
    first = false;
  }
  std::cout << "\n";
}

auto grouped_sra_accessions(const compression_params &reads,
                            const compression_params &r3,
                            const compression_params &index)
    -> sra_accession_set {
  auto accessions = reads.read_info.sra_accessions;
  accessions.insert(r3.read_info.sra_accessions.begin(),
                    r3.read_info.sra_accessions.end());
  accessions.insert(index.read_info.sra_accessions.begin(),
                    index.read_info.sra_accessions.end());
  return accessions;
}

void preview_single(const std::string &archive_path,
                    const archive_assay_result *assay) {
  const compression_params cp = read_single_archive_params(archive_path);

  std::cout << "SPRING2 Archive Metadata Preview:\n";
  std::cout << "--------------------------------\n";
  std::cout << "Archive Version:   " << preview_archive_version(cp) << "\n";
  std::cout << "Archive Format:    " << preview_archive_format(cp) << "\n";
  print_sra_accessions(cp.read_info.sra_accessions);
  if (cp.read_info.legacy_spring) {
    std::cout << "Original Inputs:   Unavailable in legacy spring archives\n";
  } else {
    std::cout << "Original Input 1:  " << cp.read_info.input_filename_1 << "\n";
    if (cp.encoding.paired_end) {
      std::cout << "Original Input 2:  " << cp.read_info.input_filename_2
                << "\n";
    }
  }
  uint64_t const archive_size = archive_file_size_or_throw(archive_path);
  if (!cp.read_info.note.empty()) {
    std::cout << "Note:              " << cp.read_info.note << "\n";
  }
  if (assay != nullptr) {
    std::cout << "Assay Type:        " << assay->type << " ("
              << (assay->recorded ? "recorded" : "detected");
    if (!assay->confidence.empty() && assay->confidence != "N/A") {
      std::cout << ", " << assay->confidence;
    }
    std::cout << ")\n";
  }
  if (cp.encoding.cb_prefix_stripped) {
    std::cout << "CB Prefix:         Extracted (" << cp.encoding.cb_prefix_len
              << " bp from R1 single-cell prefix)\n";
  }
  if (cp.encoding.index_id_suffix_reconstructed) {
    std::cout << "Index IDs:         Reconstructed trailing I1/I2 token from "
                 "index reads\n";
  }
  if (cp.encoding.atac_adapter_stripped) {
    std::cout
        << "ATAC Adapters:     Stripped terminal Tn5/Nextera read-through\n";
  }
  if (cp.encoding.barcode_sort) {
    std::cout << "Barcode Sort:      Yes (CB: R1 prefix or I1 lane, "
              << cp.encoding.cb_len << " bp) [Legacy]\n";
  }
  const uint32_t input_1_total_reads = cp.encoding.paired_end
                                           ? cp.read_info.num_reads / 2
                                           : cp.read_info.num_reads;
  const uint32_t input_2_total_reads =
      cp.encoding.paired_end ? cp.read_info.num_reads / 2 : 0;
  const uint32_t input_1_non_clean_reads =
      input_1_total_reads >= cp.read_info.num_reads_clean.at(0)
          ? input_1_total_reads - cp.read_info.num_reads_clean.at(0)
          : 0;
  const uint32_t input_2_non_clean_reads =
      input_2_total_reads >= cp.read_info.num_reads_clean.at(1)
          ? input_2_total_reads - cp.read_info.num_reads_clean.at(1)
          : 0;
  std::cout << "Mode:              "
            << (cp.encoding.paired_end ? "Paired-end" : "Single-end") << "\n";
  std::cout << "Total Read Records:" << std::setw(4) << " "
            << cp.read_info.num_reads << "\n";
  if (cp.encoding.paired_end) {
    std::cout << "Clean Reads:       Input 1: "
              << cp.read_info.num_reads_clean.at(0);
    if (input_1_non_clean_reads > 0) {
      std::cout << " (+ " << input_1_non_clean_reads << " non-clean)";
    }
    std::cout << "\n";
    std::cout << "                   Input 2: "
              << cp.read_info.num_reads_clean.at(1);
    if (input_2_non_clean_reads > 0) {
      std::cout << " (+ " << input_2_non_clean_reads << " non-clean)";
    }
    std::cout << "\n";
  }

  uint64_t total_orig_compressed_size = cp.gzip.streams.at(0).compressed_size;
  if (cp.encoding.paired_end) {
    total_orig_compressed_size += cp.gzip.streams.at(1).compressed_size;
  }
  if (total_orig_compressed_size > 0) {
    const double overall_ratio =
        bytes_to_mebibytes(total_orig_compressed_size) /
        bytes_to_mebibytes(archive_size);
    std::cout << "Compression Ratio: " << std::fixed << std::setprecision(2)
              << overall_ratio << "x ("
              << mebibytes_to_whole(
                     bytes_to_mebibytes(total_orig_compressed_size))
              << " / " << mebibytes_to_whole(bytes_to_mebibytes(archive_size))
              << " MB)\n";
  }
  std::cout << "Max Read Length:   " << cp.read_info.max_readlen << " (using "
            << (cp.encoding.long_flag ? "long" : "short") << "-read encoder)\n";
  std::cout << "Preserve Order:    "
            << (cp.encoding.preserve_order ? "Yes" : "No") << "\n";
  std::cout << "Preserve IDs:      " << (cp.encoding.preserve_id ? "Yes" : "No")
            << "\n";
  std::cout << "Preserve Quality:  "
            << (cp.encoding.preserve_quality ? "Yes" : "No") << "\n";
  if (cp.encoding.preserve_quality) {
    std::cout << "Quality Mode:      ";
    if (cp.quality.ill_bin_flag) {
      std::cout << "Illumina 8-level binning";
    } else if (cp.quality.bin_thr_flag) {
      std::cout << "Binary binning (thr: " << cp.quality.bin_thr_thr << ")";
    } else {
      std::cout << "Lossless";
    }
    std::cout << "\n";
  }
  std::cout << "Compression Level: " << cp.encoding.compression_level << "\n";
  std::cout << "Use CRLF:          " << (cp.encoding.use_crlf ? "Yes" : "No")
            << "\n";

  print_gzip_compression_info(cp.read_info.input_filename_1,
                              cp.gzip.streams.at(0));

  if (cp.encoding.paired_end) {
    print_gzip_compression_info(cp.read_info.input_filename_2,
                                cp.gzip.streams.at(1));
  }
}

void print_grouped_input_summary(const std::string &archive_path,
                                 const bundle_manifest &manifest,
                                 const compression_params &cp_reads,
                                 const compression_params &cp_r3,
                                 const compression_params &cp_index,
                                 const archive_assay_result *assay) {
  // Display unified metadata
  std::cout << "\nSPRING2 Archive Metadata Preview:\n";
  std::cout << "--------------------------------\n";
  std::cout << "Archive Version:   " << preview_archive_version(cp_reads)
            << "\n";
  std::cout << "Archive Format:    " << preview_archive_format(cp_reads)
            << "\n";
  print_sra_accessions(grouped_sra_accessions(cp_reads, cp_r3, cp_index));
  if (!cp_reads.read_info.note.empty()) {
    std::cout << "Note:              " << cp_reads.read_info.note << "\n";
  }
  std::cout << "Original Input 1:  " << manifest.r1_name << "\n";
  std::cout << "Original Input 2:  " << manifest.r2_name << "\n";
  if (manifest.has_r3) {
    std::cout << "Original Input 3:  " << manifest.r3_name << "\n";
  }
  if (manifest.has_index) {
    std::cout << "Original Input I1: " << manifest.i1_name << "\n";
  }
  if (manifest.has_index && manifest.has_i2) {
    std::cout << "Original Input I2: " << manifest.i2_name << "\n";
  }

  uint64_t const archive_size = archive_file_size_or_throw(archive_path);
  if (assay != nullptr) {
    std::cout << "Assay Type:        " << assay->type << " ("
              << (assay->recorded ? "recorded" : "detected");
    if (!assay->confidence.empty() && assay->confidence != "N/A") {
      std::cout << ", " << assay->confidence;
    }
    std::cout << ")\n";
  }
  if (cp_reads.encoding.cb_prefix_stripped) {
    std::cout << "CB Prefix:         Extracted ("
              << cp_reads.encoding.cb_prefix_len
              << " bp from R1 single-cell prefix)\n";
  }
  if (manifest.has_index && cp_index.encoding.index_id_suffix_reconstructed) {
    std::cout << "Index IDs:         Reconstructed trailing I1/I2 token "
                 "from index reads\n";
  }
  if (cp_reads.encoding.atac_adapter_stripped) {
    std::cout << "ATAC Adapters:     Stripped terminal Tn5/Nextera "
                 "read-through\n";
  }
  if (cp_reads.encoding.barcode_sort) {
    std::cout << "Barcode Sort:      Yes (CB: R1 prefix or I1 lane, "
              << cp_reads.encoding.cb_len << " bp) [Legacy]\n";
  }
  const uint32_t input_1_total_reads = cp_reads.encoding.paired_end
                                           ? cp_reads.read_info.num_reads / 2
                                           : cp_reads.read_info.num_reads;
  const uint32_t input_2_total_reads =
      cp_reads.encoding.paired_end ? cp_reads.read_info.num_reads / 2 : 0;
  const uint32_t input_1_non_clean_reads =
      input_1_total_reads >= cp_reads.read_info.num_reads_clean.at(0)
          ? input_1_total_reads - cp_reads.read_info.num_reads_clean.at(0)
          : 0;
  const uint32_t input_2_non_clean_reads =
      input_2_total_reads >= cp_reads.read_info.num_reads_clean.at(1)
          ? input_2_total_reads - cp_reads.read_info.num_reads_clean.at(1)
          : 0;
  std::cout << "Mode:              Grouped (R + I lanes), "
            << (cp_reads.encoding.paired_end ? "Paired-end" : "Single-end")
            << "\n";
  std::cout << "Total Read Records:" << std::setw(4) << " "
            << cp_reads.read_info.num_reads << "\n";
  if (cp_reads.encoding.paired_end) {
    std::cout << "Clean Reads:       Input 1: "
              << cp_reads.read_info.num_reads_clean.at(0);
    if (input_1_non_clean_reads > 0) {
      std::cout << " (+ " << input_1_non_clean_reads << " non-clean)";
    }
    std::cout << "\n";
    std::cout << "                   Input 2: "
              << cp_reads.read_info.num_reads_clean.at(1);
    if (input_2_non_clean_reads > 0) {
      std::cout << " (+ " << input_2_non_clean_reads << " non-clean)";
    }
    std::cout << "\n";
  }

  uint64_t total_orig_compressed_size =
      cp_reads.gzip.streams.at(0).compressed_size;
  if (cp_reads.encoding.paired_end) {
    total_orig_compressed_size += cp_reads.gzip.streams.at(1).compressed_size;
  }
  if (manifest.has_r3 && manifest.read3_alias_source.empty()) {
    total_orig_compressed_size += cp_r3.gzip.streams.at(0).compressed_size;
  }
  if (manifest.has_index) {
    total_orig_compressed_size += cp_index.gzip.streams.at(0).compressed_size;
    if (manifest.has_i2 && cp_index.encoding.paired_end) {
      total_orig_compressed_size += cp_index.gzip.streams.at(1).compressed_size;
    }
  }
  if (total_orig_compressed_size > 0) {
    const double overall_ratio =
        bytes_to_mebibytes(total_orig_compressed_size) /
        bytes_to_mebibytes(archive_size);
    std::cout << "Compression Ratio: " << std::fixed << std::setprecision(2)
              << overall_ratio << "x ("
              << mebibytes_to_whole(
                     bytes_to_mebibytes(total_orig_compressed_size))
              << " / " << mebibytes_to_whole(bytes_to_mebibytes(archive_size))
              << " MB)\n";
  }
}

void print_grouped_encoding_summary(const bundle_manifest &manifest,
                                    const compression_params &cp_reads,
                                    const compression_params &cp_r3,
                                    const compression_params &cp_index) {
  std::cout << "Max Read Length:   " << cp_reads.read_info.max_readlen
            << " (using " << (cp_reads.encoding.long_flag ? "long" : "short")
            << "-read encoder)\n";
  std::cout << "Preserve Order:    "
            << (cp_reads.encoding.preserve_order ? "Yes" : "No") << "\n";
  std::cout << "Preserve IDs:      "
            << (cp_reads.encoding.preserve_id ? "Yes" : "No") << "\n";
  std::cout << "Preserve Quality:  "
            << (cp_reads.encoding.preserve_quality ? "Yes" : "No") << "\n";
  if (cp_reads.encoding.preserve_quality) {
    std::cout << "Quality Mode:      ";
    if (cp_reads.quality.ill_bin_flag) {
      std::cout << "Illumina 8-level binning";
    } else if (cp_reads.quality.bin_thr_flag) {
      std::cout << "Binary binning (thr: " << cp_reads.quality.bin_thr_thr
                << ")";
    } else {
      std::cout << "Lossless";
    }
    std::cout << "\n";
  }
  std::cout << "Compression Level: " << cp_reads.encoding.compression_level
            << "\n";
  std::cout << "Use CRLF:          "
            << (cp_reads.encoding.use_crlf ? "Yes" : "No") << "\n";

  print_gzip_compression_info(manifest.r1_name, cp_reads.gzip.streams.at(0));

  if (cp_reads.encoding.paired_end) {
    print_gzip_compression_info(manifest.r2_name, cp_reads.gzip.streams.at(1));
  }

  if (manifest.has_r3) {
    if (!manifest.read3_alias_source.empty()) {
      std::cout << "--------------------------------\n";
      std::cout << manifest.r3_name << " (aliased to "
                << manifest.read3_alias_source << ", no extra payload)\n";
    } else {
      print_gzip_compression_info(manifest.r3_name, cp_r3.gzip.streams.at(0));
    }
  }

  if (manifest.has_index) {
    print_gzip_compression_info(manifest.i1_name, cp_index.gzip.streams.at(0));

    if (manifest.has_i2 && cp_index.encoding.paired_end) {
      print_gzip_compression_info(manifest.i2_name,
                                  cp_index.gzip.streams.at(1));
    }
  }
}

struct grouped_archive_params {
  compression_params reads{};
  compression_params r3{};
  compression_params index{};
};

// Loads the cp.bin metadata of every real member archive of a grouped bundle.
void read_grouped_archive_params(const std::string &archive_path,
                                 const bundle_manifest &manifest,
                                 grouped_archive_params &params) {
  // Extract only cp.bin from each member archive via nested-tar streaming.
  // read_files_from_nested_tars streams the outer archive from disk without
  // buffering any member archive in RAM; each member is opened on-the-fly
  // via a chunked byte source fed from the outer entry stream.
  std::unordered_map<std::string, std::vector<std::string>> nested_targets;
  nested_targets[manifest.read_archive_name] = {
      "cp.bin",
      std::string(kSraAccessionsMember),
  };
  if (manifest.has_r3 && manifest.read3_alias_source.empty()) {
    nested_targets[manifest.read3_archive_name] = {
        "cp.bin",
        std::string(kSraAccessionsMember),
    };
  }
  if (manifest.has_index) {
    nested_targets[manifest.index_archive_name] = {
        "cp.bin",
        std::string(kSraAccessionsMember),
    };
  }
  const auto cp_bin_map =
      read_files_from_nested_tars(archive_path, {}, nested_targets);

  auto const get_cp_bin =
      [&](const std::string &member_name) -> const std::string & {
    auto const it = cp_bin_map.find(member_name + "/cp.bin");
    if (it == cp_bin_map.end()) {
      throw std::runtime_error("Could not find cp.bin in member archive: " +
                               member_name);
    }
    return it->second;
  };

  const auto load_accessions = [&](const std::string &name,
                                   compression_params &cp) {
    const auto found =
        cp_bin_map.find(name + "/" + std::string(kSraAccessionsMember));
    if (found != cp_bin_map.end()) {
      cp.read_info.sra_accessions = parse_sra_accessions(found->second);
    }
  };

  // Parse compression params from the main reads archive cp.bin
  decompression_archive_artifact reads_artifact;
  reads_artifact.files.emplace("cp.bin",
                               get_cp_bin(manifest.read_archive_name));
  reads_artifact.scratch_dir.clear();
  try {
    read_archive_compression_params(reads_artifact, params.reads);
  } catch (const std::exception &) {
    throw std::runtime_error("Could not parse cp.bin in reads archive.");
  }
  build_archive_decompression_plan(params.reads);
  load_accessions(manifest.read_archive_name, params.reads);

  // Parse compression params from R3 archive cp.bin when the lane is real
  // (not an R1/R2 alias).
  if (manifest.has_r3 && manifest.read3_alias_source.empty()) {
    auto const r3_it = cp_bin_map.find(manifest.read3_archive_name + "/cp.bin");
    if (r3_it == cp_bin_map.end()) {
      throw std::runtime_error(
          "Grouped archive is missing cp.bin for read3 archive '" +
          manifest.read3_archive_name + "'.");
    }
    decompression_archive_artifact r3_artifact;
    r3_artifact.files.emplace("cp.bin", r3_it->second);
    r3_artifact.scratch_dir.clear();
    try {
      read_archive_compression_params(r3_artifact, params.r3);
    } catch (const std::exception &) {
      throw std::runtime_error("Could not parse cp.bin in read3 archive.");
    }
    load_accessions(manifest.read3_archive_name, params.r3);
  }

  // Parse compression params from index archive cp.bin when present.
  if (manifest.has_index) {
    auto const idx_it =
        cp_bin_map.find(manifest.index_archive_name + "/cp.bin");
    if (idx_it == cp_bin_map.end()) {
      throw std::runtime_error(
          "Grouped archive is missing cp.bin for index archive '" +
          manifest.index_archive_name + "'.");
    }
    decompression_archive_artifact index_artifact;
    index_artifact.files.emplace("cp.bin", idx_it->second);
    index_artifact.scratch_dir.clear();
    try {
      read_archive_compression_params(index_artifact, params.index);
    } catch (const std::exception &) {
      throw std::runtime_error("Could not parse cp.bin in index archive.");
    }
    load_accessions(manifest.index_archive_name, params.index);
  }
}

void preview_grouped(const std::string &archive_path,
                     const bundle_manifest &manifest,
                     const archive_assay_result *assay) {
  grouped_archive_params params;
  read_grouped_archive_params(archive_path, manifest, params);
  print_grouped_input_summary(archive_path, manifest, params.reads, params.r3,
                              params.index, assay);
  print_grouped_encoding_summary(manifest, params.reads, params.r3,
                                 params.index);
}

struct preview_lane {
  std::string_view role;
  std::string name;
  const compression_params::GzipMetadata::Stream *gzip = nullptr;
  std::string alias_of;
};

struct preview_json_context {
  std::string archive_path;
  std::uint64_t archive_size = 0;
  bool grouped = false;
  const compression_params *primary = nullptr;
  const archive_assay_result *assay = nullptr;
  const sra_metadata *metadata = nullptr;
  // Parameters of the index archive of a grouped bundle (else the primary).
  const compression_params *index = nullptr;
  bool poly_at_stripped = false;
  bool inputs_available = true;
  std::vector<preview_lane> lanes;
  std::uint64_t original_compressed_bytes = 0;
  sra_accession_set sra_accessions;
};

// Stable machine-readable tokens; the text preview keeps its human wording.
constexpr unsigned kGzipXflMax = 2U;
constexpr unsigned kGzipXflFast = 4U;

auto gzip_profile_token(const compression_params::GzipMetadata::Stream &stream)
    -> std::string_view {
  if (stream.is_bgzf) {
    return "bgzf";
  }
  if (stream.xfl == kGzipXflMax) {
    return "max";
  }
  if (stream.xfl == kGzipXflFast) {
    return "fast";
  }
  return "default_or_other";
}

auto gzip_origin_token(const compression_params::GzipMetadata::Stream &stream)
    -> std::string_view {
  if (stream.is_bgzf) {
    return "htslib_samtools";
  }
  if (stream.mtime == 0 && stream.os == kGzipOsUnknown) {
    return "modern_pipeline";
  }
  if ((static_cast<unsigned>(stream.flg) & kGzipFnameFlag) == 0U) {
    return "programmatic_no_filename";
  }
  return "unknown";
}

void write_gzip_json(json_writer &writer,
                     const compression_params::GzipMetadata::Stream &stream) {
  writer.begin_object();
  writer.field("format", stream.is_bgzf ? "bgzf" : "gzip");
  writer.field("profile", gzip_profile_token(stream));
  if (stream.is_bgzf) {
    writer.field("bgzf_block_size", stream.bgzf_block_size);
  } else {
    writer.field_null("bgzf_block_size");
  }
  if (stream.name.empty()) {
    writer.field_null("embedded_name");
  } else {
    writer.field("embedded_name", stream.name);
  }
  writer.key("header");
  writer.begin_object();
  writer.field("flags", stream.flg);
  writer.field("mtime", stream.mtime);
  writer.field("xfl", stream.xfl);
  writer.field("os", stream.os);
  writer.end_object();
  writer.field("member_count", stream.member_count);
  writer.field("compressed_bytes", stream.compressed_size);
  writer.field("uncompressed_bytes", stream.uncompressed_size);
  if (stream.compressed_size > 0) {
    writer.field("original_ratio",
                 static_cast<double>(stream.uncompressed_size) /
                     static_cast<double>(stream.compressed_size));
  } else {
    writer.field_null("original_ratio");
  }
  writer.field("likely_origin", gzip_origin_token(stream));
  writer.end_object();
}

void write_lanes_json(json_writer &writer,
                      const preview_json_context &context) {
  writer.key("inputs");
  if (!context.inputs_available) {
    writer.null_value();
    return;
  }
  writer.begin_array();
  for (const preview_lane &lane : context.lanes) {
    writer.begin_object();
    writer.field("role", lane.role);
    writer.field("name", lane.name);
    if (lane.alias_of.empty()) {
      writer.field_null("alias_of");
    } else {
      writer.field("alias_of", lane.alias_of);
    }
    writer.key("gzip");
    if (lane.gzip != nullptr && lane.gzip->was_gzipped) {
      write_gzip_json(writer, *lane.gzip);
    } else {
      writer.null_value();
    }
    writer.end_object();
  }
  writer.end_array();
}

auto quality_mode_token(const compression_params &cp) -> std::string_view {
  if (!cp.encoding.preserve_quality) {
    return "not_stored";
  }
  if (cp.quality.ill_bin_flag) {
    return "illumina_8_level";
  }
  return cp.quality.bin_thr_flag ? "binary" : "lossless";
}

auto gzip_stream_of(const compression_params &cp, const std::size_t stream)
    -> const compression_params::GzipMetadata::Stream & {
  return spring::at(cp.gzip.streams, stream);
}

auto clean_reads_of(const compression_params &cp, const std::size_t stream)
    -> uint32_t {
  return spring::at(cp.read_info.num_reads_clean, stream);
}

void write_read_counts_json(json_writer &writer, const compression_params &cp) {
  const bool paired = cp.encoding.paired_end;
  const uint32_t input_1_total =
      paired ? cp.read_info.num_reads / 2 : cp.read_info.num_reads;
  const uint32_t input_2_total = paired ? cp.read_info.num_reads / 2 : 0;
  const auto non_clean = [](uint32_t total, uint32_t clean) -> uint32_t {
    return total >= clean ? total - clean : 0;
  };
  writer.key("reads");
  writer.begin_object();
  writer.field("total_records", cp.read_info.num_reads);
  writer.field("max_read_length", cp.read_info.max_readlen);
  writer.key("clean");
  writer.begin_array();
  writer.value(clean_reads_of(cp, 0));
  if (paired) {
    writer.value(clean_reads_of(cp, 1));
  }
  writer.end_array();
  writer.key("non_clean");
  writer.begin_array();
  writer.value(non_clean(input_1_total, clean_reads_of(cp, 0)));
  if (paired) {
    writer.value(non_clean(input_2_total, clean_reads_of(cp, 1)));
  }
  writer.end_array();
  writer.end_object();
}

void write_transforms_json(json_writer &writer, const compression_params &cp,
                           const compression_params &index,
                           bool poly_at_stripped) {
  writer.key("transforms");
  writer.begin_object();
  writer.key("cb_prefix");
  writer.begin_object();
  writer.field("extracted", cp.encoding.cb_prefix_stripped);
  writer.field("length", cp.encoding.cb_prefix_len);
  writer.end_object();
  writer.field("index_id_suffix_reconstructed",
               index.encoding.index_id_suffix_reconstructed);
  writer.field("atac_adapters_stripped", cp.encoding.atac_adapter_stripped);
  writer.field("poly_at_stripped", poly_at_stripped);
  writer.field("barcode_sort_legacy", cp.encoding.barcode_sort);
  writer.end_object();
}

void write_preview_json(std::ostream &out,
                        const preview_json_context &context) {
  const compression_params &cp = *context.primary;
  const bool legacy = cp.read_info.legacy_spring;
  json_writer writer(out);
  writer.begin_object();
  writer.field("schema_version", kPreviewJsonSchemaVersion);
  writer.field("command", "preview");
  writer.key("tool");
  writer.begin_object();
  writer.field("name", "spring2");
  writer.field("version", VERSION);
  writer.end_object();
  writer.key("archive");
  writer.begin_object();
  writer.field("path", context.archive_path);
  writer.field("size_bytes", context.archive_size);
  writer.field("layout", context.grouped ? "grouped" : "standard");
  writer.end_object();

  writer.key("format");
  writer.begin_object();
  writer.field("archive_format_version", cp.read_info.archive_format_version);
  if (legacy) {
    writer.field_null("compressor_version");
  } else {
    writer.field("compressor_version", preview_archive_version(cp));
  }
  writer.field("legacy_spring", legacy);
  writer.field("digests_present", cp.read_info.digests_present);
  writer.field("digest_length_framed", cp.read_info.digest_length_framed);
  writer.end_object();

  if (cp.read_info.note.empty()) {
    writer.field_null("note");
  } else {
    writer.field("note", cp.read_info.note);
  }

  if (!context.sra_accessions.empty()) {
    writer.key("sra_accessions");
    writer.begin_array();
    for (const auto &accession : context.sra_accessions) {
      writer.value(accession);
    }
    writer.end_array();
  }

  if (context.metadata != nullptr) {
    writer.key("sra_metadata");
    writer.begin_array();
    for (const auto &record : *context.metadata) {
      writer.begin_object();
      for (std::size_t i = 0; i < kSraMetadataFields.size(); ++i) {
        writer.field(kSraMetadataFields.at(i), record.at(i));
      }
      writer.end_object();
    }
    writer.end_array();
  }

  if (context.assay != nullptr) {
    writer.key("assay");
    writer.begin_object();
    writer.field("type", context.assay->type);
    if (!context.assay->confidence.empty() &&
        context.assay->confidence != "N/A") {
      writer.field("confidence", context.assay->confidence);
    } else {
      writer.field_null("confidence");
    }
    writer.field("source", context.assay->recorded ? "recorded" : "detected");
    writer.end_object();
  }

  writer.key("mode");
  writer.begin_object();
  writer.field("paired_end", cp.encoding.paired_end);
  writer.field("grouped", context.grouped);
  writer.field("fasta", cp.encoding.fasta_mode);
  writer.field("encoder", cp.encoding.long_flag ? "long" : "short");
  writer.end_object();

  write_read_counts_json(writer, cp);

  writer.key("preserve");
  writer.begin_object();
  writer.field("order", cp.encoding.preserve_order);
  writer.field("ids", cp.encoding.preserve_id);
  writer.field("quality", cp.encoding.preserve_quality);
  writer.end_object();

  writer.key("quality");
  writer.begin_object();
  writer.field("mode", quality_mode_token(cp));
  if (cp.encoding.preserve_quality && cp.quality.bin_thr_flag &&
      !cp.quality.ill_bin_flag) {
    writer.key("binary");
    writer.begin_object();
    writer.field("threshold", cp.quality.bin_thr_thr);
    writer.field("high", cp.quality.bin_thr_high);
    writer.field("low", cp.quality.bin_thr_low);
    writer.end_object();
  } else {
    writer.field_null("binary");
  }
  writer.end_object();

  writer.field("compression_level", cp.encoding.compression_level);
  writer.key("line_endings");
  writer.begin_object();
  writer.field("crlf", cp.encoding.use_crlf);
  writer.end_object();

  write_transforms_json(writer, cp, *context.index, context.poly_at_stripped);
  write_lanes_json(writer, context);

  writer.key("compression");
  writer.begin_object();
  writer.field("archive_bytes", context.archive_size);
  if (context.original_compressed_bytes > 0 && context.archive_size > 0) {
    writer.field("original_compressed_bytes",
                 context.original_compressed_bytes);
    writer.field("ratio",
                 static_cast<double>(context.original_compressed_bytes) /
                     static_cast<double>(context.archive_size));
  } else {
    writer.field_null("original_compressed_bytes");
    writer.field_null("ratio");
  }
  writer.end_object();

  writer.end_object();
  writer.finish();
}

void build_single_context(const std::string &archive_path,
                          const compression_params &cp,
                          preview_json_context &context) {
  context.archive_path = archive_path;
  context.archive_size = archive_file_size_or_throw(archive_path);
  context.primary = &cp;
  context.sra_accessions = cp.read_info.sra_accessions;
  context.index = &cp;
  context.poly_at_stripped = cp.encoding.poly_at_stripped;
  context.inputs_available = !cp.read_info.legacy_spring;
  context.lanes.push_back({
      .role = "R1",
      .name = cp.read_info.input_filename_1,
      .gzip = &gzip_stream_of(cp, 0),
      .alias_of = {},
  });
  context.original_compressed_bytes = gzip_stream_of(cp, 0).compressed_size;
  if (cp.encoding.paired_end) {
    context.lanes.push_back({
        .role = "R2",
        .name = cp.read_info.input_filename_2,
        .gzip = &gzip_stream_of(cp, 1),
        .alias_of = {},
    });
    context.original_compressed_bytes += gzip_stream_of(cp, 1).compressed_size;
  }
}

void build_grouped_context(const std::string &archive_path,
                           const bundle_manifest &manifest,
                           const grouped_archive_params &params,
                           preview_json_context &context) {
  const compression_params &reads = params.reads;
  context.archive_path = archive_path;
  context.archive_size = archive_file_size_or_throw(archive_path);
  context.grouped = true;
  context.primary = &reads;
  context.sra_accessions =
      grouped_sra_accessions(reads, params.r3, params.index);
  context.index = manifest.has_index ? &params.index : &reads;
  context.poly_at_stripped =
      reads.encoding.poly_at_stripped ||
      (manifest.has_r3 && manifest.read3_alias_source.empty() &&
       params.r3.encoding.poly_at_stripped) ||
      (manifest.has_index && params.index.encoding.poly_at_stripped);
  context.lanes.push_back({
      .role = "R1",
      .name = manifest.r1_name,
      .gzip = &gzip_stream_of(reads, 0),
      .alias_of = {},
  });
  context.lanes.push_back({
      .role = "R2",
      .name = manifest.r2_name,
      .gzip = &gzip_stream_of(reads, 1),
      .alias_of = {},
  });
  context.original_compressed_bytes = gzip_stream_of(reads, 0).compressed_size;
  if (reads.encoding.paired_end) {
    context.original_compressed_bytes +=
        gzip_stream_of(reads, 1).compressed_size;
  }
  if (manifest.has_r3) {
    const bool aliased = !manifest.read3_alias_source.empty();
    context.lanes.push_back({
        .role = "R3",
        .name = manifest.r3_name,
        .gzip = aliased ? nullptr : &gzip_stream_of(params.r3, 0),
        .alias_of = manifest.read3_alias_source,
    });
    if (!aliased) {
      context.original_compressed_bytes +=
          gzip_stream_of(params.r3, 0).compressed_size;
    }
  }
  if (manifest.has_index) {
    context.lanes.push_back({
        .role = "I1",
        .name = manifest.i1_name,
        .gzip = &gzip_stream_of(params.index, 0),
        .alias_of = {},
    });
    context.original_compressed_bytes +=
        gzip_stream_of(params.index, 0).compressed_size;
    if (manifest.has_i2) {
      const bool index_paired = params.index.encoding.paired_end;
      context.lanes.push_back({
          .role = "I2",
          .name = manifest.i2_name,
          .gzip = index_paired ? &gzip_stream_of(params.index, 1) : nullptr,
          .alias_of = {},
      });
      if (index_paired) {
        context.original_compressed_bytes +=
            gzip_stream_of(params.index, 1).compressed_size;
      }
    }
  }
}

} // namespace

auto read_preview_sra_accessions(const std::string &archive_path)
    -> sra_accession_set {
  const auto contents =
      read_files_from_tar_memory(archive_path, {kBundleManifestName});
  if (!contents.contains(kBundleManifestName)) {
    return read_single_archive_params(archive_path).read_info.sra_accessions;
  }
  const auto manifest =
      read_bundle_manifest_from_string(contents.at(kBundleManifestName));
  grouped_archive_params params;
  read_grouped_archive_params(archive_path, manifest, params);
  return grouped_sra_accessions(params.reads, params.r3, params.index);
}

auto inspect_archive_assay(const std::string &archive_path, int num_threads)
    -> archive_assay_result {
  const auto contents =
      read_files_from_tar_memory(archive_path, {kBundleManifestName});
  const bool grouped = contents.contains(kBundleManifestName);
  bundle_manifest manifest{};
  compression_params cp{};
  if (grouped) {
    manifest =
        read_bundle_manifest_from_string(contents.at(kBundleManifestName));
    grouped_archive_params params;
    read_grouped_archive_params(archive_path, manifest, params);
    cp = std::move(params.reads);
  } else {
    cp = read_single_archive_params(archive_path);
  }
  const auto version = build_archive_decompression_plan(cp).archive_version;
  const bool historical =
      version.valid &&
      (version.major < 1 ||
       (version.major == 1 &&
        (version.minor < 4 || (version.minor == 4 && version.patch == 0))));
  if (!cp.read_info.legacy_spring && historical &&
      !cp.read_info.assay.empty() && cp.read_info.assay != "auto") {
    return {
        .type = cp.read_info.assay,
        .confidence = cp.read_info.assay_confidence,
        .recorded = true,
    };
  }

  SpringReader reads(archive_path, SpringReaderLane::Reads, num_threads,
                     SpringReaderScope::FirstBlock);
  std::unique_ptr<SpringReader> read3;
  if (grouped && manifest.has_r3) {
    read3 = std::make_unique<SpringReader>(archive_path,
                                           SpringReaderLane::Read3, num_threads,
                                           SpringReaderScope::FirstBlock);
  }
  AssayDetector detector;
  const auto detected = detector.detect_sample(
      reads, read3.get(), grouped && (manifest.has_r3 || manifest.has_index));
  return {
      .type = detected.assay,
      .confidence = detected.confidence,
      .recorded = false,
  };
}

void preview_json(const std::string &archive_path, std::ostream &out,
                  const archive_assay_result *assay,
                  const sra_metadata *metadata) {
  const auto contents =
      read_files_from_tar_memory(archive_path, {kBundleManifestName});

  // Render into a buffer so a failure can never leave a partial document.
  std::ostringstream buffer;
  if (contents.contains(kBundleManifestName)) {
    const bundle_manifest manifest =
        read_bundle_manifest_from_string(contents.at(kBundleManifestName));
    grouped_archive_params params;
    read_grouped_archive_params(archive_path, manifest, params);
    preview_json_context context;
    build_grouped_context(archive_path, manifest, params, context);
    context.assay = assay;
    context.metadata = metadata;
    write_preview_json(buffer, context);
  } else {
    const compression_params cp = read_single_archive_params(archive_path);
    preview_json_context context;
    build_single_context(archive_path, cp, context);
    context.assay = assay;
    context.metadata = metadata;
    write_preview_json(buffer, context);
  }
  out << buffer.str();
  out.flush();
}

void preview(const std::string &archive_path, const archive_assay_result *assay,
             const sra_metadata *metadata) {
  const auto contents =
      read_files_from_tar_memory(archive_path, {kBundleManifestName});

  if (contents.contains(kBundleManifestName)) {
    preview_grouped(
        archive_path,
        read_bundle_manifest_from_string(contents.at(kBundleManifestName)),
        assay);
  } else {
    preview_single(archive_path, assay);
  }

  if (metadata != nullptr) {
    for (const auto &record : *metadata) {
      std::cout << "--------------------------------\n";
      for (std::size_t i = 0; i < kSraMetadataLabels.size(); ++i) {
        constexpr std::size_t kValueColumn = 22;
        const auto label = kSraMetadataLabels.at(i);
        std::cout << label << ':';
        if (!record.at(i).empty()) {
          std::cout << std::string(kValueColumn - label.size() - 1, ' ')
                    << record.at(i);
        }
        std::cout << "\n";
      }
    }
  }
}

} // namespace spring
