// DNA/archive I/O / pipeline TUs Implements compression-parameter serialization
// and archive metadata helpers used to persist runtime settings.

#include "params.h"
#include "core_utils.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace spring {

namespace {

// Metadata strings (paths, notes, assay labels, versions) should be small.
// Cap before allocating so a corrupt length cannot OOM the process.
constexpr uint32_t kMaxMetadataStringBytes = 16U * 1024U * 1024U;

auto remaining_stream_bytes(std::istream &input) -> std::optional<uint64_t> {
  const std::istream::pos_type current = input.tellg();
  if (current == std::istream::pos_type(-1)) {
    return std::nullopt;
  }

  input.seekg(0, std::ios::end);
  const std::istream::pos_type end = input.tellg();
  input.seekg(current);
  if (!input || end == std::istream::pos_type(-1) || end < current) {
    input.clear();
    input.seekg(current);
    return std::nullopt;
  }
  return static_cast<uint64_t>(end - current);
}

} // namespace

void write_bool(std::ostream &out, bool value) {
  uint8_t byte = value ? 1 : 0;
  out.write(byte_ptr(&byte), sizeof(uint8_t));
}

auto read_bool(std::istream &input) -> bool {
  uint8_t byte = 0;
  input.read(byte_ptr(&byte), sizeof(uint8_t));
  if (!input) {
    throw std::runtime_error("Corrupt archive: truncated boolean in metadata.");
  }
  return byte != 0;
}

void write_string(std::ostream &out, const std::string &value) {
  auto len = static_cast<uint32_t>(value.length());
  out.write(byte_ptr(&len), sizeof(uint32_t));
  if (len > 0) {
    out.write(value.data(), len);
  }
}

auto read_string(std::istream &input) -> std::string {
  uint32_t len = 0;
  input.read(byte_ptr(&len), sizeof(uint32_t));
  if (!input) {
    throw std::runtime_error(
        "Corrupt archive: truncated string length in metadata.");
  }
  if (len == 0) {
    return {};
  }
  if (len > kMaxMetadataStringBytes) {
    throw std::runtime_error(
        "Corrupt archive: metadata string length is too large (" +
        std::to_string(len) + " bytes).");
  }

  if (const std::optional<uint64_t> remaining = remaining_stream_bytes(input)) {
    if (static_cast<uint64_t>(len) > *remaining) {
      throw std::runtime_error(
          "Corrupt archive: string length exceeds remaining metadata (" +
          std::to_string(len) + " > " + std::to_string(*remaining) + ").");
    }
  }

  std::string payload(len, '\0');
  input.read(payload.data(), static_cast<std::streamsize>(len));
  if (!input || input.gcount() != static_cast<std::streamsize>(len)) {
    throw std::runtime_error(
        "Corrupt archive: truncated string payload in metadata.");
  }
  return payload;
}

