// DNA/archive I/O / pipeline TUs Reconstructs Spring archives back into
// FASTQ/FASTA output by decoding packed sequences and replaying aligned,
// unaligned, quality, and id streams.

#include "archive_record_reconstruction.h"
#include "assay_atac.h"
#include "assay_rna.h"
#include "assay_sc_atac.h"
#include "assay_sc_rna.h"
#include "bounded_access.h"
#include "common/test_failure_injection.h"
#include "decompress_archive_io.h"
#include "dna_utils.h"
#include "interrupt.h"
#include "io_utils.h"
#include "params.h"
#include "parse_utils.h"
#include "progress.h"
#include "rna_segment_dictionary.h"
#include "rna_split_reference.h"
#include "rna_stream_codecs.h"
#include "rna_tail_sparse.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace spring {

// Applies noise-code deltas to a reconstructed read. Positions are cumulative
// uint16 deltas (matching encoder writecontig). Bounds-check absolute positions
// so a corrupt archive cannot write past the end of the read.
namespace {
void apply_noise_codes_to_read(
    std::string &read, const std::string &noise_codes,
    memory_cursor &noisepos_cursor,
    const std::array<std::array<char, 256>, 256> &decoded_noise_table,
    const char *position_label) {
  uint32_t previous_noise_position = 0;
  for (const char noise_code : noise_codes) {
    const auto noise_position_delta =
        noisepos_cursor.read<uint16_t>(position_label);
    const uint32_t noise_position =
        previous_noise_position + static_cast<uint32_t>(noise_position_delta);
    if (noise_position >= read.size()) {
      throw std::runtime_error(
          "Corrupt archive: noise position " + std::to_string(noise_position) +
          " is out of range for read of length " + std::to_string(read.size()));
    }
    const char base = read.at(noise_position);
    const char decoded = decoded_noise_table.at(static_cast<uint8_t>(base))
                             .at(static_cast<uint8_t>(noise_code));
    if (decoded == '\0') {
      throw std::runtime_error("Corrupt archive: invalid noise code '" +
                               std::string(1, noise_code) + "' for base '" +
                               std::string(1, base) + "'");
    }
    read.at(noise_position) = decoded;
    previous_noise_position = noise_position;
  }
}
} // namespace

namespace {

struct decompress_progress_point {
  uint32_t reads_done = 0;
  uint32_t reads_total = 0;
  bool paired_end = false;
};

void update_decompress_progress(const decompress_progress_point &point) {
  auto *progress = ProgressBar::GlobalInstance();
  if (progress == nullptr) {
    return;
  }
  const uint32_t progress_total =
      point.paired_end ? (point.reads_total / 2U) : point.reads_total;
  if (progress_total == 0) {
    return;
  }
  progress->update(static_cast<float>(point.reads_done) /
                   static_cast<float>(progress_total));
}

} // namespace

FileDecompressionSink::FileDecompressionSink(
    const std::string &outfile_1, const std::string &outfile_2,
    const compression_params &cp, const int decoding_thread_count,
    const std::array<int, 2> &compression_levels,
    const std::array<bool, 2> &gzip, const std::array<bool, 2> &bgzf,
    const std::array<bool, 2> &write_enabled)
    : should_gzip{gzip.at(0), gzip.at(1)}, should_bgzf{bgzf.at(0), bgzf.at(1)},
      use_crlf_{
          cp.encoding.use_crlf_by_stream[0],
          cp.encoding.use_crlf_by_stream[1],
      },
      write_enabled_{write_enabled.at(0), write_enabled.at(1)},
      fasta_mode(cp.encoding.fasta_mode),
      quality_header_has_id_{
          cp.read_info.quality_header_has_id_by_stream[0],
          cp.read_info.quality_header_has_id_by_stream[1],
      },
      compression_level_{compression_levels.at(0), compression_levels.at(1)},
      num_thr(decoding_thread_count), paired_end(cp.encoding.paired_end) {
  set_digest_length_framed(cp.read_info.digest_length_framed);

  if (write_enabled_.at(0)) {
    output_streams.at(0).open(outfile_1, std::ios::binary);
    if (!output_streams.at(0)) {
      throw std::runtime_error("Failed to open output file: " + outfile_1);
    }
  }
  if (paired_end && write_enabled_.at(1)) {
    output_streams.at(1).open(outfile_2, std::ios::binary);
    if (!output_streams.at(1)) {
      throw std::runtime_error("Failed to open output file: " + outfile_2);
    }
  }
}

FileDecompressionSink::~FileDecompressionSink() {
  // Destructors must not throw. consume_step already flushes and checks
  // write errors; this last flush is best-effort.
  for (auto &output_stream : output_streams) {
    if (!output_stream.is_open()) {
      continue;
    }
    try {
      output_stream.flush();
      output_stream.close();
    } catch (const std::exception &failure) {
      // consume_step already reports write errors. Keep unwinding alive.
      static_cast<void>(failure.what());
    }
  }
}

void FileDecompressionSink::close() {
  for (auto &output_stream : output_streams) {
    if (!output_stream.is_open()) {
      continue;
    }
    output_stream.close();
    if (!output_stream) {
      throw std::runtime_error("Failed to close decompressed output file.");
    }
  }
}

void FileDecompressionSink::consume_step(std::string *id_buffer,
                                         int stream_index,
                                         std::string *read_buffer,
                                         uint32_t count,
                                         const std::string *quality_buffer) {
  const FastaLineSegments *layout = take_fasta_layout();
  const std::span<std::string> ids(id_buffer, count);
  const std::span<std::string> reads(read_buffer, count);
  std::span<const std::string> qualities;
  if (quality_buffer != nullptr) {
    qualities = std::span<const std::string>(quality_buffer, count);
  }
  for (uint32_t i = 0; i < count; ++i) {
    const std::string *quality =
        qualities.empty() ? nullptr : &spring::at(qualities, i);
    update_stream_digests(stream_index, spring::at(reads, i), quality,
                          spring::at(ids, i));
  }
  if (!spring::at(write_enabled_, static_cast<size_t>(stream_index))) {
    return;
  }
  auto &output_stream =
      spring::at(output_streams, static_cast<size_t>(stream_index));
  if (has_text_format(stream_index)) {
    const bool bgzf =
        spring::at(should_bgzf, static_cast<size_t>(stream_index));
    for (uint32_t start = 0; start < count; start += kTextFormatWindow) {
      write_text_block(
          output_stream,
          format_original_text(
              stream_index, id_buffer, read_buffer, quality_buffer, start,
              start + std::min(kTextFormatWindow, count - start), layout),
          num_thr, spring::at(should_gzip, static_cast<size_t>(stream_index)),
          bgzf,
          spring::at(compression_level_, static_cast<size_t>(stream_index)));
    }
    if (bgzf && count > 0) {
      write_bgzf_eof(output_stream);
    }
  } else {
    write_fastq_block(
        output_stream, id_buffer, read_buffer, quality_buffer, count, num_thr,
        spring::at(should_gzip, static_cast<size_t>(stream_index)),
        spring::at(should_bgzf, static_cast<size_t>(stream_index)),
        spring::at(compression_level_, static_cast<size_t>(stream_index)),
        spring::at(use_crlf_, static_cast<size_t>(stream_index)), fasta_mode,
        spring::at(quality_header_has_id_, static_cast<size_t>(stream_index)),
        layout);
  }
  if (spring::test_hooks::failure_requested("decompression-write")) {
    output_stream.setstate(std::ios::badbit);
  }
  output_stream.flush();
  if (!output_stream || output_stream.bad()) {
    throw std::runtime_error("Failed to write decompressed output for stream " +
                             std::to_string(stream_index));
  }
}