namespace {

constexpr std::string_view kRc1ArchiveVersion = "1.0.0-rc.1";

void apply_legacy_stream_metadata(compression_params &cp) {
  cp.encoding.use_crlf_by_stream.at(0) = cp.encoding.use_crlf;
  cp.encoding.use_crlf_by_stream.at(1) =
      cp.encoding.paired_end ? cp.encoding.use_crlf : false;
  cp.read_info.quality_header_has_id_by_stream.at(0) =
      cp.read_info.quality_header_has_id;
  cp.read_info.quality_header_has_id_by_stream.at(1) =
      cp.encoding.paired_end ? cp.read_info.quality_header_has_id : false;
}

void initialize_optional_archive_metadata_defaults(compression_params &cp) {
  cp.read_info.sra_accessions.clear();
  cp.read_info.assay = "auto";
  cp.read_info.assay_confidence = "N/A";
  cp.read_info.compressor_version = kRc1ArchiveVersion;
  cp.encoding.barcode_sort = false;
  cp.encoding.cb_len = DEFAULT_CELL_BARCODE_LENGTH;
  cp.encoding.bisulfite_ternary = false;
  cp.encoding.depleted_base_by_stream.at(0) = 'N';
  cp.encoding.depleted_base_by_stream.at(1) = 'N';
  cp.encoding.bisulfite_ternary_escape_base = 'C';
  cp.encoding.poly_at_stripped = false;
  cp.encoding.cb_prefix_stripped = false;
  cp.encoding.cb_prefix_len = 0;
  cp.read_info.quality_header_has_id = false;
  cp.encoding.atac_adapter_stripped = false;
  cp.encoding.index_id_suffix_reconstructed = false;
  // Absent from older archives: they used unframed raw concatenation.
  cp.read_info.digest_length_framed = false;
}

void write_archive_metadata_header(std::ostream &out, uint32_t version) {
  out.write(byte_ptr(&ARCHIVE_METADATA_MAGIC), sizeof(uint32_t));
  out.write(byte_ptr(&version), sizeof(uint32_t));
}

auto read_archive_metadata_header(std::istream &input) -> uint32_t {
  const std::istream::pos_type start_pos = input.tellg();
  uint32_t magic = 0;
  input.read(byte_ptr(&magic), sizeof(uint32_t));
  if (!input.good()) {
    input.clear();
    if (start_pos != std::istream::pos_type(-1)) {
      input.seekg(start_pos);
    }
    return LEGACY_ARCHIVE_FORMAT_VERSION;
  }

  if (magic != ARCHIVE_METADATA_MAGIC) {
    input.clear();
    if (start_pos != std::istream::pos_type(-1)) {
      input.seekg(start_pos);
    }
    return LEGACY_ARCHIVE_FORMAT_VERSION;
  }

  uint32_t version = LEGACY_ARCHIVE_FORMAT_VERSION;
  input.read(byte_ptr(&version), sizeof(uint32_t));
  if (!input.good()) {
    throw std::runtime_error("Archive metadata header is truncated.");
  }

  return version;
}

constexpr size_t kDigestBlockBytes = 6 * sizeof(uint32_t);
constexpr std::streamsize kFileLengthTableBytes = static_cast<std::streamsize>(
    compression_params::ReadMetadata::kFileLenThrSize * sizeof(uint64_t));
constexpr uint32_t kMaxMetadataExtensionBytes = 16U * 1024U * 1024U;

void write_compression_params_core(std::ostream &out,
                                   const compression_params &cp) {
  write_bool(out, cp.encoding.paired_end);
  write_bool(out, cp.encoding.preserve_order);
  write_bool(out, cp.encoding.preserve_quality);
  write_bool(out, cp.encoding.preserve_id);
  write_bool(out, cp.encoding.long_flag);
  // Reserved (was qvz_flag): always written as false to maintain binary format
  // stability. Archives created before QVZ removal stored qvz_flag here.
  write_bool(out, false);
  write_bool(out, cp.quality.ill_bin_flag);
  write_bool(out, cp.quality.bin_thr_flag);
  // Reserved (was qvz_ratio): always written as 0.0 to maintain binary format
  // stability. Archives created before QVZ removal stored qvz_ratio here.
  const double reserved_qvz_ratio = 0.0;
  out.write(byte_ptr(&reserved_qvz_ratio), sizeof(double));
  out.write(byte_ptr(&cp.quality.bin_thr_thr), sizeof(unsigned int));
  out.write(byte_ptr(&cp.quality.bin_thr_high), sizeof(unsigned int));
  out.write(byte_ptr(&cp.quality.bin_thr_low), sizeof(unsigned int));
  out.write(byte_ptr(&cp.read_info.num_reads), sizeof(uint32_t));
  out.write(byte_ptr(cp.read_info.num_reads_clean.data()), sizeof(uint32_t));
  out.write(byte_ptr(&cp.read_info.num_reads_clean.at(1)), sizeof(uint32_t));
  out.write(byte_ptr(&cp.read_info.max_readlen), sizeof(uint32_t));
  out.write(byte_ptr(&cp.read_info.paired_id_code), sizeof(uint8_t));
  write_bool(out, cp.read_info.paired_id_match);
  out.write(byte_ptr(&cp.encoding.num_reads_per_block), sizeof(int));
  out.write(byte_ptr(&cp.encoding.num_reads_per_block_long), sizeof(int));
  out.write(byte_ptr(&cp.encoding.num_thr), sizeof(int));
  out.write(byte_ptr(&cp.encoding.compression_level), sizeof(int));
  out.write(byte_ptr(cp.read_info.file_len_seq_thr.data()),
            kFileLengthTableBytes);
  out.write(byte_ptr(cp.read_info.file_len_id_thr.data()),
            kFileLengthTableBytes);
  write_bool(out, cp.encoding.use_crlf);
  write_string(out, cp.read_info.input_filename_1);
  write_string(out, cp.read_info.input_filename_2);
  write_string(out, cp.read_info.note);
  write_bool(out, cp.encoding.fasta_mode);

  for (const auto &stream : cp.gzip.streams) {
    write_bool(out, stream.was_gzipped);
  }
  for (const auto &stream : cp.gzip.streams) {
    out.write(byte_ptr(&stream.flg), sizeof(uint8_t));
  }
  for (const auto &stream : cp.gzip.streams) {
    out.write(byte_ptr(&stream.mtime), sizeof(uint32_t));
  }
  for (const auto &stream : cp.gzip.streams) {
    out.write(byte_ptr(&stream.xfl), sizeof(uint8_t));
  }
  for (const auto &stream : cp.gzip.streams) {
    out.write(byte_ptr(&stream.os), sizeof(uint8_t));
  }
  for (const auto &stream : cp.gzip.streams) {
    write_string(out, stream.name);
  }
  for (const auto &stream : cp.gzip.streams) {
    write_bool(out, stream.is_bgzf);
  }
  for (const auto &stream : cp.gzip.streams) {
    out.write(byte_ptr(&stream.bgzf_block_size), sizeof(uint16_t));
  }
  for (const auto &stream : cp.gzip.streams) {
    out.write(byte_ptr(&stream.uncompressed_size), sizeof(uint64_t));
  }
  for (const auto &stream : cp.gzip.streams) {
    out.write(byte_ptr(&stream.compressed_size), sizeof(uint64_t));
  }
  for (const auto &stream : cp.gzip.streams) {
    out.write(byte_ptr(&stream.member_count), sizeof(uint32_t));
  }
}

void write_digest_block(std::ostream &out, const compression_params &cp) {
  out.write(byte_ptr(cp.read_info.sequence_crc.data()), sizeof(uint32_t));
  out.write(byte_ptr(cp.read_info.quality_crc.data()), sizeof(uint32_t));
  out.write(byte_ptr(cp.read_info.id_crc.data()), sizeof(uint32_t));
  out.write(byte_ptr(&cp.read_info.sequence_crc.at(1)), sizeof(uint32_t));
  out.write(byte_ptr(&cp.read_info.quality_crc.at(1)), sizeof(uint32_t));
  out.write(byte_ptr(&cp.read_info.id_crc.at(1)), sizeof(uint32_t));
}

void write_extension_fields_after_digests(std::ostream &out,
                                          const compression_params &cp) {
  write_string(out, cp.read_info.assay);
  write_string(out, cp.read_info.assay_confidence);
  write_string(out, cp.read_info.compressor_version);
  write_bool(out, cp.encoding.barcode_sort);
  out.write(byte_ptr(&cp.encoding.cb_len), sizeof(uint32_t));
  write_bool(out, cp.encoding.bisulfite_ternary);
  out.write(byte_ptr(cp.encoding.depleted_base_by_stream.data()), sizeof(char));
  write_bool(out, cp.encoding.poly_at_stripped);
  write_bool(out, cp.encoding.cb_prefix_stripped);
  out.write(byte_ptr(&cp.encoding.cb_prefix_len), sizeof(uint32_t));
  write_bool(out, cp.read_info.quality_header_has_id);
  write_bool(out, cp.encoding.atac_adapter_stripped);
  write_bool(out, cp.encoding.index_id_suffix_reconstructed);
  for (const bool flag : cp.encoding.use_crlf_by_stream) {
    write_bool(out, flag);
  }
  for (const bool flag : cp.read_info.quality_header_has_id_by_stream) {
    write_bool(out, flag);
  }
  write_bool(out, cp.read_info.digest_length_framed);
  // Appended after the v2 fixed fields so older readers that stop at
  // digest_length_framed still parse; mate defaults to stream 0 when absent.
  out.write(byte_ptr(&cp.encoding.depleted_base_by_stream.at(1)), sizeof(char));
  // Ternary pack alphabet escape base; absent in older archives => 'C'.
  out.write(byte_ptr(&cp.encoding.bisulfite_ternary_escape_base), sizeof(char));
}

// Format v2+ trailer: explicit digests_present, then optional digests, then the
// remaining metadata fields as a fixed layout.
void write_extension_trailer_v2(std::ostream &out,
                                const compression_params &cp) {
  // Current writers always store the digest block (channel zeros are valid).
  write_bool(out, true);
  write_digest_block(out, cp);
  write_extension_fields_after_digests(out, cp);
}

void write_compression_params_body(std::ostream &out,
                                   const compression_params &cp) {
  write_compression_params_core(out, cp);

  std::ostringstream trailer(std::ios::binary);
  write_extension_trailer_v2(trailer, cp);
  const std::string trailer_bytes = trailer.str();
  if (trailer_bytes.size() > kMaxMetadataExtensionBytes) {
    throw std::runtime_error(
        "Archive metadata extension trailer exceeds maximum size.");
  }
  const auto trailer_len = static_cast<uint32_t>(trailer_bytes.size());
  out.write(byte_ptr(&trailer_len), sizeof(uint32_t));
  if (trailer_len > 0) {
    out.write(trailer_bytes.data(), static_cast<std::streamsize>(trailer_len));
  }
}

void read_digest_block(std::istream &input, compression_params &cp) {
  std::array<char, kDigestBlockBytes> block{};
  input.read(block.data(), static_cast<std::streamsize>(block.size()));
  if (!input || input.gcount() != static_cast<std::streamsize>(block.size())) {
    throw std::runtime_error(
        "Corrupt archive: truncated digest block in metadata.");
  }
  const std::span<const char> bytes(block);
  size_t offset = 0;
  auto const take_u32 = [&](uint32_t &out_value) -> void {
    std::memcpy(&out_value, bytes.subspan(offset, sizeof(uint32_t)).data(),
                sizeof(uint32_t));
    offset += sizeof(uint32_t);
  };
  take_u32(cp.read_info.sequence_crc.at(0));
  take_u32(cp.read_info.quality_crc.at(0));
  take_u32(cp.read_info.id_crc.at(0));
  take_u32(cp.read_info.sequence_crc.at(1));
  take_u32(cp.read_info.quality_crc.at(1));
  take_u32(cp.read_info.id_crc.at(1));
}

void read_extension_fields_after_digests(
    std::istream &input, compression_params &cp,
    bool &has_stream_specific_fastq_metadata) {
  cp.read_info.assay = read_string(input);
  cp.read_info.assay_confidence = read_string(input);
  cp.read_info.compressor_version = read_string(input);
  cp.encoding.barcode_sort = read_bool(input);
  input.read(byte_ptr(&cp.encoding.cb_len), sizeof(uint32_t));
  cp.encoding.bisulfite_ternary = read_bool(input);
  input.read(byte_ptr(cp.encoding.depleted_base_by_stream.data()),
             sizeof(char));
  cp.encoding.poly_at_stripped = read_bool(input);
  cp.encoding.cb_prefix_stripped = read_bool(input);
  input.read(byte_ptr(&cp.encoding.cb_prefix_len), sizeof(uint32_t));
  cp.read_info.quality_header_has_id = read_bool(input);
  cp.encoding.atac_adapter_stripped = read_bool(input);
  cp.encoding.index_id_suffix_reconstructed = read_bool(input);
  for (bool &flag : cp.encoding.use_crlf_by_stream) {
    flag = read_bool(input);
  }
  for (bool &flag : cp.read_info.quality_header_has_id_by_stream) {
    flag = read_bool(input);
  }
  cp.read_info.digest_length_framed = read_bool(input);
  has_stream_specific_fastq_metadata = true;
  if (!input) {
    throw std::runtime_error(
        "Corrupt archive: truncated metadata extension fields.");
  }
  // Optional mate depleted base (absent in archives written before per-stream
  // bisulfite support).
  if (input.peek() != std::char_traits<char>::eof()) {
    input.read(byte_ptr(&cp.encoding.depleted_base_by_stream.at(1)),
               sizeof(char));
    if (!input) {
      throw std::runtime_error(
          "Corrupt archive: truncated mate depleted_base in metadata.");
    }
  } else {
    cp.encoding.depleted_base_by_stream.at(1) =
        cp.encoding.depleted_base_by_stream.at(0);
  }
  // Optional ternary escape base (absent => legacy AGT / escape-on-C).
  cp.encoding.bisulfite_ternary_escape_base = 'C';
  if (input.peek() != std::char_traits<char>::eof()) {
    input.read(byte_ptr(&cp.encoding.bisulfite_ternary_escape_base),
               sizeof(char));
    if (!input) {
      throw std::runtime_error(
          "Corrupt archive: truncated bisulfite_ternary_escape_base.");
    }
    if (cp.encoding.bisulfite_ternary_escape_base != 'C' &&
        cp.encoding.bisulfite_ternary_escape_base != 'G') {
      throw std::runtime_error(
          "Corrupt archive: invalid bisulfite_ternary_escape_base.");
    }
  }
}

void read_extension_trailer_v2(std::istream &input, compression_params &cp,
                               bool &has_stream_specific_fastq_metadata) {
  cp.read_info.digests_present = read_bool(input);
  if (!input) {
    throw std::runtime_error(
        "Corrupt archive: truncated digests_present flag in metadata.");
  }
  if (cp.read_info.digests_present) {
    read_digest_block(input, cp);
  }
  read_extension_fields_after_digests(input, cp,
                                      has_stream_specific_fastq_metadata);
}

// Pre-v2 archives appended optional fields and used peek()!=eof to decide
// whether digests (and later extensions) were present.
void read_extension_trailer_legacy_peek(
    std::istream &input, compression_params &cp,
    bool &has_stream_specific_fastq_metadata) {
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }

  if (const std::optional<uint64_t> remaining = remaining_stream_bytes(input)) {
    if (*remaining > 0 && *remaining < kDigestBlockBytes) {
      throw std::runtime_error(
          "Corrupt archive: truncated digest block in metadata.");
    }
  }

  read_digest_block(input, cp);
  if (!input) {
    throw std::runtime_error(
        "Corrupt archive: truncated digest block in metadata.");
  }
  cp.read_info.digests_present = true;

  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }

  cp.read_info.assay = read_string(input);
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  cp.read_info.assay_confidence = read_string(input);
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  cp.read_info.compressor_version = read_string(input);
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  cp.encoding.barcode_sort = read_bool(input);
  input.read(byte_ptr(&cp.encoding.cb_len), sizeof(uint32_t));
  if (!input) {
    throw std::runtime_error("Corrupt archive: truncated cb_len in metadata.");
  }
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  cp.encoding.bisulfite_ternary = read_bool(input);
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  input.read(byte_ptr(cp.encoding.depleted_base_by_stream.data()),
             sizeof(char));
  cp.encoding.depleted_base_by_stream.at(1) =
      cp.encoding.depleted_base_by_stream.at(0);
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  cp.encoding.poly_at_stripped = read_bool(input);
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  cp.encoding.cb_prefix_stripped = read_bool(input);
  input.read(byte_ptr(&cp.encoding.cb_prefix_len), sizeof(uint32_t));
  if (!input) {
    throw std::runtime_error(
        "Corrupt archive: truncated cb_prefix_len in metadata.");
  }
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  cp.read_info.quality_header_has_id = read_bool(input);
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  cp.encoding.atac_adapter_stripped = read_bool(input);
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  cp.encoding.index_id_suffix_reconstructed = read_bool(input);
  if (input.peek() == std::char_traits<char>::eof()) {
    return;
  }
  for (bool &flag : cp.encoding.use_crlf_by_stream) {
    flag = read_bool(input);
  }
  for (bool &flag : cp.read_info.quality_header_has_id_by_stream) {
    flag = read_bool(input);
  }
  has_stream_specific_fastq_metadata = true;
  if (input.peek() != std::char_traits<char>::eof()) {
    cp.read_info.digest_length_framed = read_bool(input);
  }
}