namespace {

struct short_step_state {
  const decompression_archive_artifact *artifact = nullptr;
  const compression_params *cp = nullptr;
  const reference_sequence_store *seq = nullptr;
  const std::array<std::array<char, 256>, 256> *decoded_noise_table = nullptr;
  const std::string *file_flag = nullptr;
  const std::string *file_noise = nullptr;
  const std::string *file_noisepos = nullptr;
  const std::string *file_pos = nullptr;
  const std::string *file_rc = nullptr;
  const std::string *file_unaligned = nullptr;
  const RnaSegmentDictionary *rna_segments = nullptr;
  const std::string *file_readlength = nullptr;
  const std::string *file_pos_pair = nullptr;
  const std::string *file_rc_pair = nullptr;
  const std::array<std::string, 2> *input_quality_paths = nullptr;
  const std::array<std::string, 2> *input_id_paths = nullptr;
  const std::array<std::vector<std::string>, 2> *monolithic_id_blocks = nullptr;
  const std::array<bool, 2> *monolithic_id = nullptr;
  std::vector<uint32_t> *read_lengths_buffer_1 = nullptr;
  std::vector<uint32_t> *read_lengths_buffer_2 = nullptr;
  std::vector<std::string> *read_buffer_1 = nullptr;
  std::vector<std::string> *read_buffer_2 = nullptr;
  std::vector<std::string> *quality_buffer = nullptr;
  std::vector<std::string> *id_buffer = nullptr;
  const std::vector<char> *cb_seq_bytes = nullptr;
  const std::vector<char> *cb_qual_bytes = nullptr;
  size_t *cb_seq_cursor = nullptr;
  size_t *cb_qual_cursor = nullptr;
  memory_cursor *tail_cursor_1 = nullptr;
  memory_cursor *tail_cursor_2 = nullptr;
  std::array<std::optional<SparseRnaTailReader>, 2> *sparse_tails = nullptr;
  std::optional<memory_cursor> *adapter_cursor_1 = nullptr;
  std::optional<memory_cursor> *adapter_cursor_2 = nullptr;
  bool paired_end = false;
  bool preserve_order = false;
  bool preserve_quality = false;
  bool preserve_id = false;
  bool paired_id_match = false;
  bool index_id_suffix_reconstructed = false;
  bool cb_prefix_stripped = false;
  bool poly_at_stripped = false;
  bool full_tail_quality = false;
  bool atac_adapter_stripped = false;
  bool sc_atac_assay = false;
  uint8_t paired_id_code = 0;
  uint32_t cb_prefix_len = 0;
  uint32_t num_reads_per_block = 0;
};

struct short_side_stream_request {
  const decompression_archive_artifact *artifact = nullptr;
  const compression_params *cp = nullptr;
  const std::array<std::string, 2> *input_id_paths = nullptr;
  bool preserve_id = false;
  bool paired_end = false;
  bool paired_id_match = false;
  bool preserve_quality = false;
  bool poly_at_stripped = false;
  bool sparse_poly_at = false;
  bool atac_adapter_stripped = false;
  bool cb_prefix_stripped = false;
  uint32_t num_reads = 0;
  uint32_t num_reads_per_block = 0;
};

struct short_side_stream_targets {
  std::array<std::vector<std::string>, 2> *monolithic_id_blocks = nullptr;
  std::array<bool, 2> *monolithic_id = nullptr;
  std::vector<char> *tail_bytes_1 = nullptr;
  std::vector<char> *tail_bytes_2 = nullptr;
  memory_cursor **tail_cursor_1 = nullptr;
  memory_cursor **tail_cursor_2 = nullptr;
  std::optional<memory_cursor> *tail_cursor_storage_1 = nullptr;
  std::optional<memory_cursor> *tail_cursor_storage_2 = nullptr;
  std::vector<char> *adapter_bytes_1 = nullptr;
  std::vector<char> *adapter_bytes_2 = nullptr;
  std::optional<memory_cursor> *adapter_cursor_1 = nullptr;
  std::optional<memory_cursor> *adapter_cursor_2 = nullptr;
  std::vector<char> *cb_seq_bytes = nullptr;
  std::vector<char> *cb_qual_bytes = nullptr;
};

struct long_step_state {
  const decompression_archive_artifact *artifact = nullptr;
  const compression_params *cp = nullptr;
  const std::array<std::string, 2> *input_read_paths = nullptr;
  const std::array<std::string, 2> *input_quality_paths = nullptr;
  const std::array<std::string, 2> *input_id_paths = nullptr;
  const std::array<std::string, 2> *input_read_length_paths = nullptr;
  std::vector<std::string> *read_buffer = nullptr;
  std::vector<std::string> *id_buffer = nullptr;
  std::vector<std::string> *quality_buffer = nullptr;
  std::vector<uint32_t> *read_lengths_buffer = nullptr;
  bool paired_id_match = false;
  bool preserve_id = false;
  bool preserve_quality = false;
  uint8_t paired_id_code = 0;
  uint32_t num_reads_per_block = 0;
};

struct decode_block_position {
  int stream_index = 0;
  uint32_t num_reads_cur_step = 0;
  uint32_t num_blocks_done = 0;
  uint32_t num_reads_done = 0;
  uint64_t thread_id = 0;
};

struct short_block_span {
  uint32_t block_num = 0;
  uint64_t buffer_offset = 0;
  uint32_t thread_read_count = 0;
};

struct short_step_location {
  int stream_index = 0;
  uint32_t num_reads_cur_step = 0;
  int num_blocks_in_step = 0;
  uint32_t num_blocks_done = 0;
};

struct short_stream_span {
  int stream_index = 0;
  uint32_t num_reads_cur_step = 0;
};

struct short_step_spans {
  std::span<std::string> reads;
  std::span<std::string> qualities;
};

struct short_mate_decode {
  char read_flag = 0;
  uint64_t read_1_position = 0;
  char read_1_orientation = 'd';
  uint32_t read_index = 0;
};

struct short_block_cursors {
  memory_cursor *flag = nullptr;
  memory_cursor *noise = nullptr;
  memory_cursor *noisepos = nullptr;
  memory_cursor *pos = nullptr;
  memory_cursor *rc = nullptr;
  memory_cursor *unaligned = nullptr;
  memory_cursor *readlength = nullptr;
  std::optional<memory_cursor> *pos_pair = nullptr;
  std::optional<memory_cursor> *rc_pair = nullptr;
};

auto engaged_cursor(std::optional<memory_cursor> &cursor, const char *label)
    -> memory_cursor & {
  if (!cursor.has_value()) {
    throw std::runtime_error(std::string("Corrupt archive: missing ") + label);
  }
  return *cursor;
}

auto decode_short_mate(const short_step_state &state,
                       const short_block_cursors &cursors,
                       const short_mate_decode &mate) -> void {
  const auto &seq = *state.seq;
  const auto &decoded_noise_table = *state.decoded_noise_table;
  auto &read_lengths_buffer_2 = *state.read_lengths_buffer_2;
  auto &read_buffer_2 = *state.read_buffer_2;
  auto &readlength_cursor = *cursors.readlength;
  auto &noise_cursor = *cursors.noise;
  auto &noisepos_cursor = *cursors.noisepos;
  auto &pos_cursor = *cursors.pos;
  auto &rc_cursor = *cursors.rc;
  auto &unaligned_cursor = *cursors.unaligned;
  auto &pos_pair_cursor = *cursors.pos_pair;
  auto &rc_pair_cursor = *cursors.rc_pair;
  const auto read_flag = mate.read_flag;
  const auto read_1_position = mate.read_1_position;
  const auto read_1_orientation = mate.read_1_orientation;
  const auto read_index = mate.read_index;

  const bool read_2_is_singleton = (read_flag == '2') || (read_flag == '3');
  read_lengths_buffer_2.at(read_index) =
      readlength_cursor.read<uint16_t>("mate read length");
  if (!read_2_is_singleton) {
    uint64_t read_2_position = 0;
    char read_2_orientation = 'd';
    if (read_flag == '1' || read_flag == '4') {
      read_2_position = pos_cursor.read<uint64_t>("mate position");
      read_2_orientation = rc_cursor.read_char("mate orientation");
      if (read_2_orientation != 'd' && read_2_orientation != 'r') {
        throw std::runtime_error("Corrupt archive: invalid mate orientation.");
      }
    } else {
      auto &pos_pair = engaged_cursor(pos_pair_cursor, "mate position stream");
      const auto mate_position_delta =
          pos_pair.read<int16_t>("mate position delta");
      const int64_t mate_position_signed =
          static_cast<int64_t>(read_1_position) +
          static_cast<int64_t>(mate_position_delta);
      if (mate_position_signed < 0) {
        throw std::runtime_error("Corrupt archive: negative mate position");
      }
      read_2_position = static_cast<uint64_t>(mate_position_signed);
      auto &rc_pair = engaged_cursor(rc_pair_cursor, "mate orientation stream");
      const char relative_orientation_flag =
          rc_pair.read_char("relative mate orientation");
      if (relative_orientation_flag != '0' &&
          relative_orientation_flag != '1') {
        throw std::runtime_error(
            "Corrupt archive: invalid relative mate orientation.");
      }
      if (relative_orientation_flag == '0') {
        read_2_orientation = (read_1_orientation == 'd') ? 'r' : 'd';
      } else {
        read_2_orientation = (read_1_orientation == 'd') ? 'd' : 'r';
      }
    }

    std::string read = seq.read(reference_sequence_store::read_request{
        .start_offset = read_2_position,
        .length = read_lengths_buffer_2.at(read_index),
    });
    const std::string noise_codes =
        noise_cursor.read_line("mate noise code stream");
    apply_noise_codes_to_read(read, noise_codes, noisepos_cursor,
                              decoded_noise_table, "mate noise position delta");
    read_buffer_2.at(read_index) =
        (read_2_orientation == 'd')
            ? read
            : reverse_complement(
                  read, static_cast<int>(read_lengths_buffer_2.at(read_index)));
  } else {
    unaligned_cursor.read_string(read_buffer_2.at(read_index),
                                 read_lengths_buffer_2.at(read_index),
                                 "unaligned mate read");
  }
}

auto decode_short_records(const short_step_state &state,
                          const short_block_cursors &cursors,
                          const short_block_span &span) -> void {
  const auto &seq = *state.seq;
  const auto &decoded_noise_table = *state.decoded_noise_table;
  auto &read_lengths_buffer_1 = *state.read_lengths_buffer_1;
  auto &read_buffer_1 = *state.read_buffer_1;
  const auto preserve_order = state.preserve_order;
  const auto paired_end = state.paired_end;
  auto &flag_cursor = *cursors.flag;
  auto &noise_cursor = *cursors.noise;
  auto &noisepos_cursor = *cursors.noisepos;
  auto &pos_cursor = *cursors.pos;
  auto &rc_cursor = *cursors.rc;
  auto &unaligned_cursor = *cursors.unaligned;
  auto &readlength_cursor = *cursors.readlength;
  const auto buffer_offset = span.buffer_offset;
  const auto thread_read_count = span.thread_read_count;

  uint64_t previous_position = 0;
  bool first_read_of_block = true;
  for (auto i = static_cast<uint32_t>(buffer_offset);
       i < buffer_offset + thread_read_count; ++i) {
    const char read_flag = flag_cursor.read_char("read flag");
    if (paired_end ? (read_flag < '0' || read_flag > '4')
                   : (read_flag != '0' && read_flag != '2')) {
      throw std::runtime_error("Corrupt archive: invalid read flag.");
    }
    const auto read_length = readlength_cursor.read<uint16_t>("read length");
    read_lengths_buffer_1.at(i) = read_length;
    const bool read_1_is_singleton = (read_flag == '2') || (read_flag == '4');

    uint64_t read_1_position = 0;
    char read_1_orientation = 'd';
    if (!read_1_is_singleton) {
      if (preserve_order) {
        read_1_position = pos_cursor.read<uint64_t>("read position");
      } else if (first_read_of_block) {
        first_read_of_block = false;
        read_1_position = pos_cursor.read<uint64_t>("first block position");
        previous_position = read_1_position;
      } else {
        const auto position_delta_16 =
            pos_cursor.read<uint16_t>("position delta");
        if (position_delta_16 == 65535) {
          read_1_position = pos_cursor.read<uint64_t>("absolute position");
        } else {
          read_1_position = previous_position + position_delta_16;
        }
        previous_position = read_1_position;
      }

      read_1_orientation = rc_cursor.read_char("read orientation");
      if (read_1_orientation != 'd' && read_1_orientation != 'r') {
        throw std::runtime_error("Corrupt archive: invalid read orientation.");
      }
      std::string read = seq.read(reference_sequence_store::read_request{
          .start_offset = read_1_position,
          .length = read_lengths_buffer_1.at(i),
      });
      const std::string noise_codes =
          noise_cursor.read_line("noise code stream");
      apply_noise_codes_to_read(read, noise_codes, noisepos_cursor,
                                decoded_noise_table, "noise position delta");
      read_buffer_1.at(i) =
          (read_1_orientation == 'd')
              ? read
              : reverse_complement(
                    read, static_cast<int>(read_lengths_buffer_1.at(i)));
    } else {
      unaligned_cursor.read_string(
          read_buffer_1.at(i), read_lengths_buffer_1.at(i), "unaligned read");
    }

    if (paired_end) {
      decode_short_mate(state, cursors,
                        short_mate_decode{
                            .read_flag = read_flag,
                            .read_1_position = read_1_position,
                            .read_1_orientation = read_1_orientation,
                            .read_index = i,
                        });
    }
  }
}

auto load_and_decode_short_sequences(const short_step_state &state,
                                     const short_block_span &span) -> void {
  const auto &artifact = *state.artifact;
  const auto &cp = *state.cp;
  const auto &file_flag = *state.file_flag;
  const auto &file_noise = *state.file_noise;
  const auto &file_noisepos = *state.file_noisepos;
  const auto &file_pos = *state.file_pos;
  const auto &file_rc = *state.file_rc;
  const auto &file_unaligned = *state.file_unaligned;
  const auto &file_readlength = *state.file_readlength;
  const auto &file_pos_pair = *state.file_pos_pair;
  const auto &file_rc_pair = *state.file_rc_pair;
  const auto paired_end = state.paired_end;
  const auto block_num = span.block_num;
  const auto buffer_offset = span.buffer_offset;
  const auto thread_read_count = span.thread_read_count;

  const std::vector<char> flag_bytes =
      cp.read_info.legacy_spring
          ? decompress_legacy_archive_bsc_member(
                artifact, compressed_block_file_path(file_flag, block_num))
          : decompress_archive_bsc_member(
                artifact, compressed_block_file_path(file_flag, block_num));
  const std::vector<char> noise_bytes =
      cp.read_info.legacy_spring
          ? decompress_legacy_archive_bsc_member(
                artifact, compressed_block_file_path(file_noise, block_num))
          : decompress_archive_bsc_member(
                artifact, compressed_block_file_path(file_noise, block_num));
  const std::vector<char> noisepos_bytes =
      cp.read_info.legacy_spring
          ? decompress_legacy_archive_bsc_member(
                artifact, compressed_block_file_path(file_noisepos, block_num))
          : decompress_archive_bsc_member(
                artifact, compressed_block_file_path(file_noisepos, block_num));
  const auto ordinary_pos = compressed_block_file_path(file_pos, block_num);
  const auto rna_pos = compressed_block_file_path(
      file_pos + RNA_POSITION_BLOCK_SUFFIX, block_num);
  std::vector<char> pos_bytes;
  if (artifact.contains(rna_pos)) {
    if (artifact.contains(ordinary_pos) || cp.read_info.legacy_spring ||
        cp.read_info.archive_format_version < ARCHIVE_FORMAT_VERSION_V3 ||
        !state.preserve_order) {
      throw std::runtime_error("Invalid RNA position block metadata");
    }
    const auto encoded = decompress_archive_bsc_member(artifact, rna_pos);
    pos_bytes =
        decode_rna_positions(encoded, static_cast<uint64_t>(thread_read_count) *
                                          (paired_end ? 2U : 1U));
  } else {
    pos_bytes =
        cp.read_info.legacy_spring
            ? decompress_legacy_archive_bsc_member(artifact, ordinary_pos)
            : decompress_archive_bsc_member(artifact, ordinary_pos);
  }
  const std::vector<char> rc_bytes =
      cp.read_info.legacy_spring
          ? decompress_legacy_archive_bsc_member(
                artifact, compressed_block_file_path(file_rc, block_num))
          : decompress_archive_bsc_member(
                artifact, compressed_block_file_path(file_rc, block_num));
  const auto ordinary_unaligned =
      compressed_block_file_path(file_unaligned, block_num);
  const auto rna_unaligned = compressed_block_file_path(
      file_unaligned + RNA_SEGMENT_BLOCK_SUFFIX, block_num);
  const auto split_unaligned = compressed_block_file_path(
      file_unaligned + RNA_SPLIT_BLOCK_SUFFIX, block_num);
  const bool has_rna_unaligned = artifact.contains(rna_unaligned);
  const bool has_split_unaligned = artifact.contains(split_unaligned);
  if (has_rna_unaligned &&
      (artifact.contains(ordinary_unaligned) || has_split_unaligned ||
       state.rna_segments == nullptr || cp.read_info.legacy_spring)) {
    throw std::runtime_error("Invalid RNA segment block metadata");
  }
  if (has_split_unaligned &&
      (artifact.contains(ordinary_unaligned) || cp.read_info.legacy_spring ||
       cp.read_info.archive_format_version < ARCHIVE_FORMAT_VERSION_V3)) {
    throw std::runtime_error("Invalid RNA split reference block metadata");
  }
  const auto ordinary_lengths =
      compressed_block_file_path(file_readlength, block_num);
  const auto rna_lengths = compressed_block_file_path(
      file_readlength + RNA_LENGTH_BLOCK_SUFFIX, block_num);
  std::vector<char> readlength_bytes;
  if (artifact.contains(rna_lengths)) {
    if (artifact.contains(ordinary_lengths) || cp.read_info.legacy_spring ||
        cp.read_info.archive_format_version < ARCHIVE_FORMAT_VERSION_V3) {
      throw std::runtime_error("Invalid RNA read length block metadata");
    }
    const auto encoded = decompress_archive_bsc_member(artifact, rna_lengths);
    readlength_bytes = decode_rna_lengths(
        encoded, thread_read_count * (paired_end ? 2U : 1U), paired_end);
  } else {
    readlength_bytes =
        cp.read_info.legacy_spring
            ? decompress_legacy_archive_bsc_member(artifact, ordinary_lengths)
            : decompress_archive_bsc_member(artifact, ordinary_lengths);
  }
  std::vector<char> unaligned_bytes;
  if (has_rna_unaligned) {
    const auto encoded = decompress_archive_bsc_member(artifact, rna_unaligned);
    const uint64_t max_output = static_cast<uint64_t>(thread_read_count) *
                                (paired_end ? 2U : 1U) * MAX_READ_LEN;
    unaligned_bytes = state.rna_segments->decode(encoded, max_output);
  } else if (has_split_unaligned) {
    if (flag_bytes.size() != thread_read_count) {
      throw std::runtime_error("Invalid RNA split reference read count");
    }
    const auto encoded =
        decompress_archive_bsc_member(artifact, split_unaligned);
    const auto lengths =
        rna_unaligned_lengths(flag_bytes, readlength_bytes, paired_end);
    unaligned_bytes = decode_rna_split_reference(
        encoded, lengths, [&state](uint64_t position, uint32_t length) {
          return state.seq->read(reference_sequence_store::read_request{
              .start_offset = position, .length = length});
        });
  } else if (cp.read_info.legacy_spring) {
    unaligned_bytes =
        decompress_legacy_archive_bsc_member(artifact, ordinary_unaligned);
  } else {
    unaligned_bytes =
        decompress_archive_bsc_member(artifact, ordinary_unaligned);
  }
  memory_cursor flag_cursor(flag_bytes);
  memory_cursor noise_cursor(noise_bytes);
  memory_cursor noisepos_cursor(noisepos_bytes);
  memory_cursor pos_cursor(pos_bytes);
  memory_cursor rc_cursor(rc_bytes);
  memory_cursor unaligned_cursor(unaligned_bytes);
  memory_cursor readlength_cursor(readlength_bytes);
  std::optional<memory_cursor> pos_pair_cursor;
  std::optional<memory_cursor> rc_pair_cursor;
  std::optional<std::vector<char>> pos_pair_bytes;
  std::optional<std::vector<char>> rc_pair_bytes;
  if (paired_end) {
    if (cp.read_info.legacy_spring) {
      pos_pair_bytes.emplace(decompress_legacy_archive_bsc_member(
          artifact, compressed_block_file_path(file_pos_pair, block_num)));
      rc_pair_bytes.emplace(decompress_legacy_archive_bsc_member(
          artifact, compressed_block_file_path(file_rc_pair, block_num)));
    } else {
      pos_pair_bytes.emplace(decompress_archive_bsc_member(
          artifact, compressed_block_file_path(file_pos_pair, block_num)));
      rc_pair_bytes.emplace(decompress_archive_bsc_member(
          artifact, compressed_block_file_path(file_rc_pair, block_num)));
    }
    pos_pair_cursor.emplace(*pos_pair_bytes);
    rc_pair_cursor.emplace(*rc_pair_bytes);
  }

  const short_block_cursors cursors{
      .flag = &flag_cursor,
      .noise = &noise_cursor,
      .noisepos = &noisepos_cursor,
      .pos = &pos_cursor,
      .rc = &rc_cursor,
      .unaligned = &unaligned_cursor,
      .readlength = &readlength_cursor,
      .pos_pair = &pos_pair_cursor,
      .rc_pair = &rc_pair_cursor,
  };
  decode_short_records(state, cursors,
                       short_block_span{
                           .block_num = block_num,
                           .buffer_offset = buffer_offset,
                           .thread_read_count = thread_read_count,
                       });

  flag_cursor.ensure_exhausted("read flag stream");
  noise_cursor.ensure_exhausted("noise code stream");
  noisepos_cursor.ensure_exhausted("noise position stream");
  pos_cursor.ensure_exhausted("position stream");
  rc_cursor.ensure_exhausted("orientation stream");
  unaligned_cursor.ensure_exhausted("unaligned read stream");
  readlength_cursor.ensure_exhausted("read length stream");
  if (pos_pair_cursor.has_value()) {
    pos_pair_cursor->ensure_exhausted("mate position stream");
  }
  if (rc_pair_cursor.has_value()) {
    rc_pair_cursor->ensure_exhausted("mate orientation stream");
  }
}

auto reconstruct_short_block(const short_step_state &state,
                             const decode_block_position &position) -> void {
  const auto &artifact = *state.artifact;
  const auto &cp = *state.cp;
  const auto &input_quality_paths = *state.input_quality_paths;
  const auto &input_id_paths = *state.input_id_paths;
  const auto &monolithic_id_blocks = *state.monolithic_id_blocks;
  const auto &monolithic_id = *state.monolithic_id;
  auto &read_lengths_buffer_1 = *state.read_lengths_buffer_1;
  auto &read_lengths_buffer_2 = *state.read_lengths_buffer_2;
  auto &quality_buffer = *state.quality_buffer;
  auto &id_buffer = *state.id_buffer;
  const auto preserve_quality = state.preserve_quality;
  const auto preserve_id = state.preserve_id;
  const auto paired_id_match = state.paired_id_match;
  const auto paired_id_code = state.paired_id_code;
  const auto num_reads_per_block = state.num_reads_per_block;
  const auto stream_index = position.stream_index;
  const auto num_reads_cur_step = position.num_reads_cur_step;
  const auto num_blocks_done = position.num_blocks_done;
  const auto num_reads_done = position.num_reads_done;
  const auto thread_id = position.thread_id;

  if (thread_id * num_reads_per_block < num_reads_cur_step) {
    const uint32_t thread_read_count = compute_thread_read_count(
        num_reads_cur_step, num_reads_per_block, thread_id);
    const uint64_t buffer_offset = thread_id * num_reads_per_block;
    const uint32_t block_num =
        num_blocks_done + static_cast<uint32_t>(thread_id);

    if (stream_index == 0) {
      load_and_decode_short_sequences(
          state, short_block_span{
                     .block_num = block_num,
                     .buffer_offset = buffer_offset,
                     .thread_read_count = thread_read_count,
                 });
    }

    if (preserve_quality) {
      const std::string quality_member = input_quality_paths.at(stream_index) +
                                         "." + std::to_string(block_num);
      auto &read_lengths =
          stream_index == 0 ? read_lengths_buffer_1 : read_lengths_buffer_2;
      uint32_t *quality_lengths =
          spring::offset_data(read_lengths, buffer_offset);
      std::vector<uint32_t> restored_quality_lengths;
      if (state.full_tail_quality) {
        const auto block_lengths =
            std::span(read_lengths)
                .subspan(static_cast<size_t>(buffer_offset), thread_read_count);
        restored_quality_lengths.assign(block_lengths.begin(),
                                        block_lengths.end());
        const auto &sparse =
            state.sparse_tails->at(static_cast<size_t>(stream_index));
        if (!sparse.has_value()) {
          throw std::runtime_error("Missing sparse RNA tail reader");
        }
        sparse->add_quality_lengths(
            static_cast<uint32_t>(num_reads_done + buffer_offset),
            restored_quality_lengths);
        quality_lengths = restored_quality_lengths.data();
      }
      if (cp.read_info.legacy_spring) {
        decompress_legacy_archive_bsc_str_array_member(
            artifact, quality_member,
            spring::offset_data(quality_buffer, buffer_offset),
            thread_read_count, quality_lengths);
      } else {
        safe_bsc_str_array_decompress_bytes(
            artifact.require(quality_member), quality_member,
            spring::offset_data(quality_buffer, buffer_offset),
            thread_read_count, quality_lengths);
      }
    }

    if (!preserve_id) {
      for (auto i = static_cast<uint32_t>(buffer_offset);
           i < buffer_offset + thread_read_count; ++i) {
        std::string read_id;
        read_id.reserve(32);
        read_id.push_back('@');
        read_id.append(std::to_string(num_reads_done + i + 1));
        read_id.push_back('/');
        read_id.append(std::to_string(stream_index + 1));
        id_buffer.at(i) = std::move(read_id);
      }
    } else if (stream_index == 1 && paired_id_match) {
      for (auto i = static_cast<uint32_t>(buffer_offset);
           i < buffer_offset + thread_read_count; ++i) {
        modify_id(id_buffer.at(i), paired_id_code);
      }
    } else {
      const std::string id_member =
          input_id_paths.at(stream_index) + "." + std::to_string(block_num);
      if (cp.read_info.legacy_spring) {
        decompress_legacy_archive_id_member(
            artifact, id_member, spring::offset_data(id_buffer, buffer_offset),
            thread_read_count);
      } else {
        std::string_view id_bytes;
        if (monolithic_id.at(static_cast<size_t>(stream_index))) {
          id_bytes = monolithic_id_blocks.at(stream_index).at(block_num);
        } else {
          id_bytes = artifact.require(id_member);
        }
        decompress_id_block_bytes(id_bytes, id_member,
                                  spring::offset_data(id_buffer, buffer_offset),
                                  thread_read_count, false);
      }
    }
  }
}

auto restore_short_cb_prefix(const short_step_state &state,
                             const short_step_spans &spans,
                             uint32_t num_reads_cur_step) -> void {
  const auto &cb_seq_bytes = *state.cb_seq_bytes;
  const auto &cb_qual_bytes = *state.cb_qual_bytes;
  auto &cb_seq_cursor = *state.cb_seq_cursor;
  auto &cb_qual_cursor = *state.cb_qual_cursor;
  const auto cb_prefix_len = state.cb_prefix_len;
  auto &read_lengths_buffer_1 = *state.read_lengths_buffer_1;
  const auto step_reads = spans.reads;
  const auto step_qualities = spans.qualities;

  for (uint32_t i = 0; i < num_reads_cur_step; ++i) {
    if (cb_seq_cursor + cb_prefix_len > cb_seq_bytes.size()) {
      throw std::runtime_error(
          "Corrupt archive: truncated CB prefix sequence stream");
    }
    spring::at(step_reads, i)
        .insert(0, spring::offset_data(cb_seq_bytes, cb_seq_cursor),
                cb_prefix_len);
    cb_seq_cursor += cb_prefix_len;
    read_lengths_buffer_1.at(i) += cb_prefix_len;

    if (!step_qualities.empty()) {
      if (cb_qual_cursor + cb_prefix_len > cb_qual_bytes.size()) {
        throw std::runtime_error(
            "Corrupt archive: truncated CB prefix quality stream");
      }
      spring::at(step_qualities, i)
          .insert(0, spring::offset_data(cb_qual_bytes, cb_qual_cursor),
                  cb_prefix_len);
      cb_qual_cursor += cb_prefix_len;
    }
  }
}

auto restore_short_poly_tail(const short_step_state &state,
                             const short_step_spans &spans,
                             const short_stream_span &stream) -> void {
  auto *const tail_cursor_1 = state.tail_cursor_1;
  auto *const tail_cursor_2 = state.tail_cursor_2;
  const auto step_reads = spans.reads;
  const auto step_qualities = spans.qualities;
  const auto stream_index = stream.stream_index;
  const auto num_reads_cur_step = stream.num_reads_cur_step;

  auto &sparse = state.sparse_tails->at(static_cast<size_t>(stream_index));
  if (sparse.has_value()) {
    for (uint32_t i = 0; i < num_reads_cur_step; ++i) {
      sparse->restore(spring::at(step_reads, i),
                      step_qualities.empty() ? nullptr
                                             : &spring::at(step_qualities, i));
    }
    return;
  }
  memory_cursor &tail_cursor =
      (stream_index == 0) ? *tail_cursor_1 : *tail_cursor_2;
  for (uint32_t i = 0; i < num_reads_cur_step; ++i) {
    const auto tail_info = tail_cursor.read<uint16_t>("tail info");
    std::string tail_qual;
    const uint32_t tail_len = static_cast<uint32_t>(tail_info) >> 1U;
    if (tail_len > 0) {
      tail_qual.resize(tail_len);
      tail_cursor.read_bytes(tail_qual.data(), tail_len, "tail quality");
    }
    restore_rna_tail(spring::at(step_reads, i),
                     step_qualities.empty() ? nullptr
                                            : &spring::at(step_qualities, i),
                     tail_info, tail_len > 0 ? &tail_qual : nullptr);
  }
}

auto restore_short_atac_adapter(const short_step_state &state,
                                const short_step_spans &spans,
                                const short_stream_span &stream) -> void {
  auto &adapter_cursor_1 = *state.adapter_cursor_1;
  auto &adapter_cursor_2 = *state.adapter_cursor_2;
  const auto sc_atac_assay = state.sc_atac_assay;
  const auto step_reads = spans.reads;
  const auto step_qualities = spans.qualities;
  const auto stream_index = stream.stream_index;
  const auto num_reads_cur_step = stream.num_reads_cur_step;

  memory_cursor &adapter_cursor =
      (stream_index == 0) ? engaged_cursor(adapter_cursor_1, "atac adapter 1")
                          : engaged_cursor(adapter_cursor_2, "atac adapter 2");
  for (uint32_t i = 0; i < num_reads_cur_step; ++i) {
    const auto adapter_info = adapter_cursor.read<uint8_t>("adapter info");
    std::string adapter_qual;
    const uint32_t strip_len = static_cast<uint32_t>(adapter_info) >> 1U;
    if (strip_len > 0) {
      adapter_qual.resize(strip_len);
      adapter_cursor.read_bytes(adapter_qual.data(), strip_len,
                                "adapter quality");
    }
    std::string *adapter_quality =
        step_qualities.empty() ? nullptr : &spring::at(step_qualities, i);
    if (sc_atac_assay) {
      restore_sc_atac_adapter_tail(spring::at(step_reads, i), adapter_quality,
                                   adapter_info,
                                   strip_len > 0 ? &adapter_qual : nullptr);
    } else {
      restore_atac_adapter_tail(spring::at(step_reads, i), adapter_quality,
                                adapter_info,
                                strip_len > 0 ? &adapter_qual : nullptr);
    }
  }
}

auto restore_fasta_layout(const decompression_archive_artifact &artifact,
                          const uint32_t num_reads_per_block,
                          const std::span<const std::string> step_reads,
                          FastaLineSegments &step_fasta_layout,
                          const short_step_location &location) -> bool {
  const auto stream_index = location.stream_index;
  const auto num_reads_cur_step = location.num_reads_cur_step;
  const auto num_blocks_in_step = location.num_blocks_in_step;
  const auto num_blocks_done = location.num_blocks_done;

  bool have_fasta_layout = false;
  const std::string layout_prefix =
      (stream_index == 0) ? "fasta_layout_1." : "fasta_layout_2.";
  step_fasta_layout.assign(num_reads_cur_step, {});
  for (int thread_id_int = 0; thread_id_int < num_blocks_in_step;
       ++thread_id_int) {
    const auto thread_id = static_cast<uint64_t>(thread_id_int);
    if (thread_id * num_reads_per_block >= num_reads_cur_step) {
      continue;
    }
    const uint32_t thread_read_count = compute_thread_read_count(
        num_reads_cur_step, num_reads_per_block, thread_id);
    const uint32_t block_num =
        num_blocks_done + static_cast<uint32_t>(thread_id);
    const uint64_t buffer_offset = thread_id * num_reads_per_block;
    const std::string layout_member = layout_prefix + std::to_string(block_num);
    if (!artifact.contains(layout_member)) {
      // A block without a stored layout used the default one line per record;
      // spell that out so empty records are not mistaken for "zero lines".
      for (uint32_t i = 0; i < thread_read_count; ++i) {
        const auto read_size = static_cast<uint32_t>(
            spring::at(step_reads, static_cast<size_t>(buffer_offset + i))
                .size());
        step_fasta_layout.at(static_cast<size_t>(buffer_offset + i)) =
            std::vector<uint32_t>(1, read_size);
      }
      continue;
    }
    const std::string &compressed_layout = artifact.require(layout_member);
    const std::vector<char> layout_bytes = bsc_decompress_bytes(
        std::vector<char>(compressed_layout.begin(), compressed_layout.end()));
    FastaLineSegments block_layout;
    decode_fasta_layout_block_bytes(
        std::string_view(layout_bytes.data(), layout_bytes.size()),
        block_layout, thread_read_count);
    for (uint32_t i = 0; i < thread_read_count; ++i) {
      step_fasta_layout.at(static_cast<size_t>(buffer_offset + i)) =
          std::move(block_layout.at(i));
    }
    have_fasta_layout = true;
  }
  return have_fasta_layout;
}

auto finish_short_step(const short_step_state &state, DecompressionSink &sink,
                       const short_step_location &location) -> void {
  const auto &cp = *state.cp;
  auto &read_buffer_1 = *state.read_buffer_1;
  auto &read_buffer_2 = *state.read_buffer_2;
  auto &quality_buffer = *state.quality_buffer;
  auto &id_buffer = *state.id_buffer;
  const auto preserve_quality = state.preserve_quality;
  const auto paired_end = state.paired_end;
  const auto index_id_suffix_reconstructed =
      state.index_id_suffix_reconstructed;
  const auto cb_prefix_stripped = state.cb_prefix_stripped;
  const auto poly_at_stripped = state.poly_at_stripped;
  const auto atac_adapter_stripped = state.atac_adapter_stripped;
  const auto stream_index = location.stream_index;
  const auto num_reads_cur_step = location.num_reads_cur_step;
  const auto num_blocks_in_step = location.num_blocks_in_step;
  const auto num_blocks_done = location.num_blocks_done;

  const std::span<std::string> step_reads =
      stream_index == 0 ? std::span<std::string>(read_buffer_1)
                        : std::span<std::string>(read_buffer_2);
  const std::span<std::string> step_qualities =
      preserve_quality ? std::span<std::string>(quality_buffer)
                       : std::span<std::string>();
  std::string *read_buffer_ptr = step_reads.data();
  const std::string *quality_buffer_ptr =
      step_qualities.empty() ? nullptr : step_qualities.data();

  if (index_id_suffix_reconstructed && stream_index == 0) {
    for (uint32_t i = 0; i < num_reads_cur_step; ++i) {
      append_grouped_sc_rna_index_suffix_to_id(
          id_buffer.at(i), read_buffer_1.at(i),
          paired_end ? &read_buffer_2.at(i) : nullptr);
    }
  }

  if (cb_prefix_stripped && stream_index == 0) {
    restore_short_cb_prefix(state,
                            short_step_spans{
                                .reads = step_reads,
                                .qualities = step_qualities,
                            },
                            num_reads_cur_step);
  }

  if (poly_at_stripped) {
    restore_short_poly_tail(state,
                            short_step_spans{
                                .reads = step_reads,
                                .qualities = step_qualities,
                            },
                            short_stream_span{
                                .stream_index = stream_index,
                                .num_reads_cur_step = num_reads_cur_step,
                            });
  }

  if (atac_adapter_stripped) {
    restore_short_atac_adapter(state,
                               short_step_spans{
                                   .reads = step_reads,
                                   .qualities = step_qualities,
                               },
                               short_stream_span{
                                   .stream_index = stream_index,
                                   .num_reads_cur_step = num_reads_cur_step,
                               });
  }

  FastaLineSegments step_fasta_layout;
  bool have_fasta_layout = false;
  if (cp.encoding.fasta_mode && cp.encoding.preserve_order &&
      !cp.read_info.legacy_spring) {
    have_fasta_layout =
        restore_fasta_layout(*state.artifact, state.num_reads_per_block,
                             step_reads, step_fasta_layout,
                             short_step_location{
                                 .stream_index = stream_index,
                                 .num_reads_cur_step = num_reads_cur_step,
                                 .num_blocks_in_step = num_blocks_in_step,
                                 .num_blocks_done = num_blocks_done,
                             });
  }
  if (have_fasta_layout) {
    sink.set_fasta_layout_for_next_step(&step_fasta_layout);
  }
  sink.consume_step(id_buffer.data(), stream_index, read_buffer_ptr,
                    num_reads_cur_step, quality_buffer_ptr);
}

auto load_short_side_streams(const short_side_stream_request &request,
                             const short_side_stream_targets &targets) -> void {
  const auto &artifact = *request.artifact;
  const auto &cp = *request.cp;
  const auto &input_id_paths = *request.input_id_paths;
  const auto preserve_id = request.preserve_id;
  const auto paired_end = request.paired_end;
  const auto paired_id_match = request.paired_id_match;
  const auto preserve_quality = request.preserve_quality;
  const auto poly_at_stripped = request.poly_at_stripped;
  const auto atac_adapter_stripped = request.atac_adapter_stripped;
  const auto cb_prefix_stripped = request.cb_prefix_stripped;
  const auto num_reads = request.num_reads;
  const auto num_reads_per_block = request.num_reads_per_block;
  auto &monolithic_id_blocks = *targets.monolithic_id_blocks;
  auto &monolithic_id = *targets.monolithic_id;
  auto &tail_bytes_1 = *targets.tail_bytes_1;
  auto &tail_bytes_2 = *targets.tail_bytes_2;
  auto &tail_cursor_1 = *targets.tail_cursor_1;
  auto &tail_cursor_2 = *targets.tail_cursor_2;
  auto &tail_cursor_storage_1 = *targets.tail_cursor_storage_1;
  auto &tail_cursor_storage_2 = *targets.tail_cursor_storage_2;
  auto &adapter_bytes_1 = *targets.adapter_bytes_1;
  auto &adapter_bytes_2 = *targets.adapter_bytes_2;
  auto &adapter_cursor_1 = *targets.adapter_cursor_1;
  auto &adapter_cursor_2 = *targets.adapter_cursor_2;
  auto &cb_seq_bytes = *targets.cb_seq_bytes;
  auto &cb_qual_bytes = *targets.cb_qual_bytes;

  if (preserve_id) {
    const uint32_t file_read_count = paired_end ? (num_reads / 2) : num_reads;
    monolithic_id_blocks.at(0) = slice_monolithic_id_blocks(
        artifact, input_id_paths.at(0) + ".bsc", cp.read_info.file_len_id_thr,
        file_read_count, num_reads_per_block);
    monolithic_id.at(0) = !monolithic_id_blocks.at(0).empty();
    if (paired_end && !paired_id_match) {
      monolithic_id_blocks.at(1) = slice_monolithic_id_blocks(
          artifact, input_id_paths.at(1) + ".bsc", cp.read_info.file_len_id_thr,
          file_read_count, num_reads_per_block);
      monolithic_id.at(1) = !monolithic_id_blocks.at(1).empty();
    }
  }

  if (poly_at_stripped && !request.sparse_poly_at) {
    tail_bytes_1 = archive_member_bytes(artifact, "tail_1.bin");
    tail_cursor_storage_1.emplace(tail_bytes_1);
    tail_cursor_1 = &*tail_cursor_storage_1;
    if (paired_end) {
      tail_bytes_2 = archive_member_bytes(artifact, "tail_2.bin");
      tail_cursor_storage_2.emplace(tail_bytes_2);
      tail_cursor_2 = &*tail_cursor_storage_2;
    }
  }

  if (atac_adapter_stripped) {
    adapter_bytes_1 =
        decompress_archive_bsc_member(artifact, "atac_adapter_1.bin.bsc");
    adapter_cursor_1.emplace(adapter_bytes_1);
    if (paired_end) {
      adapter_bytes_2 =
          decompress_archive_bsc_member(artifact, "atac_adapter_2.bin.bsc");
      adapter_cursor_2.emplace(adapter_bytes_2);
    }
  }

  if (cb_prefix_stripped) {
    cb_seq_bytes = decompress_archive_bsc_member(artifact, "cb_prefix.dna.bsc");
    if (preserve_quality) {
      cb_qual_bytes =
          decompress_archive_bsc_member(artifact, "cb_prefix.qual.bsc");
    }
  }
}

auto reconstruct_long_block(const long_step_state &state,
                            const decode_block_position &position) -> void {
  const auto &artifact = *state.artifact;
  const auto &cp = *state.cp;
  const auto &input_read_paths = *state.input_read_paths;
  const auto &input_quality_paths = *state.input_quality_paths;
  const auto &input_id_paths = *state.input_id_paths;
  const auto &input_read_length_paths = *state.input_read_length_paths;
  auto &read_buffer = *state.read_buffer;
  auto &id_buffer = *state.id_buffer;
  auto &quality_buffer = *state.quality_buffer;
  auto &read_lengths_buffer = *state.read_lengths_buffer;
  const auto paired_id_match = state.paired_id_match;
  const auto preserve_id = state.preserve_id;
  const auto preserve_quality = state.preserve_quality;
  const auto paired_id_code = state.paired_id_code;
  const auto num_reads_per_block = state.num_reads_per_block;
  const auto stream_index = position.stream_index;
  const auto num_reads_cur_step = position.num_reads_cur_step;
  const auto num_blocks_done = position.num_blocks_done;
  const auto num_reads_done = position.num_reads_done;
  const auto thread_id = position.thread_id;

  if (thread_id * num_reads_per_block < num_reads_cur_step) {
    const uint32_t thread_read_count = compute_thread_read_count(
        num_reads_cur_step, num_reads_per_block, thread_id);
    const uint64_t buffer_offset = thread_id * num_reads_per_block;
    const uint32_t block_num =
        num_blocks_done + static_cast<uint32_t>(thread_id);

    const std::vector<char> read_length_bytes =
        cp.read_info.legacy_spring
            ? decompress_legacy_archive_bsc_member(
                  artifact,
                  compressed_block_file_path(
                      input_read_length_paths.at(stream_index), block_num))
            : decompress_archive_bsc_member(
                  artifact,
                  compressed_block_file_path(
                      input_read_length_paths.at(stream_index), block_num));
    memory_cursor read_length_cursor(read_length_bytes);
    for (uint32_t read_index = 0; read_index < thread_read_count;
         ++read_index) {
      read_lengths_buffer.at(buffer_offset + read_index) =
          read_length_cursor.read<uint32_t>("read length block");
    }
    read_length_cursor.ensure_exhausted("long-read length stream");

    if (cp.read_info.legacy_spring) {
      const std::string read_member =
          block_file_path(input_read_paths.at(stream_index), block_num);
      decompress_legacy_archive_bsc_str_array_member(
          artifact, read_member,
          spring::offset_data(read_buffer, buffer_offset), thread_read_count,
          spring::offset_data(read_lengths_buffer, buffer_offset));
    } else {
      const std::vector<char> read_bytes = decompress_archive_bsc_member(
          artifact, compressed_block_file_path(
                        input_read_paths.at(stream_index), block_num));
      memory_cursor read_cursor(read_bytes);
      for (uint32_t read_index = 0; read_index < thread_read_count;
           ++read_index) {
        const uint32_t absolute_index =
            static_cast<uint32_t>(buffer_offset) + read_index;
        read_cursor.read_string(read_buffer.at(absolute_index),
                                read_lengths_buffer.at(absolute_index),
                                "long read block");
      }
      read_cursor.ensure_exhausted("long-read sequence stream");
    }

    if (preserve_quality) {
      const std::string quality_member =
          block_file_path(input_quality_paths.at(stream_index), block_num);
      if (cp.read_info.legacy_spring) {
        decompress_legacy_archive_bsc_str_array_member(
            artifact, quality_member,
            spring::offset_data(quality_buffer, buffer_offset),
            thread_read_count,
            spring::offset_data(read_lengths_buffer, buffer_offset));
      } else {
        const std::vector<char> quality_bytes =
            decompress_archive_bsc_member(artifact, quality_member);
        memory_cursor quality_cursor(quality_bytes);
        for (uint32_t read_index = 0; read_index < thread_read_count;
             ++read_index) {
          const uint32_t absolute_index =
              static_cast<uint32_t>(buffer_offset) + read_index;
          quality_cursor.read_string(quality_buffer.at(absolute_index),
                                     read_lengths_buffer.at(absolute_index),
                                     "quality block");
        }
        quality_cursor.ensure_exhausted("long-read quality stream");
      }
    }

    if (cp.encoding.poly_at_stripped) {
      const std::string tail_member = "rna_tail_" +
                                      std::to_string(stream_index + 1) + "." +
                                      std::to_string(block_num) + ".bsc";
      if (artifact.contains(tail_member)) {
        const auto tail_bytes =
            decompress_archive_bsc_member(artifact, tail_member);
        memory_cursor cursor(tail_bytes);
        for (uint32_t read_index = 0; read_index < thread_read_count;
             ++read_index) {
          if ((read_index & 0xffU) == 0) {
            throw_if_interrupted();
          }
          uint32_t tail_length = 0;
          for (unsigned shift = 0; shift < 32; shift += 8) {
            tail_length |= static_cast<uint32_t>(static_cast<uint8_t>(
                               cursor.read_char("RNA tail length")))
                           << shift;
          }
          if (tail_length == 0) {
            continue;
          }
          const char base = cursor.read_char("RNA tail base");
          auto &read = read_buffer.at(buffer_offset + read_index);
          if ((base != 'A' && base != 'T' && base != 'a' && base != 't') ||
              tail_length <= POLY_AT_TAIL_MIN_LEN || read.empty() ||
              read.size() > cp.read_info.max_readlen ||
              tail_length > cp.read_info.max_readlen - read.size() ||
              read.size() > MAX_READ_LEN_LONG ||
              tail_length > MAX_READ_LEN_LONG - read.size()) {
            throw std::runtime_error(
                "Corrupt archive: invalid long-read RNA tail");
          }
          if (preserve_quality) {
            std::string tail_quality;
            cursor.read_string(tail_quality, tail_length, "RNA tail quality");
            quality_buffer.at(buffer_offset + read_index).append(tail_quality);
          }
          read.append(tail_length, base);
        }
        cursor.ensure_exhausted("long-read RNA tail stream");
      }
    }

    if (!preserve_id) {
      for (auto i = static_cast<uint32_t>(buffer_offset);
           i < buffer_offset + thread_read_count; ++i) {
        std::string read_id;
        read_id.reserve(32);
        read_id.push_back('@');
        read_id.append(std::to_string(num_reads_done + i + 1));
        read_id.push_back('/');
        read_id.append(std::to_string(stream_index + 1));
        id_buffer.at(i) = std::move(read_id);
      }
    } else if (stream_index == 1 && paired_id_match) {
      for (auto i = static_cast<uint32_t>(buffer_offset);
           i < buffer_offset + thread_read_count; ++i) {
        modify_id(id_buffer.at(i), paired_id_code);
      }
    } else {
      const std::string raw_member =
          block_file_path(input_id_paths.at(stream_index), block_num);
      const std::string compressed_member = raw_member + ".bsc";
      if (cp.read_info.legacy_spring) {
        decompress_legacy_archive_id_member(
            artifact, raw_member, spring::offset_data(id_buffer, buffer_offset),
            thread_read_count);
      } else if (artifact.contains(compressed_member)) {
        decompress_id_block_bytes(artifact.require(compressed_member),
                                  compressed_member,
                                  spring::offset_data(id_buffer, buffer_offset),
                                  thread_read_count, false);
      } else {
        decompress_id_block_bytes(artifact.require(raw_member), raw_member,
                                  spring::offset_data(id_buffer, buffer_offset),
                                  thread_read_count, true);
      }
    }
  }
}

auto ensure_short_streams_consumed(const short_step_state &state) -> void {
  const auto cb_prefix_stripped = state.cb_prefix_stripped;
  const auto preserve_quality = state.preserve_quality;
  const auto poly_at_stripped = state.poly_at_stripped;
  const auto atac_adapter_stripped = state.atac_adapter_stripped;
  const auto &cb_seq_bytes = *state.cb_seq_bytes;
  const auto &cb_qual_bytes = *state.cb_qual_bytes;
  const auto &cb_seq_cursor = *state.cb_seq_cursor;
  const auto &cb_qual_cursor = *state.cb_qual_cursor;
  const auto *const tail_cursor_1 = state.tail_cursor_1;
  const auto *const tail_cursor_2 = state.tail_cursor_2;
  auto &adapter_cursor_1 = *state.adapter_cursor_1;
  auto &adapter_cursor_2 = *state.adapter_cursor_2;

  if (cb_prefix_stripped) {
    if (cb_seq_cursor != cb_seq_bytes.size()) {
      throw std::runtime_error(
          "Corrupt archive: trailing CB prefix sequence bytes remain");
    }
    if (preserve_quality && cb_qual_cursor != cb_qual_bytes.size()) {
      throw std::runtime_error(
          "Corrupt archive: trailing CB prefix quality bytes remain");
    }
  }
  if (poly_at_stripped) {
    for (const auto &sparse : *state.sparse_tails) {
      if (sparse.has_value()) {
        sparse->ensure_exhausted();
      }
    }
    if (tail_cursor_1 != nullptr) {
      tail_cursor_1->ensure_exhausted("tail_1 stream");
    }
    if (tail_cursor_2 != nullptr) {
      tail_cursor_2->ensure_exhausted("tail_2 stream");
    }
  }
  if (atac_adapter_stripped) {
    if (adapter_cursor_1.has_value()) {
      adapter_cursor_1->ensure_exhausted("atac_adapter_1 stream");
    }
    if (adapter_cursor_2.has_value()) {
      adapter_cursor_2->ensure_exhausted("atac_adapter_2 stream");
    }
  }
}

struct sparse_tail_streams {
  std::array<std::vector<char>, 2> bytes;
  std::array<std::optional<SparseRnaTailReader>, 2> readers;
  bool active = false;
  bool full_quality = false;
};

auto load_sparse_tail_streams(const decompression_archive_artifact &artifact,
                              const compression_params &cp)
    -> sparse_tail_streams {
  const bool raw_sparse_1 = artifact.contains("tail_sparse_1.bin");
  const bool raw_sparse_2 = artifact.contains("tail_sparse_2.bin");
  const bool inferred_1 = artifact.contains("tail_inferred_1.bin.bsc");
  const bool inferred_2 = artifact.contains("tail_inferred_2.bin.bsc");
  sparse_tail_streams result;
  const bool compressed_sparse_1 = artifact.contains("tail_sparse_1.bin.bsc");
  result.full_quality = compressed_sparse_1 || inferred_1;
  const bool compressed_sparse_2 = artifact.contains("tail_sparse_2.bin.bsc");
  result.active = raw_sparse_1 || result.full_quality;
  if (((raw_sparse_1 || raw_sparse_2) &&
       (compressed_sparse_1 || compressed_sparse_2 || inferred_1 ||
        inferred_2)) ||
      ((inferred_1 || inferred_2) &&
       (compressed_sparse_1 || compressed_sparse_2))) {
    throw std::runtime_error("Mixed sparse RNA tail archive formats");
  }
  if (result.active &&
      (!cp.encoding.poly_at_stripped ||
       cp.read_info.archive_format_version < ARCHIVE_FORMAT_VERSION_V3 ||
       artifact.contains("tail_1.bin") || artifact.contains("tail_2.bin"))) {
    throw std::runtime_error("Invalid sparse RNA tail archive metadata");
  }
  if ((!raw_sparse_1 && raw_sparse_2) ||
      (!compressed_sparse_1 && compressed_sparse_2) ||
      (!inferred_1 && inferred_2)) {
    throw std::runtime_error("Missing first sparse RNA tail stream");
  }
  if (!result.active) {
    return result;
  }
  const bool paired_end = cp.encoding.paired_end;
  if (!paired_end && (raw_sparse_2 || compressed_sparse_2 || inferred_2)) {
    throw std::runtime_error("Unexpected second sparse RNA tail stream");
  }
  const uint32_t file_read_count =
      paired_end ? cp.read_info.num_reads / 2 : cp.read_info.num_reads;
  for (int stream = 0; stream < (paired_end ? 2 : 1); ++stream) {
    const auto index = static_cast<size_t>(stream);
    const std::string name =
        std::string(inferred_1 ? "tail_inferred_" : "tail_sparse_") +
        std::to_string(stream + 1) + ".bin" +
        (result.full_quality ? ".bsc" : "");
    if (result.full_quality) {
      result.bytes.at(index) = decompress_archive_bsc_member(artifact, name);
      const auto &bytes = result.bytes.at(index);
      if (inferred_1) {
        const uint32_t prefix = stream == 0 && cp.encoding.cb_prefix_stripped
                                    ? cp.encoding.cb_prefix_len
                                    : 0U;
        result.readers.at(index).emplace(
            std::string_view(bytes.data(), bytes.size()), file_read_count,
            cp.encoding.preserve_quality, prefix);
      } else {
        result.readers.at(index).emplace(
            std::string_view(bytes.data(), bytes.size()), file_read_count,
            cp.encoding.preserve_quality, true);
      }
    } else {
      result.readers.at(index).emplace(artifact.require(name), file_read_count,
                                       cp.encoding.preserve_quality);
    }
  }
  return result;
}

} // namespace