// Stream offsets of the serialized note field.
struct note_extent {
  std::istream::pos_type begin;
  std::istream::pos_type end;
};

void read_compression_params_core(std::istream &input, compression_params &cp,
                                  note_extent *note_position = nullptr) {
  cp.encoding.paired_end = read_bool(input);
  cp.encoding.preserve_order = read_bool(input);
  cp.encoding.preserve_quality = read_bool(input);
  cp.encoding.preserve_id = read_bool(input);
  cp.encoding.long_flag = read_bool(input);
  // Reserved (was qvz_flag): read and discard to maintain binary format
  // alignment.
  static_cast<void>(read_bool(input));
  cp.quality.ill_bin_flag = read_bool(input);
  cp.quality.bin_thr_flag = read_bool(input);
  // Reserved (was qvz_ratio): read and discard to maintain binary format
  // alignment.
  double discarded_qvz_ratio = 0.0;
  input.read(byte_ptr(&discarded_qvz_ratio), sizeof(double));
  input.read(byte_ptr(&cp.quality.bin_thr_thr), sizeof(unsigned int));
  input.read(byte_ptr(&cp.quality.bin_thr_high), sizeof(unsigned int));
  input.read(byte_ptr(&cp.quality.bin_thr_low), sizeof(unsigned int));
  input.read(byte_ptr(&cp.read_info.num_reads), sizeof(uint32_t));
  input.read(byte_ptr(cp.read_info.num_reads_clean.data()), sizeof(uint32_t));
  input.read(byte_ptr(&cp.read_info.num_reads_clean.at(1)), sizeof(uint32_t));
  input.read(byte_ptr(&cp.read_info.max_readlen), sizeof(uint32_t));
  input.read(byte_ptr(&cp.read_info.paired_id_code), sizeof(uint8_t));
  cp.read_info.paired_id_match = read_bool(input);
  input.read(byte_ptr(&cp.encoding.num_reads_per_block), sizeof(int));
  input.read(byte_ptr(&cp.encoding.num_reads_per_block_long), sizeof(int));
  input.read(byte_ptr(&cp.encoding.num_thr), sizeof(int));
  input.read(byte_ptr(&cp.encoding.compression_level), sizeof(int));
  input.read(byte_ptr(cp.read_info.file_len_seq_thr.data()),
             kFileLengthTableBytes);
  input.read(byte_ptr(cp.read_info.file_len_id_thr.data()),
             kFileLengthTableBytes);
  cp.encoding.use_crlf = read_bool(input);
  cp.read_info.input_filename_1 = read_string(input);
  cp.read_info.input_filename_2 = read_string(input);
  if (note_position != nullptr) {
    note_position->begin = input.tellg();
  }
  cp.read_info.note = read_string(input);
  if (note_position != nullptr) {
    note_position->end = input.tellg();
  }
  cp.encoding.fasta_mode = read_bool(input);

  for (auto &stream : cp.gzip.streams) {
    stream.was_gzipped = read_bool(input);
  }
  for (auto &stream : cp.gzip.streams) {
    input.read(byte_ptr(&stream.flg), sizeof(uint8_t));
  }
  for (auto &stream : cp.gzip.streams) {
    input.read(byte_ptr(&stream.mtime), sizeof(uint32_t));
  }
  for (auto &stream : cp.gzip.streams) {
    input.read(byte_ptr(&stream.xfl), sizeof(uint8_t));
  }
  for (auto &stream : cp.gzip.streams) {
    input.read(byte_ptr(&stream.os), sizeof(uint8_t));
  }
  for (auto &stream : cp.gzip.streams) {
    stream.name = read_string(input);
  }
  for (auto &stream : cp.gzip.streams) {
    stream.is_bgzf = read_bool(input);
  }
  for (auto &stream : cp.gzip.streams) {
    input.read(byte_ptr(&stream.bgzf_block_size), sizeof(uint16_t));
  }
  for (auto &stream : cp.gzip.streams) {
    input.read(byte_ptr(&stream.uncompressed_size), sizeof(uint64_t));
  }
  for (auto &stream : cp.gzip.streams) {
    input.read(byte_ptr(&stream.compressed_size), sizeof(uint64_t));
  }
  for (auto &stream : cp.gzip.streams) {
    input.read(byte_ptr(&stream.member_count), sizeof(uint32_t));
  }
  if (!input) {
    throw std::runtime_error("Corrupt archive: truncated metadata core.");
  }
}

void read_compression_params_body(std::istream &input, compression_params &cp,
                                  uint32_t archive_format_version) {
  bool has_stream_specific_fastq_metadata = false;
  cp.read_info.archive_format_version = archive_format_version;
  read_compression_params_core(input, cp);

  cp.read_info.sequence_crc.at(0) = 0;
  cp.read_info.quality_crc.at(0) = 0;
  cp.read_info.id_crc.at(0) = 0;
  cp.read_info.sequence_crc.at(1) = 0;
  cp.read_info.quality_crc.at(1) = 0;
  cp.read_info.id_crc.at(1) = 0;
  cp.read_info.digests_present = false;
  initialize_optional_archive_metadata_defaults(cp);

  if (archive_format_version >= ARCHIVE_FORMAT_VERSION_V2) {
    uint32_t trailer_len = 0;
    input.read(byte_ptr(&trailer_len), sizeof(uint32_t));
    if (!input) {
      throw std::runtime_error(
          "Corrupt archive: truncated metadata extension length.");
    }
    if (trailer_len > kMaxMetadataExtensionBytes) {
      throw std::runtime_error(
          "Corrupt archive: metadata extension length is too large (" +
          std::to_string(trailer_len) + " bytes).");
    }
    if (const std::optional<uint64_t> remaining =
            remaining_stream_bytes(input)) {
      if (static_cast<uint64_t>(trailer_len) > *remaining) {
        throw std::runtime_error(
            "Corrupt archive: metadata extension length exceeds remaining "
            "bytes.");
      }
    }
    std::string trailer(trailer_len, '\0');
    if (trailer_len > 0) {
      input.read(trailer.data(), static_cast<std::streamsize>(trailer_len));
      if (!input ||
          input.gcount() != static_cast<std::streamsize>(trailer_len)) {
        throw std::runtime_error(
            "Corrupt archive: truncated metadata extension trailer.");
      }
    }
    std::istringstream trailer_stream(trailer, std::ios::binary);
    read_extension_trailer_v2(trailer_stream, cp,
                              has_stream_specific_fastq_metadata);
    if (trailer_stream.peek() != std::char_traits<char>::eof()) {
      throw std::runtime_error(
          "Corrupt archive: metadata extension trailer has trailing junk.");
    }
    if (input.peek() != std::char_traits<char>::eof()) {
      throw std::runtime_error(
          "Corrupt archive: trailing bytes after metadata extension.");
    }
    // Reaching the end above must not leave the caller's stream flagged.
    input.clear();
  } else {
    read_extension_trailer_legacy_peek(input, cp,
                                       has_stream_specific_fastq_metadata);
  }

  if (!has_stream_specific_fastq_metadata) {
    apply_legacy_stream_metadata(cp);
  }

  cp.encoding.use_crlf =
      cp.encoding.use_crlf_by_stream.at(0) ||
      (cp.encoding.paired_end && cp.encoding.use_crlf_by_stream.at(1));
  cp.read_info.quality_header_has_id =
      cp.read_info.quality_header_has_id_by_stream.at(0);

  if (cp.read_info.archive_format_version == LEGACY_ARCHIVE_FORMAT_VERSION &&
      cp.read_info.compressor_version.empty()) {
    cp.read_info.compressor_version = kRc1ArchiveVersion;
  }
}

} // namespace