void decompress_short(const decompression_archive_artifact &artifact,
                      DecompressionSink &sink, const compression_params &cp,
                      const int decoding_thread_count) {
  SPRING_LOG_DEBUG(
      "decompress_short start: scratch_dir=" + artifact.scratch_dir +
      ", num_reads=" + std::to_string(cp.read_info.num_reads) +
      ", paired_end=" + std::string(cp.encoding.paired_end ? "true" : "false") +
      ", preserve_order=" +
      std::string(cp.encoding.preserve_order ? "true" : "false") +
      ", preserve_id=" +
      std::string(cp.encoding.preserve_id ? "true" : "false") +
      ", preserve_quality=" +
      std::string(cp.encoding.preserve_quality ? "true" : "false"));

  const std::string file_seq = "read_seq.bin";
  const std::string file_flag = "read_flag.txt";
  const std::string file_pos = "read_pos.bin";
  const std::string file_pos_pair = "read_pos_pair.bin";
  const std::string file_rc = "read_rev.txt";
  const std::string file_rc_pair = "read_rev_pair.txt";
  const std::string file_readlength = "read_lengths.bin";
  const std::string file_unaligned = "read_unaligned.txt";
  const std::string file_noise = "read_noise.txt";
  const std::string file_noisepos = "read_noisepos.bin";
  const std::array<std::string, 2> input_quality_paths = {
      "quality_1",
      "quality_2",
  };
  const std::array<std::string, 2> input_id_paths = {"id_1", "id_2"};

  const uint32_t num_reads = cp.read_info.num_reads;
  const uint8_t paired_id_code = cp.read_info.paired_id_code;
  const bool paired_id_match = cp.read_info.paired_id_match;
  const uint32_t num_reads_per_block =
      resolve_num_reads_per_block(cp, /*long_mode=*/false);
  const bool paired_end = cp.encoding.paired_end;
  const bool preserve_id = cp.encoding.preserve_id;
  const bool preserve_quality = cp.encoding.preserve_quality;
  const bool preserve_order = cp.encoding.preserve_order;
  const bool poly_at_stripped = cp.encoding.poly_at_stripped;
  std::optional<RnaSegmentDictionary> rna_segments;
  if (artifact.contains(RNA_SEGMENT_MEMBER)) {
    if (cp.read_info.legacy_spring ||
        cp.read_info.archive_format_version < ARCHIVE_FORMAT_VERSION_V3) {
      throw std::runtime_error("Invalid RNA segment dictionary metadata");
    }
    rna_segments.emplace(
        RnaSegmentDictionary::parse(artifact.require(RNA_SEGMENT_MEMBER)));
  }
  auto sparse_tails = load_sparse_tail_streams(artifact, cp);
  const bool sparse_poly_at = sparse_tails.active;
  const bool full_tail_quality = sparse_tails.full_quality;
  const bool atac_adapter_stripped = cp.encoding.atac_adapter_stripped;
  const bool cb_prefix_stripped = cp.encoding.cb_prefix_stripped;
  const bool index_id_suffix_reconstructed =
      cp.encoding.index_id_suffix_reconstructed;
  const bool sc_atac_assay = cp.read_info.assay == "sc-atac";
  const uint32_t cb_prefix_len = cp.encoding.cb_prefix_len;
  const int archive_encoding_thread_count =
      resolve_archive_encoding_thread_count(cp);
  const int resolved_decoding_thread_count =
      decoding_thread_count > 0 ? decoding_thread_count
                                : archive_encoding_thread_count;

  std::array<std::vector<std::string>, 2> monolithic_id_blocks;
  std::array<bool, 2> monolithic_id = {false, false};

  std::vector<char> tail_bytes_1;
  std::vector<char> tail_bytes_2;
  memory_cursor *tail_cursor_1 = nullptr;
  memory_cursor *tail_cursor_2 = nullptr;
  std::optional<memory_cursor> tail_cursor_storage_1;
  std::optional<memory_cursor> tail_cursor_storage_2;
  std::vector<char> adapter_bytes_1;
  std::vector<char> adapter_bytes_2;
  std::optional<memory_cursor> adapter_cursor_1;
  std::optional<memory_cursor> adapter_cursor_2;

  std::vector<char> cb_seq_bytes;
  std::vector<char> cb_qual_bytes;
  size_t cb_seq_cursor = 0;
  size_t cb_qual_cursor = 0;

  const short_side_stream_request side_request{
      .artifact = &artifact,
      .cp = &cp,
      .input_id_paths = &input_id_paths,
      .preserve_id = preserve_id,
      .paired_end = paired_end,
      .paired_id_match = paired_id_match,
      .preserve_quality = preserve_quality,
      .poly_at_stripped = poly_at_stripped,
      .sparse_poly_at = sparse_poly_at,
      .atac_adapter_stripped = atac_adapter_stripped,
      .cb_prefix_stripped = cb_prefix_stripped,
      .num_reads = num_reads,
      .num_reads_per_block = num_reads_per_block,
  };
  const short_side_stream_targets side_targets{
      .monolithic_id_blocks = &monolithic_id_blocks,
      .monolithic_id = &monolithic_id,
      .tail_bytes_1 = &tail_bytes_1,
      .tail_bytes_2 = &tail_bytes_2,
      .tail_cursor_1 = &tail_cursor_1,
      .tail_cursor_2 = &tail_cursor_2,
      .tail_cursor_storage_1 = &tail_cursor_storage_1,
      .tail_cursor_storage_2 = &tail_cursor_storage_2,
      .adapter_bytes_1 = &adapter_bytes_1,
      .adapter_bytes_2 = &adapter_bytes_2,
      .adapter_cursor_1 = &adapter_cursor_1,
      .adapter_cursor_2 = &adapter_cursor_2,
      .cb_seq_bytes = &cb_seq_bytes,
      .cb_qual_bytes = &cb_qual_bytes,
  };
  load_short_side_streams(side_request, side_targets);

  const uint64_t num_reads_per_step =
      compute_num_reads_per_step(reads_per_step_request{
          .num_reads = num_reads,
          .num_reads_per_block = num_reads_per_block,
          .thread_count = archive_encoding_thread_count,
          .paired_end = paired_end,
      });

  std::vector<std::string> read_buffer_1(
      static_cast<size_t>(num_reads_per_step));
  std::vector<std::string> read_buffer_2;
  if (paired_end) {
    read_buffer_2.resize(static_cast<size_t>(num_reads_per_step));
  }
  std::vector<std::string> id_buffer(static_cast<size_t>(num_reads_per_step));
  std::vector<std::string> quality_buffer;
  if (preserve_quality) {
    quality_buffer.resize(static_cast<size_t>(num_reads_per_step));
  }
  std::vector<uint32_t> read_lengths_buffer_1(
      static_cast<size_t>(num_reads_per_step));
  std::vector<uint32_t> read_lengths_buffer_2;
  if (paired_end) {
    read_lengths_buffer_2.resize(static_cast<size_t>(num_reads_per_step));
  }
  std::array<std::array<char, 256>, 256> decoded_noise_table{};
  set_dec_noise_array(decoded_noise_table);

  const reference_sequence_store seq(artifact, file_seq,
                                     archive_encoding_thread_count,
                                     resolved_decoding_thread_count, cp);

  short_step_state step_state{
      .artifact = &artifact,
      .cp = &cp,
      .seq = &seq,
      .decoded_noise_table = &decoded_noise_table,
      .file_flag = &file_flag,
      .file_noise = &file_noise,
      .file_noisepos = &file_noisepos,
      .file_pos = &file_pos,
      .file_rc = &file_rc,
      .file_unaligned = &file_unaligned,
      .rna_segments = rna_segments.has_value() ? &*rna_segments : nullptr,
      .file_readlength = &file_readlength,
      .file_pos_pair = &file_pos_pair,
      .file_rc_pair = &file_rc_pair,
      .input_quality_paths = &input_quality_paths,
      .input_id_paths = &input_id_paths,
      .monolithic_id_blocks = &monolithic_id_blocks,
      .monolithic_id = &monolithic_id,
      .read_lengths_buffer_1 = &read_lengths_buffer_1,
      .read_lengths_buffer_2 = &read_lengths_buffer_2,
      .read_buffer_1 = &read_buffer_1,
      .read_buffer_2 = &read_buffer_2,
      .quality_buffer = &quality_buffer,
      .id_buffer = &id_buffer,
      .cb_seq_bytes = &cb_seq_bytes,
      .cb_qual_bytes = &cb_qual_bytes,
      .cb_seq_cursor = &cb_seq_cursor,
      .cb_qual_cursor = &cb_qual_cursor,
      .tail_cursor_1 = tail_cursor_1,
      .tail_cursor_2 = tail_cursor_2,
      .sparse_tails = &sparse_tails.readers,
      .adapter_cursor_1 = &adapter_cursor_1,
      .adapter_cursor_2 = &adapter_cursor_2,
      .paired_end = paired_end,
      .preserve_order = preserve_order,
      .preserve_quality = preserve_quality,
      .preserve_id = preserve_id,
      .paired_id_match = paired_id_match,
      .index_id_suffix_reconstructed = index_id_suffix_reconstructed,
      .cb_prefix_stripped = cb_prefix_stripped,
      .poly_at_stripped = poly_at_stripped,
      .full_tail_quality = full_tail_quality,
      .atac_adapter_stripped = atac_adapter_stripped,
      .sc_atac_assay = sc_atac_assay,
      .paired_id_code = paired_id_code,
      .cb_prefix_len = cb_prefix_len,
      .num_reads_per_block = num_reads_per_block,
  };

  uint32_t num_blocks_done = 0;
  uint32_t num_reads_done = 0;
  for (;;) {
    throw_if_interrupted();
    const uint32_t num_reads_cur_step =
        compute_num_reads_cur_step(current_step_request{
            .num_reads = num_reads,
            .num_reads_done = num_reads_done,
            .num_reads_per_step = num_reads_per_step,
            .paired_end = paired_end,
        });
    if (num_reads_cur_step == 0) {
      break;
    }
    SPRING_LOG_DEBUG(make_decompress_step_log_message(
        "decompress_short step: num_reads_done=", num_reads_done,
        num_reads_cur_step, num_blocks_done));

    for (int stream_index = 0; stream_index < 2; ++stream_index) {
      if (stream_index == 1 && !paired_end) {
        continue;
      }

      std::exception_ptr captured_exception;
      const int num_blocks_in_step =
          static_cast<int>((static_cast<uint64_t>(num_reads_cur_step) +
                            num_reads_per_block - 1) /
                           num_reads_per_block);
      std::mutex error_mutex;
      parallel_for(
          0, num_blocks_in_step, resolved_decoding_thread_count,
          [&](int64_t thread_id_int) -> void {
            try {
              reconstruct_short_block(
                  step_state,
                  decode_block_position{
                      .stream_index = stream_index,
                      .num_reads_cur_step = num_reads_cur_step,
                      .num_blocks_done = num_blocks_done,
                      .num_reads_done = num_reads_done,
                      .thread_id = static_cast<uint64_t>(thread_id_int),
                  });
            } catch (...) {
              std::scoped_lock const lock(error_mutex);
              if (!captured_exception) {
                captured_exception = std::current_exception();
              }
            }
          });

      if (captured_exception) {
        std::rethrow_exception(captured_exception);
      }

      finish_short_step(step_state, sink,
                        short_step_location{
                            .stream_index = stream_index,
                            .num_reads_cur_step = num_reads_cur_step,
                            .num_blocks_in_step = num_blocks_in_step,
                            .num_blocks_done = num_blocks_done,
                        });
    }

    num_reads_done += num_reads_cur_step;
    update_decompress_progress(decompress_progress_point{
        .reads_done = num_reads_done,
        .reads_total = num_reads,
        .paired_end = paired_end,
    });
    num_blocks_done += archive_encoding_thread_count;
  }

  ensure_short_streams_consumed(step_state);
  SPRING_LOG_DEBUG("decompress_short complete: total_reads_done=" +
                   std::to_string(num_reads_done));
}

void decompress_long(const decompression_archive_artifact &artifact,
                     DecompressionSink &sink, const compression_params &cp,
                     const int decoding_thread_count) {
  SPRING_LOG_DEBUG(
      "decompress_long start: scratch_dir=" + artifact.scratch_dir +
      ", num_reads=" + std::to_string(cp.read_info.num_reads) +
      ", paired_end=" + std::string(cp.encoding.paired_end ? "true" : "false") +
      ", preserve_id=" +
      std::string(cp.encoding.preserve_id ? "true" : "false") +
      ", preserve_quality=" +
      std::string(cp.encoding.preserve_quality ? "true" : "false"));

  const std::array<std::string, 2> input_read_paths = {"read_1", "read_2"};
  const std::array<std::string, 2> input_quality_paths = {
      "quality_1",
      "quality_2",
  };
  const std::array<std::string, 2> input_id_paths = {"id_1", "id_2"};
  const std::array<std::string, 2> input_read_length_paths = {
      "readlength_1",
      "readlength_2",
  };

  const uint32_t num_reads = cp.read_info.num_reads;
  const uint8_t paired_id_code = cp.read_info.paired_id_code;
  const bool paired_id_match = cp.read_info.paired_id_match;
  const uint32_t num_reads_per_block =
      resolve_num_reads_per_block(cp, /*long_mode=*/true);
  const bool paired_end = cp.encoding.paired_end;
  const bool preserve_id = cp.encoding.preserve_id;
  const bool preserve_quality = cp.encoding.preserve_quality;
  const int archive_encoding_thread_count =
      resolve_archive_encoding_thread_count(cp);
  const int resolved_decoding_thread_count =
      decoding_thread_count > 0 ? decoding_thread_count
                                : archive_encoding_thread_count;

  const uint64_t num_reads_per_step =
      compute_num_reads_per_step(reads_per_step_request{
          .num_reads = num_reads,
          .num_reads_per_block = num_reads_per_block,
          .thread_count = archive_encoding_thread_count,
          .paired_end = paired_end,
      });

  std::vector<std::string> read_buffer(static_cast<size_t>(num_reads_per_step));
  std::vector<std::string> id_buffer(static_cast<size_t>(num_reads_per_step));
  std::vector<std::string> quality_buffer;
  if (preserve_quality) {
    quality_buffer.resize(static_cast<size_t>(num_reads_per_step));
  }
  std::vector<uint32_t> read_lengths_buffer(
      static_cast<size_t>(num_reads_per_step));

  long_step_state long_state{
      .artifact = &artifact,
      .cp = &cp,
      .input_read_paths = &input_read_paths,
      .input_quality_paths = &input_quality_paths,
      .input_id_paths = &input_id_paths,
      .input_read_length_paths = &input_read_length_paths,
      .read_buffer = &read_buffer,
      .id_buffer = &id_buffer,
      .quality_buffer = &quality_buffer,
      .read_lengths_buffer = &read_lengths_buffer,
      .paired_id_match = paired_id_match,
      .preserve_id = preserve_id,
      .preserve_quality = preserve_quality,
      .paired_id_code = paired_id_code,
      .num_reads_per_block = num_reads_per_block,
  };

  uint32_t num_blocks_done = 0;
  uint32_t num_reads_done = 0;
  for (;;) {
    throw_if_interrupted();
    const uint32_t num_reads_cur_step =
        compute_num_reads_cur_step(current_step_request{
            .num_reads = num_reads,
            .num_reads_done = num_reads_done,
            .num_reads_per_step = num_reads_per_step,
            .paired_end = paired_end,
        });
    if (num_reads_cur_step == 0) {
      break;
    }
    SPRING_LOG_DEBUG(make_decompress_step_log_message(
        "decompress_long step: num_reads_done=", num_reads_done,
        num_reads_cur_step, num_blocks_done));

    for (int stream_index = 0; stream_index < 2; ++stream_index) {
      if (stream_index == 1 && !paired_end) {
        continue;
      }

      std::exception_ptr captured_exception;
      const int num_blocks_in_step =
          static_cast<int>((static_cast<uint64_t>(num_reads_cur_step) +
                            num_reads_per_block - 1) /
                           num_reads_per_block);
      std::mutex error_mutex;
      parallel_for(
          0, num_blocks_in_step, resolved_decoding_thread_count,
          [&](int64_t thread_id_int) -> void {
            try {
              reconstruct_long_block(
                  long_state,
                  decode_block_position{
                      .stream_index = stream_index,
                      .num_reads_cur_step = num_reads_cur_step,
                      .num_blocks_done = num_blocks_done,
                      .num_reads_done = num_reads_done,
                      .thread_id = static_cast<uint64_t>(thread_id_int),
                  });
            } catch (...) {
              std::scoped_lock const lock(error_mutex);
              if (!captured_exception) {
                captured_exception = std::current_exception();
              }
            }
          });

      if (captured_exception) {
        std::rethrow_exception(captured_exception);
      }

      FastaLineSegments step_fasta_layout;
      if (cp.encoding.fasta_mode && cp.encoding.preserve_order &&
          !cp.read_info.legacy_spring &&
          restore_fasta_layout(artifact, num_reads_per_block,
                               std::span<const std::string>(read_buffer),
                               step_fasta_layout,
                               short_step_location{
                                   .stream_index = stream_index,
                                   .num_reads_cur_step = num_reads_cur_step,
                                   .num_blocks_in_step = num_blocks_in_step,
                                   .num_blocks_done = num_blocks_done,
                               })) {
        sink.set_fasta_layout_for_next_step(&step_fasta_layout);
      }
      sink.consume_step(id_buffer.data(), stream_index, read_buffer.data(),
                        num_reads_cur_step,
                        preserve_quality ? quality_buffer.data() : nullptr);
    }

    num_reads_done += num_reads_cur_step;
    update_decompress_progress(decompress_progress_point{
        .reads_done = num_reads_done,
        .reads_total = num_reads,
        .paired_end = paired_end,
    });
    num_blocks_done += archive_encoding_thread_count;
  }

  SPRING_LOG_DEBUG("decompress_long complete: total_reads_done=" +
                   std::to_string(num_reads_done));
}

} // namespace spring