void write_compression_params(std::ostream &out, const compression_params &cp) {
  if (cp.read_info.archive_format_version > ARCHIVE_FORMAT_VERSION_V3) {
    throw std::runtime_error(
        "Unsupported archive metadata format version: " +
        std::to_string(cp.read_info.archive_format_version));
  }
  const uint32_t version =
      cp.encoding.uses_fasta_layout_v3 || cp.encoding.has_text_format
          ? ARCHIVE_FORMAT_VERSION_V3
          : std::max(cp.read_info.archive_format_version,
                     ARCHIVE_FORMAT_VERSION_V2);
  write_archive_metadata_header(out, version);
  write_compression_params_body(out, cp);
}

void read_compression_params(std::istream &input, compression_params &cp) {
  const uint32_t archive_format_version = read_archive_metadata_header(input);
  if (archive_format_version > ARCHIVE_FORMAT_VERSION_V3) {
    throw std::runtime_error("Unsupported archive metadata format version: " +
                             std::to_string(archive_format_version));
  }

  read_compression_params_body(input, cp, archive_format_version);
  if (cp.encoding.long_flag && cp.encoding.poly_at_stripped &&
      archive_format_version < ARCHIVE_FORMAT_VERSION_V3) {
    throw std::runtime_error(
        "Long-read RNA tail metadata requires archive format version 3.");
  }
  cp.encoding.has_text_format =
      archive_format_version >= ARCHIVE_FORMAT_VERSION_V3;
}

auto replace_compression_params_note(const std::string_view bytes,
                                     const std::string &note) -> std::string {
  if (note.size() > kMaxMetadataStringBytes) {
    throw std::runtime_error("Archive note exceeds the metadata size limit.");
  }
  std::istringstream input(std::string(bytes), std::ios::binary);
  compression_params validated{};
  read_compression_params(input, validated);
  input.clear();
  input.seekg(0);
  static_cast<void>(read_archive_metadata_header(input));
  compression_params core{};
  note_extent position;
  read_compression_params_core(input, core, &position);
  if (position.begin < std::istream::pos_type(0) ||
      position.end < position.begin) {
    throw std::runtime_error("Cannot locate archive note metadata.");
  }
  const auto start = static_cast<std::size_t>(position.begin);
  const auto finish = static_cast<std::size_t>(position.end);
  if (finish > bytes.size()) {
    throw std::runtime_error("Archive note extends beyond metadata.");
  }
  std::ostringstream replacement(std::ios::binary);
  const auto prefix = bytes.substr(0, start);
  replacement.write(prefix.data(), static_cast<std::streamsize>(prefix.size()));
  write_string(replacement, note);
  const auto suffix = bytes.substr(finish);
  replacement.write(suffix.data(), static_cast<std::streamsize>(suffix.size()));
  if (!replacement) {
    throw std::runtime_error("Cannot write updated archive note metadata.");
  }
  return replacement.str();
}

} // namespace spring
