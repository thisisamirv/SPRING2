// Implements the templated read reordering stage that builds aligned and
// singleton artifacts for downstream encoding.

#ifndef SPRING_READ_REORDERING_IMPL_H_
#define SPRING_READ_REORDERING_IMPL_H_

#include "bitset_dictionary.h"
#include "bounded_access.h"
#include "core_utils.h"
#include "dna_utils.h"
#include "environment.h"
#include "hamming_bitset.h"
#include "params.h"
#include "progress.h"
#include "raii.h"
#include "read_reordering.h"
#include "reorder_chunk_config.h"
#include "reorder_secondary_index.h"
#include "reorder_shift_config.h"
#include "resource/disk_manager.h"
#include "stream_modes.h"
#include "thread_pool.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <list>
#include <memory>
#include <mutex>
#include <numeric>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace spring {

inline constexpr size_t kDnaBitsPerBase = 2;
inline constexpr int kDnaWordBits = 64;
inline constexpr uint8_t kDnaCodeT = 3;
inline constexpr uint32_t kSearchProgressWindow = 100000;
inline constexpr int kReorderDictionaryReferenceLength = 100;
inline constexpr int kSecondsPerMinute = 60;
inline constexpr double kMillisecondsPerSecond = 1000.0;

template <size_t bitset_size> struct reorder_reference_bits {
  std::reference_wrapper<std::bitset<bitset_size>> forward;
  std::reference_wrapper<std::bitset<bitset_size>> reverse;
};

template <size_t bitset_size> struct reorder_global {
  // Shared kernel state is intentionally populated and read as an aggregate.
  uint32_t numreads{0};
  std::array<uint32_t, 2> numreads_array{0, 0};

  int maxshift{0}, shift_step{1}, num_thr{0}, max_readlen;
  int numdict{NUM_DICT_REORDER};

  bool paired_end{false};
  uint64_t available_memory_bytes{0};
  std::bitset<bitset_size> mask64;
  std::bitset<bitset_size> mask_lsb;
  std::array<char, 2> depleted_base_by_stream{'N', 'N'};
  // 256 entries so any uint8_t DNA index is in-bounds; chartobitset uppercases
  // and rejects non-ACGTN before indexing.
  std::vector<std::array<std::bitset<bitset_size>, 256>> basemask;
  std::vector<std::bitset<bitset_size> *> basemask_ptrs;
  [[nodiscard]] auto depleted_base_for_read(uint32_t read_id) const -> char {
    return read_id < numreads_array.at(0) ? depleted_base_by_stream.at(0)
                                          : depleted_base_by_stream.at(1);
  }
  explicit reorder_global(int max_readlen_param)
      : max_readlen(max_readlen_param) {
    mask_lsb.reset();
    for (int i = 0; i < max_readlen_param * 2; i += 2) {
      mask_lsb.set(static_cast<size_t>(i));
    }
    basemask.resize(static_cast<size_t>(max_readlen_param));
    basemask_ptrs.resize(static_cast<size_t>(max_readlen_param));
    for (int i = 0; i < max_readlen_param; i++) {
      basemask_ptrs.at(static_cast<size_t>(i)) =
          basemask.at(static_cast<size_t>(i)).data();
    }
  }
  reorder_global(const reorder_global &) = delete;
  auto operator=(const reorder_global &) -> reorder_global & = delete;
  reorder_global(reorder_global &&) = delete;
  auto operator=(reorder_global &&) -> reorder_global & = delete;
  ~reorder_global() = default;
};

namespace detail {

template <size_t bitset_size>
inline void validate_packed_read_length(uint16_t read_length) {
  if (static_cast<size_t>(read_length) * kDnaBitsPerBase > bitset_size) {
    throw std::runtime_error("Clean read length exceeds bitset capacity.");
  }
}

template <typename T>
inline void append_binary(std::string &buffer, const T &value) {
  const auto bytes = std::bit_cast<std::array<char, sizeof(T)>>(value);
  buffer.append(bytes.data(), bytes.size());
}

inline void append_encoded_read(std::string &buffer, const char *read_chars,
                                const uint32_t read_length) {
  append_binary(buffer, read_length);
  buffer.append(read_chars, read_length);
}

} // namespace detail

inline void
initialize_reorder_dict_ranges(std::array<bbhashdict, NUM_DICT_REORDER> &dict,
                               const int max_readlen) {
  // Ultra-short reads make the half-window formulas invert (start > end) or
  // produce end=-1; fall back to the full read span.
  if (max_readlen < 2) {
    const int end = std::max(max_readlen - 1, 0);
    dict.at(0).start = 0;
    dict.at(0).end = end;
    dict.at(1).start = 0;
    dict.at(1).end = end;
    return;
  }
  dict.at(0).start =
      max_readlen > kReorderDictionaryReferenceLength
          ? (max_readlen / 2) - 32
          : (max_readlen / 2) -
                (max_readlen * 32 / kReorderDictionaryReferenceLength);
  dict.at(0).end = (max_readlen / 2) - 1;
  dict.at(1).start = max_readlen / 2;
  dict.at(1).end =
      max_readlen > kReorderDictionaryReferenceLength
          ? (max_readlen / 2) - 1 + 32
          : (max_readlen / 2) - 1 +
                (max_readlen * 32 / kReorderDictionaryReferenceLength);
  // max_readlen 2–3 can still invert the short-read formula; clamp windows.
  if (dict.at(0).start > dict.at(0).end) {
    dict.at(0).start = 0;
    dict.at(0).end = (max_readlen / 2) - 1;
  }
  if (dict.at(1).start > dict.at(1).end) {
    dict.at(1).start = max_readlen / 2;
    dict.at(1).end = max_readlen - 1;
  }
}

template <size_t bitset_size>
void bitsettostring(std::bitset<bitset_size> encoded_bases, char *read_chars,
                    const uint16_t readlen,
                    const reorder_global<bitset_size> &reorder_state) {
  const std::span<char> read_chars_view(read_chars,
                                        static_cast<size_t>(readlen) + 1);
  static constexpr std::array<char, 4> reverse_base_lookup = {
      'A',
      'G',
      'C',
      'T',
  };
  std::uint64_t packed_bases = 0;
  for (int block_index = 0; block_index < (2 * readlen / 64) + 1;
       block_index++) {
    packed_bases = (encoded_bases & reorder_state.mask64).to_ullong();
    encoded_bases >>= 64;
    for (int read_index = 32 * block_index;
         read_index < (32 * block_index) + 32 &&
         std::cmp_less(read_index, readlen);
         read_index++) {
      spring::at(read_chars_view, read_index) =
          reverse_base_lookup.at(packed_bases % 4);
      packed_bases /= 4;
    }
  }
  spring::at(read_chars_view, readlen) = '\0';
}

template <size_t bitset_size>
void setglobalarrays(reorder_global<bitset_size> &reorder_state) {
  for (int i = 0; i < kDnaWordBits; i++) {
    reorder_state.mask64.set(static_cast<size_t>(i));
  }
  constexpr std::array<std::pair<char, uint8_t>, 4> base_codes = {
      {{'A', 0}, {'C', 2}, {'G', 1}, {'T', kDnaCodeT}},
  };
  for (int i = 0; i < reorder_state.max_readlen; i++) {
    for (const auto &[base, code] : base_codes) {
      auto &mask = reorder_state.basemask.at(static_cast<size_t>(i))
                       .at(static_cast<uint8_t>(base));
      for (size_t bit = 0; bit < kDnaBitsPerBase; ++bit) {
        mask.set((kDnaBitsPerBase * static_cast<size_t>(i)) + bit,
                 ((static_cast<unsigned>(code) >> bit) & 1U) != 0);
      }
    }
  }
}

// Forward/reverse sliding updates share reference-length and count invariants.
// NOLINTBEGIN(readability-function-cognitive-complexity)
template <size_t bitset_size>
void updaterefcount(const std::bitset<bitset_size> &current_read,
                    reorder_reference_bits<bitset_size> reference_bits,
                    std::array<std::span<int>, 4> &base_counts,
                    const bool reset_counts, const bool use_reverse_orientation,
                    const int shift, const uint16_t current_read_length,
                    int &reference_length,
                    const reorder_global<bitset_size> &reorder_state) {
  auto &reference_read = reference_bits.forward.get();
  auto &reverse_reference_read = reference_bits.reverse.get();
  static constexpr std::array<char, 4> base_lookup = {'A', 'C', 'T', 'G'};
  auto base_to_index = [](uint8_t encoded_base) {
    return (encoded_base & 0x06U) >> 1U;
  }; // inverse of above
  std::array<char, MAX_READ_LEN + 1> read_chars{};
  std::array<char, MAX_READ_LEN + 1> reverse_chars{};
  char *oriented_read = nullptr;
  bitsettostring<bitset_size>(current_read, read_chars.data(),
                              current_read_length, reorder_state);
  if (!use_reverse_orientation) {
    oriented_read = read_chars.data();
  } else {
    reverse_complement(read_chars.data(), reverse_chars.data(),
                       current_read_length);
    oriented_read = reverse_chars.data();
  }
  const std::span<char> oriented_read_view(
      oriented_read, static_cast<size_t>(reorder_state.max_readlen) + 1);

  if (reset_counts) {
    for (const auto counts : base_counts) {
      std::ranges::fill(counts, 0);
    }
    for (int read_index = 0; std::cmp_less(read_index, current_read_length);
         read_index++) {
      spring::at(base_counts.at(base_to_index(static_cast<uint8_t>(
                     spring::at(oriented_read_view, read_index)))),
                 read_index) = 1;
    }
    reference_length = current_read_length;
  } else {
    if (!use_reverse_orientation) {
      // shift count
      for (int ref_index = 0; ref_index < reference_length - shift;
           ref_index++) {
        for (int base_index = 0; base_index < 4; base_index++) {
          spring::at(base_counts.at(base_index), ref_index) =
              spring::at(base_counts.at(base_index), ref_index + shift);
        }
        if (std::cmp_less(ref_index, current_read_length)) {
          spring::at(base_counts.at(base_to_index(static_cast<uint8_t>(
                         spring::at(oriented_read_view, ref_index)))),
                     ref_index) += 1;
        }
      }

      // for the new positions set count to 1
      for (int ref_index = reference_length - shift;
           std::cmp_less(ref_index, current_read_length); ref_index++) {
        for (int base_index = 0; base_index < 4; base_index++) {
          spring::at(base_counts.at(base_index), ref_index) = 0;
        }
        spring::at(base_counts.at(base_to_index(static_cast<uint8_t>(
                       spring::at(oriented_read_view, ref_index)))),
                   ref_index) = 1;
      }
      reference_length =
          std::max<int>(reference_length - shift, current_read_length);
    } else {
      if (current_read_length - shift >= reference_length) {
        // Moves the counts up by `offset`. Source and destination ranges can
        // overlap, so walk downwards to read every source before it is
        // overwritten.
        for (int ref_index = current_read_length - shift - 1;
             ref_index >= current_read_length - shift - reference_length;
             ref_index--) {
          for (int base_index = 0; base_index < 4; base_index++) {
            spring::at(base_counts.at(base_index), ref_index) = spring::at(
                base_counts.at(base_index),
                ref_index - (current_read_length - shift - reference_length));
          }
          spring::at(base_counts.at(base_to_index(static_cast<uint8_t>(
                         spring::at(oriented_read_view, ref_index)))),
                     ref_index) += 1;
        }
        for (int ref_index = 0;
             ref_index < current_read_length - shift - reference_length;
             ref_index++) {
          for (int base_index = 0; base_index < 4; base_index++) {
            spring::at(base_counts.at(base_index), ref_index) = 0;
          }
          spring::at(base_counts.at(base_to_index(static_cast<uint8_t>(
                         spring::at(oriented_read_view, ref_index)))),
                     ref_index) = 1;
        }
        for (int ref_index = current_read_length - shift;
             std::cmp_less(ref_index, current_read_length); ref_index++) {
          for (int base_index = 0; base_index < 4; base_index++) {
            spring::at(base_counts.at(base_index), ref_index) = 0;
          }
          spring::at(base_counts.at(base_to_index(static_cast<uint8_t>(
                         spring::at(oriented_read_view, ref_index)))),
                     ref_index) = 1;
        }
        reference_length = current_read_length;
      } else if (reference_length + shift <= reorder_state.max_readlen) {
        for (int ref_index = reference_length - current_read_length + shift;
             ref_index < reference_length; ref_index++) {
          spring::at(
              base_counts.at(base_to_index(static_cast<uint8_t>(
                  spring::at(oriented_read_view,
                             ref_index - (reference_length -
                                          current_read_length + shift))))),
              ref_index) += 1;
        }
        for (int ref_index = reference_length;
             ref_index < reference_length + shift; ref_index++) {
          for (int base_index = 0; base_index < 4; base_index++) {
            spring::at(base_counts.at(base_index), ref_index) = 0;
          }
          spring::at(
              base_counts.at(base_to_index(static_cast<uint8_t>(
                  spring::at(oriented_read_view,
                             ref_index - (reference_length -
                                          current_read_length + shift))))),
              ref_index) = 1;
        }
        reference_length = reference_length + shift;
      } else {
        for (int ref_index = 0; ref_index < reorder_state.max_readlen - shift;
             ref_index++) {
          for (int base_index = 0; base_index < 4; base_index++) {
            spring::at(base_counts.at(base_index), ref_index) =
                spring::at(base_counts.at(base_index),
                           ref_index + (reference_length + shift -
                                        reorder_state.max_readlen));
          }
        }
        for (int ref_index = reorder_state.max_readlen - current_read_length;
             ref_index < reorder_state.max_readlen - shift; ref_index++) {
          spring::at(
              base_counts.at(base_to_index(static_cast<uint8_t>(spring::at(
                  oriented_read_view, ref_index - (reorder_state.max_readlen -
                                                   current_read_length))))),
              ref_index) += 1;
        }
        for (int ref_index = reorder_state.max_readlen - shift;
             ref_index < reorder_state.max_readlen; ref_index++) {
          for (int base_index = 0; base_index < 4; base_index++) {
            spring::at(base_counts.at(base_index), ref_index) = 0;
          }
          spring::at(
              base_counts.at(base_to_index(static_cast<uint8_t>(spring::at(
                  oriented_read_view, ref_index - (reorder_state.max_readlen -
                                                   current_read_length))))),
              ref_index) = 1;
        }
        reference_length = reorder_state.max_readlen;
      }
    }
    for (int ref_index = 0; ref_index < reference_length; ref_index++) {
      int best_base_count = 0;
      int best_base_index = 0;
      for (int base_index = 0; base_index < 4; base_index++) {
        if (spring::at(base_counts.at(base_index), ref_index) >
            best_base_count) {
          best_base_count = spring::at(base_counts.at(base_index), ref_index);
          best_base_index = base_index;
        }
      }
      spring::at(oriented_read_view, ref_index) =
          base_lookup.at(static_cast<size_t>(best_base_index));
    }
  }
  chartobitset<bitset_size>(oriented_read, reference_length, reference_read,
                            reorder_state.basemask_ptrs.data());
  std::array<char, MAX_READ_LEN + 1> reverse_oriented_read{};
  reverse_complement(oriented_read, reverse_oriented_read.data(),
                     reference_length);
  chartobitset<bitset_size>(reverse_oriented_read.data(), reference_length,
                            reverse_reference_read,
                            reorder_state.basemask_ptrs.data());
}
// NOLINTEND(readability-function-cognitive-complexity)

template <size_t bitset_size>
void readDnaFile(std::bitset<bitset_size> *read, uint16_t *read_lengths,
                 const reorder_input_artifact &input_artifact,
                 const reorder_global<bitset_size> &reorder_state) {
  const std::span<std::bitset<bitset_size>> read_view(read,
                                                      reorder_state.numreads);
  const std::span<uint16_t> read_lengths_view(read_lengths,
                                              reorder_state.numreads);
  size_t cursor = 0;
  for (uint32_t i = 0; i < reorder_state.numreads_array.at(0); i++) {
    if (cursor > input_artifact.clean_read_streams.at(0).size() ||
        sizeof(uint16_t) >
            input_artifact.clean_read_streams.at(0).size() - cursor) {
      throw std::runtime_error("Truncated clean read stream for mate 1.");
    }
    std::memcpy(&spring::at(read_lengths_view, i),
                std::span<const char>(input_artifact.clean_read_streams.at(0))
                    .subspan(cursor)
                    .data(),
                sizeof(uint16_t));
    cursor += sizeof(uint16_t);
    detail::validate_packed_read_length<bitset_size>(
        spring::at(read_lengths_view, i));
    uint16_t num_bytes_to_read =
        (static_cast<uint32_t>(spring::at(read_lengths_view, i)) + 4 - 1) / 4;
    if (cursor > input_artifact.clean_read_streams.at(0).size() ||
        num_bytes_to_read >
            input_artifact.clean_read_streams.at(0).size() - cursor) {
      throw std::runtime_error(
          "Truncated encoded clean read payload for mate 1.");
    }
    std::memcpy(byte_ptr(&spring::at(read_view, i)),
                std::span<const char>(input_artifact.clean_read_streams.at(0))
                    .subspan(cursor)
                    .data(),
                num_bytes_to_read);
    cursor += num_bytes_to_read;
  }
  if (reorder_state.paired_end) {
    cursor = 0;
    for (uint32_t i = reorder_state.numreads_array.at(0);
         i < reorder_state.numreads_array.at(0) +
                 reorder_state.numreads_array.at(1);
         i++) {
      if (cursor > input_artifact.clean_read_streams.at(1).size() ||
          sizeof(uint16_t) >
              input_artifact.clean_read_streams.at(1).size() - cursor) {
        throw std::runtime_error("Truncated clean read stream for mate 2.");
      }
      std::memcpy(&spring::at(read_lengths_view, i),
                  std::span<const char>(input_artifact.clean_read_streams.at(1))
                      .subspan(cursor)
                      .data(),
                  sizeof(uint16_t));
      cursor += sizeof(uint16_t);
      detail::validate_packed_read_length<bitset_size>(
          spring::at(read_lengths_view, i));
      uint16_t num_bytes_to_read =
          (static_cast<uint32_t>(spring::at(read_lengths_view, i)) + 4 - 1) / 4;
      if (cursor > input_artifact.clean_read_streams.at(1).size() ||
          num_bytes_to_read >
              input_artifact.clean_read_streams.at(1).size() - cursor) {
        throw std::runtime_error(
            "Truncated encoded clean read payload for mate 2.");
      }
      std::memcpy(byte_ptr(&spring::at(read_view, i)),
                  std::span<const char>(input_artifact.clean_read_streams.at(1))
                      .subspan(cursor)
                      .data(),
                  num_bytes_to_read);
      cursor += num_bytes_to_read;
    }
  }
}

// Reads exactly the number of reads specified by reorder_state.numreads_array
// from the clean_read_streams, starting at the byte offsets given by
// cursor1/cursor2. Both cursors are advanced past the consumed bytes on return.
template <size_t bitset_size>
void readDnaFileChunk(std::bitset<bitset_size> *read, uint16_t *read_lengths,
                      const reorder_input_artifact &input_artifact,
                      size_t &cursor1, size_t &cursor2,
                      const reorder_global<bitset_size> &reorder_state) {
  const std::span<std::bitset<bitset_size>> read_view(read,
                                                      reorder_state.numreads);
  const std::span<uint16_t> read_lengths_view(read_lengths,
                                              reorder_state.numreads);
  for (uint32_t i = 0; i < reorder_state.numreads_array.at(0); i++) {
    if (cursor1 > input_artifact.clean_read_streams.at(0).size() ||
        sizeof(uint16_t) >
            input_artifact.clean_read_streams.at(0).size() - cursor1) {
      throw std::runtime_error("Truncated chunk read stream for mate 1.");
    }
    std::memcpy(&spring::at(read_lengths_view, i),
                std::span<const char>(input_artifact.clean_read_streams.at(0))
                    .subspan(cursor1)
                    .data(),
                sizeof(uint16_t));
    cursor1 += sizeof(uint16_t);
    detail::validate_packed_read_length<bitset_size>(
        spring::at(read_lengths_view, i));
    auto nbytes = static_cast<uint16_t>(
        (static_cast<uint32_t>(spring::at(read_lengths_view, i)) + 4 - 1) / 4);
    if (cursor1 > input_artifact.clean_read_streams.at(0).size() ||
        nbytes > input_artifact.clean_read_streams.at(0).size() - cursor1) {
      throw std::runtime_error("Truncated chunk read payload for mate 1.");
    }
    std::memcpy(byte_ptr(&spring::at(read_view, i)),
                std::span<const char>(input_artifact.clean_read_streams.at(0))
                    .subspan(cursor1)
                    .data(),
                nbytes);
    cursor1 += nbytes;
  }
  for (uint32_t i = reorder_state.numreads_array.at(0);
       i < reorder_state.numreads; i++) {
    if (cursor2 > input_artifact.clean_read_streams.at(1).size() ||
        sizeof(uint16_t) >
            input_artifact.clean_read_streams.at(1).size() - cursor2) {
      throw std::runtime_error("Truncated chunk read stream for mate 2.");
    }
    std::memcpy(&spring::at(read_lengths_view, i),
                std::span<const char>(input_artifact.clean_read_streams.at(1))
                    .subspan(cursor2)
                    .data(),
                sizeof(uint16_t));
    cursor2 += sizeof(uint16_t);
    detail::validate_packed_read_length<bitset_size>(
        spring::at(read_lengths_view, i));
    auto nbytes = static_cast<uint16_t>(
        (static_cast<uint32_t>(spring::at(read_lengths_view, i)) + 4 - 1) / 4);
    if (cursor2 > input_artifact.clean_read_streams.at(1).size() ||
        nbytes > input_artifact.clean_read_streams.at(1).size() - cursor2) {
      throw std::runtime_error("Truncated chunk read payload for mate 2.");
    }
    std::memcpy(byte_ptr(&spring::at(read_view, i)),
                std::span<const char>(input_artifact.clean_read_streams.at(1))
                    .subspan(cursor2)
                    .data(),
                nbytes);
    cursor2 += nbytes;
  }
}

// Reads exactly the number of reads specified by reorder_state.numreads_array
// from FILE* handles positioned at the start of the next unread bytes (no
// seeking needed).
template <size_t bitset_size>
void readDnaFileChunkFromFile(
    std::bitset<bitset_size> *read, uint16_t *read_lengths, std::FILE *file0,
    std::FILE *file1, const reorder_global<bitset_size> &reorder_state) {
  const std::span<std::bitset<bitset_size>> read_view(read,
                                                      reorder_state.numreads);
  const std::span<uint16_t> read_lengths_view(read_lengths,
                                              reorder_state.numreads);
  auto read_from = [](std::FILE *file,
                      std::span<std::bitset<bitset_size>> reads,
                      std::span<uint16_t> lengths) {
    for (size_t read_index = 0; read_index < reads.size(); read_index++) {
      auto &read_length = spring::at(lengths, read_index);
      if (std::fread(&read_length, sizeof(uint16_t), 1, file) != 1) {
        throw std::runtime_error("Truncated spilled stream at read length.");
      }
      detail::validate_packed_read_length<bitset_size>(read_length);
      const auto nbytes = static_cast<uint16_t>(
          (static_cast<uint32_t>(read_length) + 4 - 1) / 4);
      if (nbytes == 0) {
        continue;
      }
      if (std::fread(byte_ptr(&spring::at(reads, read_index)), nbytes, 1,
                     file) != 1) {
        throw std::runtime_error("Truncated spilled stream at read payload.");
      }
    }
  };
  const size_t mate0_count = reorder_state.numreads_array.at(0);
  read_from(file0, read_view.first(mate0_count),
            read_lengths_view.first(mate0_count));
  const size_t mate1_count = reorder_state.numreads_array.at(1);
  read_from(file1, read_view.subspan(mate0_count, mate1_count),
            read_lengths_view.subspan(mate0_count, mate1_count));
}

namespace detail {

// remaining_reads is shared across MT claim paths: unlocked optimistic peeks
// race locked clears. Use atomic_ref (same pattern as bbhashdict::empty_bin);
// the span is mutable because libc++ has no atomic_ref<const T>.
inline auto is_remaining_read(std::span<uint8_t> remaining_reads,
                              const uint32_t read_id) -> bool {
  return std::atomic_ref(spring::at(remaining_reads, read_id))
             .load(std::memory_order_relaxed) != 0;
}
inline void clear_remaining_read(std::span<uint8_t> remaining_reads,
                                 const uint32_t read_id) {
  std::atomic_ref(spring::at(remaining_reads, read_id))
      .store(0, std::memory_order_relaxed);
}

// Collect dict-bucket candidates and batch-score Hamming. If claim is true,
// clears remaining_reads for the first accepting candidate (historical
// try_lock path when mutate_dict). If claim is false, only peeks remaining.
struct reorder_search_locks {
  std::span<SpringMutex> dictionary;
  std::span<SpringMutex> read;
  std::span<const ReorderSecondaryIndex> secondary;
};

struct reorder_worker_context {
  int id;
  int count;
};

struct probe_target {
  int shift;
  int ref_len;
  bool reverse;
  char ref_depleted;
};

// Mirrors the dictionary eligibility and key derivation in search_match so a
// future probe's hash-table memory can be pulled into cache early. The pilot
// stage runs further ahead than the slot stage because the slot address
// depends on the pilot value.
template <size_t bitset_size>
void prefetch_shift_probes(
    const std::bitset<bitset_size> &ref,
    const std::vector<std::bitset<bitset_size>> &index_masks,
    std::span<const bbhashdict> dictionaries, const probe_target &target,
    const bool slot_stage) {
  for (size_t dictionary_index = 0; dictionary_index < dictionaries.size();
       ++dictionary_index) {
    const bbhashdict &dictionary = dictionaries[dictionary_index];
    if (!target.reverse) {
      if (dictionary.end + target.shift >= target.ref_len) {
        continue;
      }
    } else if (dictionary.end >= target.ref_len + target.shift ||
               dictionary.start <= target.shift) {
      continue;
    }
    uint64_t key = ((ref & index_masks.at(dictionary_index)) >>
                    2 * static_cast<size_t>(dictionary.start))
                       .to_ullong();
    apply_bisulfite_depleted_key_mask(key, target.ref_depleted);
    if (slot_stage) {
      dictionary.prefetch_lookup_slot(key);
    } else {
      dictionary.prefetch_lookup_pilot(key);
    }
  }
}

// Keep bucket snapshot, lock release, and read claim adjacent for auditability.
// NOLINTBEGIN(readability-function-cognitive-complexity)
template <size_t bitset_size>
auto search_match(
    const std::bitset<bitset_size> &ref,
    const std::vector<std::bitset<bitset_size>> &index_masks,
    const reorder_search_locks &locks,
    const std::vector<std::vector<std::bitset<bitset_size>>> &length_masks,
    uint16_t *read_lengths, uint8_t *remaining_reads,
    std::bitset<bitset_size> *reads, bbhashdict *dict,
    uint32_t &matched_read_id, const bool use_reverse_match, const int shift,
    const int &ref_len, const reorder_global<bitset_size> &reorder_state,
    const uint32_t ref_read_id, reorder_worker_context worker,
    const bool mutate_dict, const bool claim = true) -> bool {
  const int owner_tid = worker.id;
  const int num_thr = worker.count;
  const std::span<uint16_t> read_lengths_view(read_lengths,
                                              reorder_state.numreads);
  const std::span<uint8_t> remaining_reads_view(remaining_reads,
                                                reorder_state.numreads);
  const std::span<std::bitset<bitset_size>> reads_view(reads,
                                                       reorder_state.numreads);
  const std::span<bbhashdict> dict_view(dict, reorder_state.numdict);
  const size_t lock_count = mutate_dict ? NUM_LOCKS_REORDER : 0;
  if (locks.dictionary.size() < lock_count || locks.read.size() < lock_count) {
    throw std::invalid_argument("Reorder search lock groups are smaller than "
                                "the required shard count.");
  }
  const auto dict_locks_view = locks.dictionary;
  const auto read_locks_view = locks.read;
  static const unsigned int thresh = THRESH_REORDER;
  const int maxsearch = MAX_SEARCH_REORDER;
  const char ref_depleted = reorder_state.depleted_base_for_read(ref_read_id);
  std::bitset<bitset_size> masked_ref_bits;
  uint64_t lookup_key = 0;
  std::array<int64_t, 2> bucket_range{};
  uint64_t bucket_start_index = 0;
  bool found_match = false;
  for (int dictionary_index = 0; dictionary_index < reorder_state.numdict;
       dictionary_index++) {
    if (!use_reverse_match) {
      if (spring::at(dict_view, dictionary_index).end + shift >= ref_len) {
        continue;
      }
    } else {
      if (spring::at(dict_view, dictionary_index).end >= ref_len + shift ||
          spring::at(dict_view, dictionary_index).start <= shift) {
        continue;
      }
    }
    masked_ref_bits = ref & index_masks.at(dictionary_index);
    lookup_key =
        (masked_ref_bits >> 2 * spring::at(dict_view, dictionary_index).start)
            .to_ullong();
    apply_bisulfite_depleted_key_mask(lookup_key, ref_depleted);
    bucket_start_index =
        spring::at(dict_view, dictionary_index).lookup(lookup_key);
    // Empty flags only transition to set during reordering; recheck after lock.
    if (bucket_start_index >= spring::at(dict_view, dictionary_index).numkeys ||
        spring::at(dict_view, dictionary_index)
            .is_empty_bin(bucket_start_index)) {
      continue;
    }

    // claim=false probes are read-only. Taking try_lock (and skipping on
    // failure) under concurrent probes races and can drop the earliest shift
    // hit, breaking -t 1 bit-identical compress.
    const bool lock_dict = mutate_dict && claim;
    if (lock_dict &&
        (!spring::at(dict_locks_view, detail::lock_shard(bucket_start_index))
              .try_lock())) {
      continue;
    }

    spring::at(dict_view, dictionary_index)
        .findpos(bucket_range.data(), bucket_start_index);
    if (spring::at(dict_view, dictionary_index)
            .is_empty_bin(bucket_start_index)) {
      if (lock_dict) {
        spring::at(dict_locks_view, detail::lock_shard(bucket_start_index))
            .unlock();
      }
      continue;
    }
    if (!detail::valid_bucket_range(spring::at(dict_view, dictionary_index),
                                    bucket_range.data())) {
      if (lock_dict) {
        spring::at(dict_view, dictionary_index)
            .mark_empty_bin(bucket_start_index);
        spring::at(dict_locks_view, detail::lock_shard(bucket_start_index))
            .unlock();
      }
      continue;
    }
    const uint32_t first_candidate_id = spring::at(
        spring::at(dict_view, dictionary_index).read_ids(), bucket_range.at(0));
    uint64_t candidate_key = ((spring::at(reads_view, first_candidate_id) &
                               index_masks.at(dictionary_index)) >>
                              2 * spring::at(dict_view, dictionary_index).start)
                                 .to_ullong();
    apply_bisulfite_depleted_key_mask(
        candidate_key,
        reorder_state.depleted_base_for_read(first_candidate_id));
    if (lookup_key != candidate_key) {
      if (lock_dict) {
        spring::at(dict_locks_view, detail::lock_shard(bucket_start_index))
            .unlock();
      }
      continue;
    }

    // Snapshot candidate IDs under the dict lock, then drop it before
    // Hamming. Unlocked loads of read_id[] race bbhashdict::remove shifts.
    const int64_t bucket_begin = bucket_range.at(0);
    const int64_t bucket_end = bucket_range.at(1);
    // Walk live candidates in bucket order; stop at the first accept.
    // Shared-dict (mutate_dict) may claim any remaining read; ownership
    // mode only scores owned reads and widens the scan window by -t.
    const int64_t scan_limit = mutate_dict ? static_cast<int64_t>(maxsearch)
                                           : static_cast<int64_t>(maxsearch) *
                                                 std::max<int64_t>(1, num_thr);
    const int64_t to_copy =
        std::min(scan_limit, std::max<int64_t>(0, bucket_end - bucket_begin));
    if constexpr (bitset_size == 64) {
      const auto *secondary =
          locks.secondary.empty()
              ? nullptr
              : locks.secondary[static_cast<std::size_t>(dictionary_index)]
                    .bucket(bucket_start_index);
      if (secondary != nullptr && mutate_dict && claim) {
        const auto &length_mask =
            !use_reverse_match
                ? length_masks.at(0).at(
                      reorder_state.max_readlen -
                      std::min<int>(ref_len - shift, reorder_state.max_readlen))
                : length_masks.at(shift).at(
                      reorder_state.max_readlen -
                      std::min<int>(ref_len + shift,
                                    reorder_state.max_readlen));
        const auto ids = spring::at(dict_view, dictionary_index).read_ids();
        const uint32_t first_id =
            ids[static_cast<std::size_t>(bucket_end - to_copy)];
        const uint32_t last_id = ids[static_cast<std::size_t>(bucket_end - 1)];
        if (lock_dict) {
          spring::at(dict_locks_view, detail::lock_shard(bucket_start_index))
              .unlock();
        }
        found_match = secondary->find(
            ref.to_ullong(),
            (length_mask & ~index_masks.at(dictionary_index)).to_ullong(),
            first_id, last_id, [&](uint32_t read_id) {
              if (!detail::is_remaining_read(remaining_reads_view, read_id) ||
                  !spring::at(read_locks_view, detail::lock_shard(read_id))
                       .try_lock()) {
                return false;
              }
              const bool available =
                  detail::is_remaining_read(remaining_reads_view, read_id);
              if (available) {
                detail::clear_remaining_read(remaining_reads_view, read_id);
                matched_read_id = read_id;
              }
              spring::at(read_locks_view, detail::lock_shard(read_id)).unlock();
              return available;
            });
        if (found_match) {
          break;
        }
        continue;
      }
    }
    // Most buckets are tiny, so keep the snapshot on the stack.
    constexpr size_t kInlineCandidates = 32;
    std::array<uint32_t, kInlineCandidates> inline_candidates{};
    std::vector<uint32_t> heap_candidates;
    std::span<uint32_t> candidates;
    if (static_cast<size_t>(to_copy) <= kInlineCandidates) {
      candidates = std::span<uint32_t>(inline_candidates)
                       .first(static_cast<size_t>(to_copy));
    } else {
      heap_candidates.resize(static_cast<size_t>(to_copy));
      candidates = heap_candidates;
    }
    for (int64_t i = 0; i < to_copy; ++i) {
      candidates[static_cast<size_t>(i)] =
          spring::at(spring::at(dict_view, dictionary_index).read_ids(),
                     static_cast<size_t>(bucket_end - 1 - i));
    }
    if (lock_dict) {
      spring::at(dict_locks_view, detail::lock_shard(bucket_start_index))
          .unlock();
    }

    // Candidate reads are scattered; start their loads before scoring them.
    constexpr size_t kCandidatePrefetch = 4;
    for (size_t ahead = 0;
         ahead < std::min(kCandidatePrefetch, candidates.size()); ++ahead) {
      prefetch_for_read(reads_view.data() + candidates[ahead]);
    }
    size_t candidate_index = 0;
    int64_t considered = 0;
    for (const uint32_t read_id : candidates) {
      if (candidate_index + kCandidatePrefetch < candidates.size()) {
        prefetch_for_read(reads_view.data() +
                          candidates[candidate_index + kCandidatePrefetch]);
      }
      ++candidate_index;
      if (considered >= maxsearch) {
        break;
      }
      if (!mutate_dict && !owns_read(read_id, owner_tid, num_thr)) {
        continue;
      }
      // Skip dead slots before Hamming so claimed/removed reads do not
      // exhaust the search budget (immutable-dict large-chunk trap).
      if (!detail::is_remaining_read(remaining_reads_view, read_id)) {
        continue;
      }
      ++considered;

      const std::bitset<bitset_size> &length_mask =
          !use_reverse_match
              ? length_masks.at(0).at(
                    reorder_state.max_readlen -
                    std::min<int>(ref_len - shift,
                                  spring::at(read_lengths_view, read_id)))
              : length_masks.at(shift).at(
                    reorder_state.max_readlen -
                    std::min<int>(ref_len + shift,
                                  spring::at(read_lengths_view, read_id)));
      if (masked_hamming(ref, spring::at(reads_view, read_id), length_mask,
                         ref_depleted, &reorder_state.mask_lsb) > thresh) {
        continue;
      }
      if (!claim) {
        matched_read_id = read_id;
        found_match = true;
        break;
      }
      if (mutate_dict) {
        if (!spring::at(read_locks_view, detail::lock_shard(read_id))
                 .try_lock()) {
          continue;
        }
        if (detail::is_remaining_read(remaining_reads_view, read_id)) {
          detail::clear_remaining_read(remaining_reads_view, read_id);
          matched_read_id = read_id;
          found_match = true;
        }
        spring::at(read_locks_view, detail::lock_shard(read_id)).unlock();
      } else {
        detail::clear_remaining_read(remaining_reads_view, read_id);
        matched_read_id = read_id;
        found_match = true;
      }
      if (found_match == 1) {
        break;
      }
    }

    if (found_match == 1) {
      break;
    }
  }
  return found_match;
}
// NOLINTEND(readability-function-cognitive-complexity)
} // namespace detail

// Keep greedy overlap state and threaded claim ownership in one kernel.
// NOLINTBEGIN(readability-function-cognitive-complexity)
template <size_t bitset_size>
void reorder(std::bitset<bitset_size> *read, bbhashdict *dict,
             uint16_t *read_lengths,
             const reorder_global<bitset_size> &reorder_state,
             reorder_encoder_artifact &artifact) {
  const std::span<std::bitset<bitset_size>> read_view(read,
                                                      reorder_state.numreads);
  const std::span<bbhashdict> dict_view(dict, reorder_state.numdict);
  const std::span<uint16_t> read_lengths_view(read_lengths,
                                              reorder_state.numreads);
  const int num_thr = std::max(1, reorder_state.num_thr);
  // Shared mutable dictionary: any thread may
  // claim any remaining read and remove it from buckets. Strided seeds keep
  // parallelism; try_lock races mean -t > 1 archives are not bit-identical
  // across runs. -t 1 has no races and stays bit-identical.
  const bool mutate_dict = true;
  const uint32_t num_locks = NUM_LOCKS_REORDER;
  std::vector<SpringMutex> dict_locks(mutate_dict ? num_locks : 0);
  std::vector<SpringMutex> read_locks(mutate_dict ? num_locks : 0);
  std::vector<SpringMutex> remaining_read_lock(mutate_dict ? num_locks : 0);
  std::vector<std::vector<std::bitset<bitset_size>>> length_masks;
  length_masks.assign(
      static_cast<size_t>(reorder_state.max_readlen),
      std::vector<std::bitset<bitset_size>>(reorder_state.max_readlen));
  std::vector<std::bitset<bitset_size> *> length_masks_ptrs;
  length_masks_ptrs.reserve(static_cast<size_t>(reorder_state.max_readlen));
  for (int i = 0; i < reorder_state.max_readlen; ++i) {
    length_masks_ptrs.push_back(length_masks.at(static_cast<size_t>(i)).data());
  }
  generatemasks<bitset_size>(length_masks_ptrs.data(),
                             reorder_state.max_readlen, 2);
  std::vector<std::bitset<bitset_size>> index_masks(
      static_cast<size_t>(reorder_state.numdict));
  // Dictionaries are already built by the caller; this only builds lookup
  // masks.
  generateindexmasks<bitset_size>(
      index_masks,
      std::span<const bbhashdict>(dict,
                                  static_cast<size_t>(reorder_state.numdict)),
      2);
  std::array<detail::ReorderSecondaryIndex, NUM_DICT_REORDER> secondary_indexes;
  if constexpr (bitset_size == 64) {
    constexpr uint64_t kMaxSecondaryIndexBytes = 512ULL << 20U;
    constexpr uint64_t kMemoryBudgetDivisor = 64;
    uint64_t budget =
        std::min(kMaxSecondaryIndexBytes,
                 reorder_state.available_memory_bytes / kMemoryBudgetDivisor);
    const uint64_t initial_budget = budget;
    if (reorder_state.depleted_base_by_stream[0] == 'N' &&
        reorder_state.depleted_base_by_stream[1] == 'N' &&
        std::ranges::all_of(read_lengths_view, [&](uint16_t length) {
          return length == reorder_state.max_readlen;
        })) {
      for (int i = 0; i < reorder_state.numdict; ++i) {
        secondary_indexes.at(static_cast<std::size_t>(i))
            .build(dict_view[static_cast<std::size_t>(i)], read_view, budget,
                   (length_masks.at(0).at(0) & ~index_masks.at(i)).to_ullong());
      }
      const auto bucket_count = std::accumulate(
          secondary_indexes.begin(), secondary_indexes.end(), std::size_t{0},
          [](std::size_t total, const detail::ReorderSecondaryIndex &index) {
            return total + index.bucket_count();
          });
      if (bucket_count != 0) {
        SPRING_LOG_INFO("Reorder secondary index: " +
                        format_uint_with_commas(bucket_count) + " buckets, " +
                        format_uint_with_commas(initial_budget - budget) +
                        " bytes");
      }
    }
  }
  std::vector<uint8_t> remaining_reads_storage(reorder_state.numreads,
                                               uint8_t{1});
  uint8_t *remaining_reads = remaining_reads_storage.data();
  const std::span<uint8_t> remaining_reads_view(remaining_reads,
                                                reorder_state.numreads);

  // Caller already logged "Reordering reads" before invoking this pass.
  std::vector<uint32_t> unmatched_counts(static_cast<size_t>(num_thr));
  std::vector<std::string> singleton_order_buffers(
      static_cast<size_t>(num_thr));
  artifact.aligned_shards.assign(static_cast<size_t>(num_thr), {});
  const auto &index_masks_data = index_masks;
  const auto &length_masks_data = length_masks;
  const std::span<SpringMutex> dict_locks_data_view(dict_locks);
  const std::span<SpringMutex> read_locks_data_view(read_locks);
  const std::span<SpringMutex> remaining_read_lock_data_view(
      remaining_read_lock);
  auto &unmatched_counts_data = unmatched_counts;
  auto &singleton_order_buffers_data = singleton_order_buffers;
  auto &aligned_shards_data = artifact.aligned_shards;
  const auto reorder_pass_start = std::chrono::steady_clock::now();
  auto last_progress_log_ts = reorder_pass_start;
  std::mutex progress_mu;
  std::atomic<uint32_t> placed_total{0};

  parallel_for(0, num_thr, num_thr, [&](int64_t thread_id_i64) {
    const int thread_id = static_cast<int>(thread_id_i64);
    const int64_t scan_stride = num_thr;
    bool done = false;
    int64_t local_first = thread_id;
    int64_t remaining_read_scan = -1;
    if (reorder_state.numreads > 0) {
      remaining_read_scan = static_cast<int64_t>(reorder_state.numreads) - 1;
      while (remaining_read_scan >= 0 &&
             !detail::owns_read(static_cast<uint32_t>(remaining_read_scan),
                                thread_id, num_thr)) {
        --remaining_read_scan;
      }
    }
    std::string orientation_output;
    std::string flag_output;
    std::string position_output;
    std::string order_output;
    std::string singleton_order_output;
    std::string read_length_output;

    unmatched_counts_data.at(thread_id) = 0;
    std::bitset<bitset_size> reference_read;
    std::bitset<bitset_size> reverse_reference_read;
    std::bitset<bitset_size> masked_read_bits;

    int64_t seed_read_id = 0;

    std::array<std::list<std::pair<uint32_t, uint64_t>>, NUM_DICT_REORDER>
        pending_bin_deletions;

    bool stop_searching = false;
    uint32_t thread_read_count = 0;
    uint32_t unmatched_reads_in_window = 0;

    std::array<std::vector<int>, 4> base_counts_storage;
    std::array<std::span<int>, 4> base_counts{};
    for (int base_index = 0; base_index < 4; base_index++) {
      base_counts_storage.at(static_cast<size_t>(base_index))
          .resize(static_cast<size_t>(reorder_state.max_readlen));
      base_counts.at(static_cast<size_t>(base_index)) = std::span<int>(
          base_counts_storage.at(static_cast<size_t>(base_index)));
    }
    std::array<int64_t, 2> bucket_range{};
    uint64_t bucket_start_index = 0;
    bool found_match = false;
    bool previous_read_unmatched = false;
    bool left_search_start = false;
    bool left_search = false;
    int64_t current_read_id = 0;
    int64_t previous_read_id = 0;
    int64_t scan_slot = 0;
    uint64_t lookup_key = 0;
    int reference_length = 0;
    int64_t reference_position = 0;
    int64_t current_read_position = 0;

    // Claim an initial owned seed.
    while (!done) {
      scan_slot = local_first;
      local_first += scan_stride;
      if (reorder_state.numreads == 0 ||
          scan_slot >= static_cast<int64_t>(reorder_state.numreads)) {
        done = true;
        break;
      }
      current_read_id = scan_slot;

      if (mutate_dict) {
        spring::at(remaining_read_lock_data_view,
                   detail::lock_shard(current_read_id))
            .lock();
        spring::at(read_locks_data_view, detail::lock_shard(current_read_id))
            .lock();
        if (detail::is_remaining_read(remaining_reads_view,
                                      static_cast<uint32_t>(current_read_id))) {
          detail::clear_remaining_read(remaining_reads_view,
                                       static_cast<uint32_t>(current_read_id));
          unmatched_counts_data.at(thread_id)++;
          spring::at(read_locks_data_view, detail::lock_shard(current_read_id))
              .unlock();
          spring::at(remaining_read_lock_data_view,
                     detail::lock_shard(current_read_id))
              .unlock();
          break;
        }
        spring::at(read_locks_data_view, detail::lock_shard(current_read_id))
            .unlock();
        spring::at(remaining_read_lock_data_view,
                   detail::lock_shard(current_read_id))
            .unlock();
      } else if (detail::is_remaining_read(
                     remaining_reads_view,
                     static_cast<uint32_t>(current_read_id))) {
        detail::clear_remaining_read(remaining_reads_view,
                                     static_cast<uint32_t>(current_read_id));
        unmatched_counts_data.at(thread_id)++;
        break;
      }
    }
    if (!done) {
      updaterefcount<bitset_size>(
          spring::at(read_view, current_read_id),
          {.forward = reference_read, .reverse = reverse_reference_read},
          base_counts, true, false, 0,
          spring::at(read_lengths_view, current_read_id), reference_length,
          reorder_state);
      current_read_position = 0;
      reference_position = 0;
      seed_read_id = current_read_id;
      previous_read_unmatched = true;
      previous_read_id = current_read_id;
    }
    while (!done) {
      if (thread_read_count % kSearchProgressWindow == 0) {
        const uint32_t placed = placed_total.load(std::memory_order_relaxed);
        if (auto *progress = ProgressBar::GlobalInstance()) {
          if (reorder_state.numreads > 0) {
            progress->update(
                std::min(1.0F, static_cast<float>(placed) /
                                   static_cast<float>(reorder_state.numreads)));
          }
        }
        {
          std::scoped_lock const lock(progress_mu);
          const auto now = std::chrono::steady_clock::now();
          if (now - last_progress_log_ts >=
              std::chrono::seconds(kSecondsPerMinute)) {
            last_progress_log_ts = now;
            const auto elapsed_s =
                std::chrono::duration_cast<std::chrono::seconds>(
                    now - reorder_pass_start)
                    .count();
            SPRING_LOG_INFO(
                "Reorder pass: " +
                format_uint_with_commas(
                    std::min(placed, reorder_state.numreads)) +
                "/" + format_uint_with_commas(reorder_state.numreads) +
                " reads, " + std::to_string(elapsed_s) + " s elapsed");
          }
        }
        if (static_cast<float>(unmatched_reads_in_window) >
            STOP_CRITERIA_REORDER * kSearchProgressWindow) {
          stop_searching = true;
        }
        unmatched_reads_in_window = 0;
      }
      thread_read_count++;
      placed_total.fetch_add(1, std::memory_order_relaxed);

      if (mutate_dict) {
        for (int dictionary_index = 0; dictionary_index < reorder_state.numdict;
             dictionary_index++) {
          for (auto pending_delete_it =
                   pending_bin_deletions.at(dictionary_index).begin();
               pending_delete_it !=
               pending_bin_deletions.at(dictionary_index).end();) {
            uint32_t const read_id = (*pending_delete_it).first;
            uint64_t const pending_bucket_start = (*pending_delete_it).second;
            if (!spring::at(dict_locks_data_view,
                            detail::lock_shard(pending_bucket_start))
                     .try_lock()) {
              ++pending_delete_it;
              continue;
            }
            spring::at(dict_view, dictionary_index)
                .findpos(bucket_range.data(), pending_bucket_start);
            if (!detail::valid_bucket_range(
                    spring::at(dict_view, dictionary_index),
                    bucket_range.data())) {
              spring::at(dict_view, dictionary_index)
                  .mark_empty_bin(pending_bucket_start);
              pending_delete_it = pending_bin_deletions.at(dictionary_index)
                                      .erase(pending_delete_it);
              spring::at(dict_locks_data_view,
                         detail::lock_shard(pending_bucket_start))
                  .unlock();
              continue;
            }
            spring::at(dict_view, dictionary_index)
                .remove(bucket_range.data(), pending_bucket_start, read_id);
            secondary_indexes.at(static_cast<std::size_t>(dictionary_index))
                .erase(pending_bucket_start, read_id);
            pending_delete_it = pending_bin_deletions.at(dictionary_index)
                                    .erase(pending_delete_it);
            spring::at(dict_locks_data_view,
                       detail::lock_shard(pending_bucket_start))
                .unlock();
          }
        }
      }

      // Fast-path: drain remaining owned singletons once match rate collapses.
      if (stop_searching) {
        if (previous_read_unmatched) {
          detail::append_binary(singleton_order_output,
                                static_cast<uint32_t>(previous_read_id));
        }
        for (int64_t read_id = thread_id;
             read_id < static_cast<int64_t>(reorder_state.numreads);
             read_id += scan_stride) {
          const auto rid = static_cast<uint32_t>(read_id);
          if (!detail::is_remaining_read(remaining_reads_view, rid)) {
            continue;
          }
          if (mutate_dict) {
            if (!spring::at(read_locks_data_view, detail::lock_shard(read_id))
                     .try_lock()) {
              continue;
            }
            const bool still_remaining =
                detail::is_remaining_read(remaining_reads_view, rid);
            if (still_remaining) {
              detail::clear_remaining_read(remaining_reads_view, rid);
              unmatched_counts_data.at(thread_id)++;
            }
            spring::at(read_locks_data_view, detail::lock_shard(read_id))
                .unlock();
            if (still_remaining) {
              detail::append_binary(singleton_order_output, rid);
            }
          } else {
            detail::clear_remaining_read(remaining_reads_view, rid);
            unmatched_counts_data.at(thread_id)++;
            detail::append_binary(singleton_order_output, rid);
          }
        }
        done = true;
        break;
      }

      if (!left_search_start) {
        if (mutate_dict) {
          for (int dictionary_index = 0;
               dictionary_index < reorder_state.numdict; dictionary_index++) {
            if (spring::at(dict_view, dictionary_index).numkeys == 0 ||
                std::cmp_less_equal(
                    spring::at(read_lengths_view, current_read_id),
                    spring::at(dict_view, dictionary_index).end)) {
              continue;
            }
            masked_read_bits = spring::at(read_view, current_read_id) &
                               index_masks_data.at(dictionary_index);
            lookup_key = (masked_read_bits >>
                          2 * spring::at(dict_view, dictionary_index).start)
                             .to_ullong();
            detail::apply_bisulfite_depleted_key_mask(
                lookup_key, reorder_state.depleted_base_for_read(
                                static_cast<uint32_t>(current_read_id)));
            bucket_start_index =
                (*spring::at(dict_view, dictionary_index).bphf)(lookup_key);
            if (bucket_start_index >=
                    spring::at(dict_view, dictionary_index).numkeys ||
                spring::at(dict_view, dictionary_index)
                    .is_empty_bin(bucket_start_index)) {
              continue;
            }
            if (!spring::at(dict_locks_data_view,
                            detail::lock_shard(bucket_start_index))
                     .try_lock()) {
              pending_bin_deletions.at(dictionary_index)
                  .emplace_back(static_cast<uint32_t>(current_read_id),
                                bucket_start_index);
              continue;
            }
            spring::at(dict_view, dictionary_index)
                .findpos(bucket_range.data(), bucket_start_index);
            if (!detail::valid_bucket_range(
                    spring::at(dict_view, dictionary_index),
                    bucket_range.data())) {
              spring::at(dict_view, dictionary_index)
                  .mark_empty_bin(bucket_start_index);
              spring::at(dict_locks_data_view,
                         detail::lock_shard(bucket_start_index))
                  .unlock();
              continue;
            }
            spring::at(dict_view, dictionary_index)
                .remove(bucket_range.data(), bucket_start_index,
                        current_read_id);
            secondary_indexes.at(static_cast<std::size_t>(dictionary_index))
                .erase(bucket_start_index,
                       static_cast<uint32_t>(current_read_id));
            spring::at(dict_locks_data_view,
                       detail::lock_shard(bucket_start_index))
                .unlock();
          }
        }
      } else {
        left_search_start = false;
      }
      found_match = false;
      uint32_t matched_read_id = 0;
      bool matched_reverse = false;
      int matched_shift = 0;
      if (!stop_searching &&
          (reference_position <
           MAX_CONTIG_GROWTH - (2 * reorder_state.max_readlen)) &&
          reorder_state.shift_step > 0) {
        // Historical early-exit shift loop: first (shift, forward-then-reverse)
        // hit wins. Probe+claim in one pass — faster than scoring every shift.
        std::bitset<bitset_size> fwd = reference_read;
        std::bitset<bitset_size> rev = reverse_reference_read;
        const int shift_step = reorder_state.shift_step;
        const int num_steps =
            (reorder_state.maxshift + shift_step - 1) / shift_step;
        // Probes are dependent cache misses; hint the hash-table memory of the
        // shifts a few iterations ahead. Pilot loads run further ahead than the
        // slot loads that depend on them. This never changes probe order.
        constexpr int kPilotAhead = 4;
        constexpr int kSlotAhead = 2;
        // Small dictionaries stay cache-resident, where the extra key
        // derivations cost more than the misses they hide.
        constexpr uint32_t kLookaheadMinKeys = 1U << 20U;
        const std::span<const bbhashdict> dict_ahead(dict,
                                                     reorder_state.numdict);
        const bool lookahead_enabled = std::ranges::any_of(
            dict_ahead, [](const bbhashdict &dictionary) -> bool {
              return dictionary.numkeys >= kLookaheadMinKeys;
            });
        const char ahead_depleted = reorder_state.depleted_base_for_read(
            static_cast<uint32_t>(current_read_id));
        const auto prefetch_ahead =
            [&](const std::bitset<bitset_size> &ahead_fwd,
                const std::bitset<bitset_size> &ahead_rev,
                const int ahead_shift, const bool slot_stage) {
              if (!lookahead_enabled || ahead_shift >= reorder_state.maxshift) {
                return;
              }
              detail::prefetch_shift_probes<bitset_size>(
                  ahead_fwd, index_masks_data, dict_ahead,
                  {.shift = ahead_shift,
                   .ref_len = reference_length,
                   .reverse = false,
                   .ref_depleted = ahead_depleted},
                  slot_stage);
              detail::prefetch_shift_probes<bitset_size>(
                  ahead_rev, index_masks_data, dict_ahead,
                  {.shift = ahead_shift,
                   .ref_len = reference_length,
                   .reverse = true,
                   .ref_depleted = ahead_depleted},
                  slot_stage);
            };
        std::bitset<bitset_size> pilot_fwd = reference_read;
        std::bitset<bitset_size> pilot_rev = reverse_reference_read;
        std::bitset<bitset_size> slot_fwd;
        std::bitset<bitset_size> slot_rev;
        if (lookahead_enabled) {
          for (int warm = 0; warm < kPilotAhead; ++warm) {
            prefetch_ahead(pilot_fwd, pilot_rev, warm * shift_step, false);
            pilot_fwd >>= 2 * shift_step;
            pilot_rev <<= 2 * shift_step;
          }
          slot_fwd = reference_read >> (2 * shift_step * kSlotAhead);
          slot_rev = reverse_reference_read << (2 * shift_step * kSlotAhead);
        }
        for (int step_index = 0; step_index < num_steps; ++step_index) {
          const int shift = step_index * shift_step;
          if (shift >= reorder_state.maxshift) {
            break;
          }
          if (lookahead_enabled) {
            prefetch_ahead(pilot_fwd, pilot_rev,
                           shift + (kPilotAhead * shift_step), false);
            prefetch_ahead(slot_fwd, slot_rev,
                           shift + (kSlotAhead * shift_step), true);
            pilot_fwd >>= 2 * shift_step;
            pilot_rev <<= 2 * shift_step;
            slot_fwd >>= 2 * shift_step;
            slot_rev <<= 2 * shift_step;
          }
          uint32_t probe_id = 0;
          if (detail::search_match<bitset_size>(
                  fwd, index_masks_data,
                  {
                      .dictionary = dict_locks_data_view,
                      .read = read_locks_data_view,
                      .secondary = secondary_indexes,
                  },
                  length_masks_data, read_lengths, remaining_reads, read, dict,
                  probe_id, false, shift, reference_length, reorder_state,
                  static_cast<uint32_t>(current_read_id),
                  {.id = thread_id, .count = num_thr}, mutate_dict,
                  /*claim=*/true)) {
            matched_read_id = probe_id;
            matched_reverse = false;
            matched_shift = shift;
            found_match = true;
            break;
          }
          if (detail::search_match<bitset_size>(
                  rev, index_masks_data,
                  {
                      .dictionary = dict_locks_data_view,
                      .read = read_locks_data_view,
                      .secondary = secondary_indexes,
                  },
                  length_masks_data, read_lengths, remaining_reads, read, dict,
                  probe_id, true, shift, reference_length, reorder_state,
                  static_cast<uint32_t>(current_read_id),
                  {.id = thread_id, .count = num_thr}, mutate_dict,
                  /*claim=*/true)) {
            matched_read_id = probe_id;
            matched_reverse = true;
            matched_shift = shift;
            found_match = true;
            break;
          }
          fwd >>= 2 * shift_step;
          rev <<= 2 * shift_step;
        }

        if (found_match == 1) {
          current_read_id = matched_read_id;
          const int shift = matched_shift;
          int const previous_reference_length = reference_length;
          if (!matched_reverse) {
            updaterefcount<bitset_size>(
                spring::at(read_view, current_read_id),
                {.forward = reference_read, .reverse = reverse_reference_read},
                base_counts, false, false, shift,
                spring::at(read_lengths_view, current_read_id),
                reference_length, reorder_state);
            if (!left_search) {
              current_read_position = reference_position + shift;
              reference_position = current_read_position;
            } else {
              current_read_position =
                  reference_position + previous_reference_length - shift -
                  spring::at(read_lengths_view, current_read_id);
              reference_position = reference_position +
                                   previous_reference_length - shift -
                                   reference_length;
            }
            if (previous_read_unmatched) {
              orientation_output.push_back('d');
              detail::append_binary(order_output,
                                    static_cast<uint32_t>(previous_read_id));
              flag_output.push_back('0');
              int64_t const zero = 0;
              detail::append_binary(position_output, zero);
              detail::append_binary(
                  read_length_output,
                  spring::at(read_lengths_view, previous_read_id));
            }
            orientation_output.push_back(left_search ? 'r' : 'd');
          } else {
            updaterefcount<bitset_size>(
                spring::at(read_view, current_read_id),
                {.forward = reference_read, .reverse = reverse_reference_read},
                base_counts, false, true, shift,
                spring::at(read_lengths_view, current_read_id),
                reference_length, reorder_state);
            if (!left_search) {
              current_read_position =
                  reference_position + previous_reference_length + shift -
                  spring::at(read_lengths_view, current_read_id);
              reference_position = reference_position +
                                   previous_reference_length + shift -
                                   reference_length;
            } else {
              current_read_position = reference_position - shift;
              reference_position = current_read_position;
            }
            if (previous_read_unmatched) {
              orientation_output.push_back('d');
              detail::append_binary(order_output,
                                    static_cast<uint32_t>(previous_read_id));
              flag_output.push_back('0');
              int64_t const zero = 0;
              detail::append_binary(position_output, zero);
              detail::append_binary(
                  read_length_output,
                  spring::at(read_lengths_view, previous_read_id));
            }
            orientation_output.push_back(left_search ? 'd' : 'r');
          }
          detail::append_binary(order_output,
                                static_cast<uint32_t>(current_read_id));
          flag_output.push_back('1');
          detail::append_binary(position_output, current_read_position);
          detail::append_binary(read_length_output,
                                spring::at(read_lengths_view, current_read_id));
          previous_read_unmatched = false;
        }
      }
      if (found_match == 0) {
        unmatched_reads_in_window++;
        if (!left_search) {
          // Retry around the contig seed in reverse-complement space once.
          left_search = true;
          left_search_start = true;
          updaterefcount<bitset_size>(
              spring::at(read_view, seed_read_id),
              {.forward = reference_read, .reverse = reverse_reference_read},
              base_counts, true, true, 0,
              spring::at(read_lengths_view, seed_read_id), reference_length,
              reorder_state);
          reference_position = 0;
          current_read_position = 0;
        } else {
          left_search = false;
          for (int64_t read_id = remaining_read_scan; read_id >= 0;
               read_id -= scan_stride) {
            const auto rid = static_cast<uint32_t>(read_id);
            if (mutate_dict) {
              spring::at(remaining_read_lock_data_view,
                         detail::lock_shard(read_id))
                  .lock();
              spring::at(read_locks_data_view, detail::lock_shard(read_id))
                  .lock();
              if (detail::is_remaining_read(remaining_reads_view, rid)) {
                current_read_id = read_id;
                remaining_read_scan = read_id - scan_stride;
                detail::clear_remaining_read(remaining_reads_view, rid);
                found_match = true;
                unmatched_counts_data.at(thread_id)++;
              }
              spring::at(read_locks_data_view, detail::lock_shard(read_id))
                  .unlock();
              spring::at(remaining_read_lock_data_view,
                         detail::lock_shard(read_id))
                  .unlock();
            } else if (detail::is_remaining_read(remaining_reads_view, rid)) {
              current_read_id = read_id;
              remaining_read_scan = read_id - scan_stride;
              detail::clear_remaining_read(remaining_reads_view, rid);
              found_match = true;
              unmatched_counts_data.at(thread_id)++;
            }
            if (found_match == 1) {
              break;
            }
          }
          if (found_match == 0) {
            if (previous_read_unmatched) {
              detail::append_binary(singleton_order_output,
                                    static_cast<uint32_t>(previous_read_id));
            }
            done = true;
          } else {
            updaterefcount<bitset_size>(
                spring::at(read_view, current_read_id),
                {.forward = reference_read, .reverse = reverse_reference_read},
                base_counts, true, false, 0,
                spring::at(read_lengths_view, current_read_id),
                reference_length, reorder_state);
            reference_position = 0;
            current_read_position = 0;
            if (previous_read_unmatched) {
              detail::append_binary(singleton_order_output,
                                    static_cast<uint32_t>(previous_read_id));
            }
            previous_read_unmatched = true;
            seed_read_id = current_read_id;
            previous_read_id = current_read_id;
          }
        }
      }
    }
    aligned_shards_data.at(static_cast<size_t>(thread_id)).orientation_bytes =
        std::move(orientation_output);
    aligned_shards_data.at(static_cast<size_t>(thread_id)).flag_bytes =
        std::move(flag_output);
    aligned_shards_data.at(static_cast<size_t>(thread_id)).position_bytes =
        std::move(position_output);
    aligned_shards_data.at(static_cast<size_t>(thread_id)).order_bytes =
        std::move(order_output);
    aligned_shards_data.at(static_cast<size_t>(thread_id)).read_length_bytes =
        std::move(read_length_output);
    singleton_order_buffers_data.at(static_cast<size_t>(thread_id)) =
        std::move(singleton_order_output);
  });

  // Safety net: any reads still marked remaining were never emitted by worker
  // threads. Append them as singletons so downstream stages see all reads.
  uint32_t recovered_singletons = 0;
  {
    for (uint32_t read_id = 0; read_id < reorder_state.numreads; read_id++) {
      if (!detail::is_remaining_read(remaining_reads_view, read_id)) {
        continue;
      }
      detail::append_binary(singleton_order_buffers_data.at(0), read_id);
      detail::clear_remaining_read(remaining_reads_view, read_id);
      recovered_singletons++;
    }
  }

  if (recovered_singletons > 0) {
    unmatched_counts_data.at(0) += recovered_singletons;
    SPRING_LOG_DEBUG("Recovered leftover reorder reads as singletons: " +
                     format_uint_with_commas(recovered_singletons));
  }

  artifact.singleton_order_bytes.clear();
  for (std::string const &singleton_orders : singleton_order_buffers) {
    artifact.singleton_order_bytes.append(singleton_orders);
  }
  artifact.singleton_count = static_cast<uint32_t>(
      artifact.singleton_order_bytes.size() / sizeof(uint32_t));
  SPRING_LOG_INFO("Reordering done, " +
                  format_uint_with_commas(std::reduce(
                      unmatched_counts.begin(), unmatched_counts.end(), 0U)) +
                  " were unmatched");
}
// NOLINTEND(readability-function-cognitive-complexity)

template <size_t bitset_size>
void writetofile(std::bitset<bitset_size> *read, uint16_t *read_lengths,
                 reorder_global<bitset_size> &reorder_state,
                 reorder_encoder_artifact &artifact) {
  const std::span<std::bitset<bitset_size>> read_view(read,
                                                      reorder_state.numreads);
  const std::span<uint16_t> read_lengths_view(read_lengths,
                                              reorder_state.numreads);
  std::vector<std::string> write_errors(
      static_cast<size_t>(reorder_state.num_thr));
  artifact.singleton_read_bytes.clear();
  auto &write_errors_data = write_errors;
  auto &aligned_shards_data = artifact.aligned_shards;

  parallel_for(
      0, reorder_state.num_thr, reorder_state.num_thr, [&](int64_t tid) {
        reorder_encoder_shard &shard =
            aligned_shards_data.at(static_cast<size_t>(tid));
        const size_t aligned_count = shard.orientation_bytes.size();
        if (shard.order_bytes.size() != aligned_count * sizeof(uint32_t)) {
          write_errors_data.at(static_cast<size_t>(tid)) =
              "Reorder shard order/orientation size mismatch.";
          return;
        }

        std::string encoded_reads;
        std::array<char, MAX_READ_LEN + 1> read_chars{};
        std::array<char, MAX_READ_LEN + 1> reverse_read_chars{};
        for (size_t read_index = 0; read_index < aligned_count; ++read_index) {
          uint32_t current = 0;
          std::memcpy(
              &current,
              std::span<const char>(shard.order_bytes)
                  .subspan(read_index * sizeof(uint32_t), sizeof(uint32_t))
                  .data(),
              sizeof(uint32_t));
          if (current >= reorder_state.numreads) {
            write_errors_data.at(static_cast<size_t>(tid)) =
                "Reorder shard read id out of bounds.";
            break;
          }
          bitsettostring<bitset_size>(
              spring::at(read_view, current), read_chars.data(),
              spring::at(read_lengths_view, current), reorder_state);
          const char orientation = shard.orientation_bytes.at(read_index);
          if (orientation == 'd') {
            detail::append_encoded_read(encoded_reads, read_chars.data(),
                                        spring::at(read_lengths_view, current));
          } else if (orientation == 'r') {
            reverse_complement(read_chars.data(), reverse_read_chars.data(),
                               spring::at(read_lengths_view, current));
            detail::append_encoded_read(encoded_reads,
                                        reverse_read_chars.data(),
                                        spring::at(read_lengths_view, current));
          } else {
            write_errors_data.at(static_cast<size_t>(tid)) =
                "Reorder shard has invalid orientation byte (expected 'd' or "
                "'r').";
            break;
          }
        }
        shard.read_bytes = std::move(encoded_reads);
      });

  for (const std::string &write_error : write_errors) {
    if (!write_error.empty()) {
      throw std::runtime_error(write_error);
    }
  }

  if (artifact.singleton_order_bytes.size() % sizeof(uint32_t) != 0) {
    throw std::runtime_error("Reorder singleton order has a partial record.");
  }
  for (size_t read_index = 0;
       read_index < artifact.singleton_order_bytes.size();
       read_index += sizeof(uint32_t)) {
    uint32_t current = 0;
    std::memcpy(&current,
                std::span<const char>(artifact.singleton_order_bytes)
                    .subspan(read_index, sizeof(uint32_t))
                    .data(),
                sizeof(uint32_t));
    if (current >= reorder_state.numreads) {
      throw std::runtime_error("Reorder singleton read id out of bounds.");
    }
    std::array<char, MAX_READ_LEN + 1> read_chars{};
    bitsettostring<bitset_size>(
        spring::at(read_view, current), read_chars.data(),
        spring::at(read_lengths_view, current), reorder_state);
    detail::append_encoded_read(artifact.singleton_read_bytes,
                                read_chars.data(),
                                spring::at(read_lengths_view, current));
  }
}

// If the average number of reads per dictionary key exceeds this threshold the
// greedy chain algorithm degenerates (essentially every candidate matches every
// other candidate in the same bucket).  Use a direct bucket-order fast path
// instead: emit all reads in each bucket as a single chain in O(N) time.
constexpr uint32_t kLowDiversityReadsPerKeyThreshold = 10000;

// Fast-path reorder for archives with very few distinct sequences (e.g.
// sc-ATAC I1 barcode reads).  Reads in the same first-dictionary bucket share
// the same k-mer key and are emitted as one chain (seed + aligned at shift 0).
// Reads absent from the dictionary because they are shorter than its end are
// collected as singletons.  The output shard format is identical to reorder(),
// so all downstream stages (writetofile, stream_reordering,
// quality_id_reordering) consume it without any changes.
template <size_t bitset_size>
void reorder_fast_low_diversity(
    bbhashdict &dictionary, uint16_t *read_lengths,
    const reorder_global<bitset_size> &reorder_state,
    reorder_encoder_artifact &artifact) {
  const std::span<uint16_t> read_lengths_view(read_lengths,
                                              reorder_state.numreads);
  const int num_thr = std::max(1, reorder_state.num_thr);
  SPRING_LOG_INFO("Low-diversity fast path (keys=" +
                  format_uint_with_commas(dictionary.numkeys) +
                  ", reads=" + format_uint_with_commas(reorder_state.numreads) +
                  ", threads=" + std::to_string(num_thr) + ")");

  // aligned_shards must be sized before workers write by thread index.
  artifact.aligned_shards.assign(static_cast<size_t>(num_thr), {});

  // Each read appears in exactly one dictionary bucket (or none if too
  // short).  Track placement to accumulate singletons afterwards.
  std::vector<uint8_t> placed(reorder_state.numreads, uint8_t{0});
  const std::span<uint8_t> placed_data(placed);
  auto &aligned_shards_data = artifact.aligned_shards;
  const uint32_t numkeys = dictionary.numkeys;

  // Static bucket ownership: bucket_idx % num_thr == tid. -t 1 keeps all
  // buckets on shard 0 in increasing order (bit-identical to prior serial).
  parallel_for(0, num_thr, num_thr, [&](int64_t thread_id_i64) {
    const int thread_id = static_cast<int>(thread_id_i64);
    reorder_encoder_shard &shard =
        aligned_shards_data.at(static_cast<size_t>(thread_id));
    for (auto bucket_idx = static_cast<uint32_t>(thread_id);
         bucket_idx < numkeys; bucket_idx += static_cast<uint32_t>(num_thr)) {
      std::array<int64_t, 2> bucket_range{};
      dictionary.findpos(bucket_range.data(),
                         static_cast<uint64_t>(bucket_idx));
      if (!detail::valid_bucket_range(dictionary, bucket_range.data())) {
        continue;
      }

      // First read in bucket starts a new chain (flag '0'); subsequent reads
      // align at position 0 / shift 0 (flag '1').
      bool first_in_bucket = true;
      for (int64_t pos = bucket_range.at(0); pos < bucket_range.at(1); ++pos) {
        const uint32_t read_id =
            spring::at(dictionary.read_ids(), static_cast<size_t>(pos));
        spring::at(placed_data, read_id) = true;

        shard.orientation_bytes.push_back('d');
        detail::append_binary(shard.order_bytes, read_id);
        shard.flag_bytes.push_back(first_in_bucket ? '0' : '1');
        const int64_t position = 0;
        detail::append_binary(shard.position_bytes, position);
        detail::append_binary(shard.read_length_bytes,
                              spring::at(read_lengths_view, read_id));
        first_in_bucket = false;
      }
    }
  });

  // Reads absent from the dictionary (too short for its key window) become
  // singletons so no reads are silently dropped.
  artifact.singleton_count = 0;
  artifact.singleton_order_bytes.clear();
  for (uint32_t read_id = 0; read_id < reorder_state.numreads; ++read_id) {
    if (!spring::at(placed_data, read_id)) {
      detail::append_binary(artifact.singleton_order_bytes, read_id);
      ++artifact.singleton_count;
    }
  }

  SPRING_LOG_INFO("Reordering done, " +
                  format_uint_with_commas(artifact.singleton_count) +
                  " were unmatched");
}

// Chunk spill and merge paths share global-order bookkeeping and resource
// lifetimes.
// NOLINTBEGIN(readability-function-cognitive-complexity)
template <size_t bitset_size>
auto reorder_main(reorder_input_artifact input_artifact,
                  const compression_params &cp) -> reorder_encoder_artifact {
  auto format_seconds = [](const std::chrono::steady_clock::duration &value) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(3)
           << static_cast<double>(
                  std::chrono::duration_cast<std::chrono::milliseconds>(value)
                      .count()) /
                  kMillisecondsPerSecond;
    return stream.str();
  };

  if (!std::in_range<int>(cp.read_info.max_readlen)) {
    throw std::runtime_error(
        "Reorder maximum read length exceeds supported range.");
  }
  reorder_global<bitset_size> reorder_state(
      static_cast<int>(cp.read_info.max_readlen));
  reorder_state.paired_end = cp.encoding.paired_end;
  reorder_state.available_memory_bytes = cp.encoding.available_memory_bytes;
  std::ranges::copy(cp.encoding.depleted_base_by_stream,
                    reorder_state.depleted_base_by_stream.begin());

  reorder_state.max_readlen = static_cast<int>(cp.read_info.max_readlen);
  reorder_state.num_thr = cp.encoding.num_thr;
  reorder_state.paired_end = cp.encoding.paired_end;
  // Reorder shift policy from read length + --level (see
  // reorder_shift_config.h). Optional SPRING2_MAX_REORDER_SHIFT /
  // SPRING2_REORDER_SHIFT_STEP overrides replace the auto values when valid.
  const auto max_shift_env =
      read_environment_variable("SPRING2_MAX_REORDER_SHIFT");
  const auto shift_step_env =
      read_environment_variable("SPRING2_REORDER_SHIFT_STEP");
  const ReorderShiftSettings shift_settings = compute_reorder_shift_settings(
      reorder_state.max_readlen, cp.encoding.compression_level,
      max_shift_env ? max_shift_env->c_str() : nullptr,
      shift_step_env ? shift_step_env->c_str() : nullptr);
  reorder_state.maxshift = shift_settings.maxshift;
  reorder_state.shift_step = shift_settings.shift_step;

  if (shift_settings.invalid_max_shift_override) {
    SPRING_LOG_INFO(
        "Ignoring invalid SPRING2_MAX_REORDER_SHIFT; using auto maxshift " +
        std::to_string(reorder_state.maxshift));
  } else if (shift_settings.max_shift_overridden) {
    SPRING_LOG_INFO(
        "Reorder maxshift configured by SPRING2_MAX_REORDER_SHIFT: " +
        std::to_string(reorder_state.maxshift) +
        (shift_settings.max_shift_uncapped ? " (uncapped)" : ""));
  }
  if (shift_settings.invalid_shift_step_override) {
    SPRING_LOG_INFO(
        "Ignoring invalid SPRING2_REORDER_SHIFT_STEP; using auto step " +
        std::to_string(reorder_state.shift_step));
  } else if (shift_settings.shift_step_overridden) {
    SPRING_LOG_INFO(
        "Reorder shift step overridden by SPRING2_REORDER_SHIFT_STEP: " +
        std::to_string(reorder_state.shift_step));
  }
  if (!shift_settings.max_shift_overridden &&
      !shift_settings.shift_step_overridden) {
    if (shift_settings.dense) {
      SPRING_LOG_INFO(
          "Reorder shift search: dense (step=" +
          std::to_string(reorder_state.shift_step) +
          ", maxshift=" + std::to_string(reorder_state.maxshift) +
          ", readlen=" + std::to_string(reorder_state.max_readlen) +
          " bp, level=" + std::to_string(cp.encoding.compression_level) + ")");
    } else {
      SPRING_LOG_INFO(
          "Reorder shift search: coarse (step=" +
          std::to_string(reorder_state.shift_step) +
          ", maxshift=" + std::to_string(reorder_state.maxshift) +
          ", readlen=" + std::to_string(reorder_state.max_readlen) +
          " bp, level=" + std::to_string(cp.encoding.compression_level) +
          ", ~" +
          std::to_string((reorder_state.maxshift / reorder_state.shift_step) +
                         1) +
          " iterations vs " + std::to_string(reorder_state.max_readlen / 2) +
          " dense)");
    }
  }
  reorder_state.numreads =
      cp.read_info.num_reads_clean[0] + cp.read_info.num_reads_clean[1];
  reorder_state.numreads_array.at(0) = cp.read_info.num_reads_clean[0];
  reorder_state.numreads_array.at(1) = cp.read_info.num_reads_clean[1];
  reorder_state.numdict =
      (reorder_state.numreads < DICT_SINGLE_STAGE_READ_THRESHOLD)
          ? 1
          : NUM_DICT_REORDER;
  SPRING_LOG_DEBUG("Reorder dictionary configuration: active_dicts=" +
                   std::to_string(reorder_state.numdict) + ", clean_reads=" +
                   format_uint_with_commas(reorder_state.numreads));
  if (reorder_state.num_thr > 1) {
    SPRING_LOG_INFO("Reorder mode: shared-dict parallel (threads=" +
                    std::to_string(reorder_state.num_thr) + ")");
  } else {
    SPRING_LOG_INFO("Reorder mode: deterministic");
  }

  setglobalarrays(reorder_state);

  // Memory-backed reorder uses a 50 M-read floor and may scale up with the
  // memory budget. Disk-backed reorder uses a smaller cap because each chunk
  // also materializes encoded output before spilling it.
  const std::string &spill_dir = cp.encoding.reorder_spill_dir;
  const uint32_t kReorderChunkReads =
      [&spill_dir](uint64_t memory_budget) -> uint32_t {
    const auto env = read_environment_variable("SPRING2_REORDER_CHUNK_SIZE");
    if (env) {
      const auto override_reads =
          static_cast<uint64_t>(std::strtoull(env->c_str(), nullptr, 10));
      // Clamp instead of truncating: a multiple of 2^32 must not become 0.
      if (override_reads > 0) {
        return static_cast<uint32_t>(std::min<uint64_t>(
            override_reads, std::numeric_limits<uint32_t>::max()));
      }
    }
    const reorder_chunk_sizing sizing{
        .available_memory_bytes = memory_budget,
        .bytes_per_read = bitset_size / 8U,
    };
    if (!spill_dir.empty()) {
      return compute_disk_reorder_chunk_reads(sizing);
    }
    return compute_reorder_chunk_reads(sizing);
  }(cp.encoding.available_memory_bytes);
  const uint32_t total0 = reorder_state.numreads_array.at(0);
  const uint32_t total1 = reorder_state.numreads_array.at(1);
  const bool use_chunked = (reorder_state.numreads > kReorderChunkReads);
  if (!spill_dir.empty()) {
    SPRING_LOG_INFO(
        "Disk-backed reorder chunk cap: " +
        format_uint_with_commas(kReorderChunkReads) + " reads (" +
        format_uint_with_commas(cp.encoding.available_memory_bytes >> 20U) +
        " MiB available)");
  } else if (kReorderChunkReads > kDefaultReorderChunkReads) {
    SPRING_LOG_INFO(
        "Reorder chunk cap raised to " +
        format_uint_with_commas(kReorderChunkReads) +
        " reads from memory budget (" +
        format_uint_with_commas(cp.encoding.available_memory_bytes >> 20U) +
        " MiB)");
  }
  if (use_chunked) {
    const uint32_t num_chunks =
        (reorder_state.numreads + kReorderChunkReads - 1) / kReorderChunkReads;
    SPRING_LOG_INFO("Large dataset: splitting " +
                    format_uint_with_commas(reorder_state.numreads) +
                    " reads into " + format_uint_with_commas(num_chunks) +
                    " chunks of up to " +
                    format_uint_with_commas(kReorderChunkReads) +
                    " reads to reduce working-set pressure");
  }

  // In disk_path mode the reorder artifact directory is passed as spill_dir.
  // Spilling streams + singleton sequences per chunk prevents accumulating
  // ~29 GB (streams) + ~7 GB/chunk (singleton_read_bytes) in RAM.
  const bool use_spill = use_chunked && !spill_dir.empty();
  const bool input_streams_on_disk =
      !input_artifact.clean_read_files.at(0).empty();

  // Helpers for writing output files in spill mode (same layout as
  // spill_reorder_encoder_artifact so load_reorder_encoder_artifact can read
  // them without any additional conversion).
  auto spill_write = [&spill_dir](const std::string &name,
                                  const std::string &data) {
    namespace fs = std::filesystem;
    const fs::path path = fs::path(spill_dir) / name;
    fs::create_directories(path.parent_path());
    std::ofstream file(path, spring::binary_open_mode());
    if (!file) {
      throw std::runtime_error("Cannot write spill file: " + path.string());
    }
    if (!data.empty()) {
      write_disk_bytes(file, path, data);
    }
    if (!file) {
      throw std::runtime_error("Failed writing spill file: " + path.string());
    }
  };

  auto spill_append = [&spill_dir](const std::string &name,
                                   const std::string &data, bool append) {
    namespace fs = std::filesystem;
    const fs::path path = fs::path(spill_dir) / name;
    fs::create_directories(path.parent_path());
    const auto mode =
        spring::binary_open_mode(append ? std::ios::app : std::ios::openmode{});
    std::ofstream file(path, mode);
    if (!file) {
      throw std::runtime_error("Cannot write spill file: " + path.string());
    }
    if (!data.empty()) {
      write_disk_bytes(file, path, data);
    }
    if (!file) {
      throw std::runtime_error("Failed writing spill file: " + path.string());
    }
  };

  auto spill_copy_file = [&spill_dir](const std::string &name,
                                      const std::string &source_path) {
    const std::filesystem::path destination =
        std::filesystem::path(spill_dir) / name;
    std::filesystem::create_directories(destination.parent_path());
    std::ifstream input(source_path, spring::binary_open_mode());
    if (!input.is_open()) {
      throw std::runtime_error("Cannot open preprocessing stream: " +
                               source_path);
    }
    std::ofstream output(destination, spring::binary_open_mode());
    if (!output.is_open()) {
      throw std::runtime_error("Cannot write spill file: " +
                               destination.string());
    }
    std::array<char, 1U << 16U> buffer{};
    while (input) {
      input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      const std::streamsize count = input.gcount();
      if (count > 0) {
        write_disk_bytes(
            output, destination,
            std::string_view(buffer.data(), static_cast<std::size_t>(count)));
        if (!output) {
          throw std::runtime_error("Failed writing spill file: " +
                                   destination.string());
        }
      }
    }
    if (input.bad()) {
      throw std::runtime_error("Failed reading preprocessing stream: " +
                               source_path);
    }
  };

  auto read_file_contents = [](const std::string &path) -> std::string {
    std::ifstream input(path, spring::binary_open_mode());
    if (!input.is_open()) {
      throw std::runtime_error("Cannot open preprocessing stream: " + path);
    }
    std::ostringstream contents(std::ios::binary);
    contents << input.rdbuf();
    if (input.bad()) {
      throw std::runtime_error("Failed reading preprocessing stream: " + path);
    }
    return contents.str();
  };

  struct stream_closer {
    void operator()(std::FILE *stream) const noexcept {
      // unique_ptr owns the FILE and invokes this C-API deleter.
      if (std::fclose(stream) != 0) { // NOLINT(cppcoreguidelines-owning-memory)
        std::perror("Failed to close spilled read stream");
      }
    }
  };
  std::unique_ptr<std::FILE, stream_closer> stream_file0;
  std::unique_ptr<std::FILE, stream_closer> stream_file1;
  std::ofstream singleton_read_output;
  std::unique_ptr<BufferedDiskWriter> singleton_read_writer;
  bool created_chunk_streams = false;

  if (use_spill) {
    namespace fs = std::filesystem;
    fs::create_directories(spill_dir);
    const std::string s0 = spill_dir + "/chunk_stream_0.bin";
    const std::string s1 = spill_dir + "/chunk_stream_1.bin";
    if (!input_streams_on_disk) {
      auto write_stream = [](const std::string &path, const std::string &data) {
        std::ofstream file(path, spring::binary_open_mode());
        if (!file) {
          throw std::runtime_error("Cannot spill read stream: " + path);
        }
        if (!data.empty()) {
          write_disk_bytes(file, path, data);
        }
        if (!file) {
          throw std::runtime_error("Failed writing spilled read stream: " +
                                   path);
        }
      };
      write_stream(s0, input_artifact.clean_read_streams.at(0));
      std::string().swap(input_artifact.clean_read_streams.at(0));
      SPRING_LOG_INFO("Spilled read stream 0 (" +
                      std::to_string(fs::file_size(s0) >> 20U) +
                      " MiB) to disk; freed from RAM");
      write_stream(s1, input_artifact.clean_read_streams.at(1));
      std::string().swap(input_artifact.clean_read_streams.at(1));
      SPRING_LOG_INFO("Spilled read stream 1 (" +
                      std::to_string(fs::file_size(s1) >> 20U) +
                      " MiB) to disk; freed from RAM");
      created_chunk_streams = true;
    }
    stream_file0.reset(std::fopen(
        input_streams_on_disk ? input_artifact.clean_read_files.at(0).c_str()
                              : s0.c_str(),
        "rb"));
    stream_file1.reset(std::fopen(
        input_streams_on_disk ? input_artifact.clean_read_files.at(1).c_str()
                              : s1.c_str(),
        "rb"));
    if (!stream_file0 || !stream_file1) {
      throw std::runtime_error(
          "Failed to open spilled stream files for reading.");
    }
    const std::filesystem::path singleton_read_path =
        std::filesystem::path(spill_dir) / "singleton_read_bytes.bin";
    singleton_read_output.open(singleton_read_path, spring::binary_open_mode());
    if (!singleton_read_output) {
      throw std::runtime_error("Cannot write spill file: " +
                               singleton_read_path.string());
    }
    singleton_read_writer = std::make_unique<BufferedDiskWriter>(
        singleton_read_output, singleton_read_path);
  } else if (input_streams_on_disk) {
    stream_file0.reset(
        std::fopen(input_artifact.clean_read_files.at(0).c_str(), "rb"));
    stream_file1.reset(
        std::fopen(input_artifact.clean_read_files.at(1).c_str(), "rb"));
    if (!stream_file0 || !stream_file1) {
      throw std::runtime_error(
          "Failed to open preprocessing streams for reading.");
    }
  }

  reorder_encoder_artifact artifact;
  artifact.aligned_shards.assign(reorder_state.num_thr, {});

  size_t cursor1 = 0;
  size_t cursor2 = 0; // byte cursors into clean_read_streams
  uint32_t done0 = 0;
  uint32_t done1 = 0;
  uint32_t global_offset = 0;
  uint32_t chunk_idx = 0;

  while (done0 < total0 || done1 < total1) {
    const uint32_t rem0 = total0 - done0;
    const uint32_t rem1 = total1 - done1;
    const uint32_t rem = rem0 + rem1;
    const uint32_t chunk_total =
        use_chunked ? std::min(rem, kReorderChunkReads) : rem;
    // Distribute chunk_total proportionally across both streams.
    const uint32_t chunk0 =
        (rem > 0)
            ? std::min(rem0,
                       static_cast<uint32_t>(
                           static_cast<uint64_t>(chunk_total) * rem0 / rem))
            : 0;
    const uint32_t chunk1 = std::min(rem1, chunk_total - chunk0);

    reorder_state.numreads_array.at(0) = chunk0;
    reorder_state.numreads_array.at(1) = chunk1;
    reorder_state.numreads = chunk0 + chunk1;
    reorder_state.numdict =
        (reorder_state.numreads < DICT_SINGLE_STAGE_READ_THRESHOLD)
            ? 1
            : NUM_DICT_REORDER;

    if (use_chunked) {
      SPRING_LOG_INFO("Reorder chunk " +
                      format_uint_with_commas(chunk_idx + 1) + " (" +
                      format_uint_with_commas(reorder_state.numreads) +
                      " reads, global offset " +
                      format_uint_with_commas(global_offset) + ")");
    }

    std::vector<std::bitset<bitset_size>> chunk_read(reorder_state.numreads);
    std::vector<uint16_t> chunk_read_lengths(reorder_state.numreads);

    if (stream_file0 != nullptr) {
      readDnaFileChunkFromFile<bitset_size>(
          chunk_read.data(), chunk_read_lengths.data(), stream_file0.get(),
          stream_file1.get(), reorder_state);
    } else if (use_chunked) {
      readDnaFileChunk<bitset_size>(chunk_read.data(),
                                    chunk_read_lengths.data(), input_artifact,
                                    cursor1, cursor2, reorder_state);
    } else {
      SPRING_LOG_INFO("Reading file");
      readDnaFile<bitset_size>(chunk_read.data(), chunk_read_lengths.data(),
                               input_artifact, reorder_state);
      // Free streams now that all reads are decoded — not used again.
      std::string().swap(input_artifact.clean_read_streams.at(0));
      std::string().swap(input_artifact.clean_read_streams.at(1));
      SPRING_LOG_DEBUG("Freed raw clean-read byte streams after decode.");
    }

    std::array<bbhashdict, NUM_DICT_REORDER> chunk_dict;
    initialize_reorder_dict_ranges(chunk_dict, reorder_state.max_readlen);

    if (reorder_state.numreads > 0) {
      SPRING_LOG_INFO("Building reorder dictionaries");
      const auto dictionary_stage_start = std::chrono::steady_clock::now();
      constructdictionary<bitset_size>(
          chunk_read.data(), chunk_dict.data(), chunk_read_lengths.data(),
          {
              .numdict = reorder_state.numdict,
              .numreads = reorder_state.numreads,
              .bpb = 2,
              .depleted_base_by_stream = reorder_state.depleted_base_by_stream,
              .stream0_read_count = reorder_state.numreads_array.at(0),
              .use_external_mphf = cp.encoding.use_external_mphf,
              .mphf_tmp_dir = cp.encoding.mphf_tmp_dir,
              .available_memory_bytes = cp.encoding.available_memory_bytes,
          });
      const auto dictionary_stage_end = std::chrono::steady_clock::now();
      SPRING_LOG_INFO(
          "Reorder dictionary stage time: " +
          format_seconds(dictionary_stage_end - dictionary_stage_start) + " s");
    }

    const bool use_low_diversity_fast_path =
        reorder_state.numreads > 0 && chunk_dict.at(0).numkeys > 0 &&
        reorder_state.numreads / chunk_dict.at(0).numkeys >
            kLowDiversityReadsPerKeyThreshold;

    SPRING_LOG_INFO("Reordering reads");
    const auto reorder_stage_start = std::chrono::steady_clock::now();
    reorder_encoder_artifact chunk_artifact;
    if (use_low_diversity_fast_path) {
      reorder_fast_low_diversity<bitset_size>(chunk_dict.at(0),
                                              chunk_read_lengths.data(),
                                              reorder_state, chunk_artifact);
    } else {
      reorder<bitset_size>(chunk_read.data(), chunk_dict.data(),
                           chunk_read_lengths.data(), reorder_state,
                           chunk_artifact);
    }
    const auto reorder_stage_end = std::chrono::steady_clock::now();
    SPRING_LOG_INFO("Reorder pass time: " +
                    format_seconds(reorder_stage_end - reorder_stage_start) +
                    " s");

    SPRING_LOG_INFO("Writing to file");
    const auto write_stage_start = std::chrono::steady_clock::now();
    writetofile<bitset_size>(chunk_read.data(), chunk_read_lengths.data(),
                             reorder_state, chunk_artifact);
    const auto write_stage_end = std::chrono::steady_clock::now();
    SPRING_LOG_INFO("Reorder write time: " +
                    format_seconds(write_stage_end - write_stage_start) + " s");

    // A chunk stores its R1 reads followed by its R2 reads. Downstream order
    // correction expects all clean R1 reads followed by all clean R2 reads,
    // so each mate needs its own offset into that global clean-read space.
    const auto global_read_id = [chunk0, done0, done1,
                                 total0](const uint32_t local_id) -> uint32_t {
      return local_id < chunk0 ? done0 + local_id
                               : total0 + done1 + (local_id - chunk0);
    };

    // Merge chunk output in memory or append it to the disk-backed artifact.
    for (int tid = 0; tid < reorder_state.num_thr; ++tid) {
      auto &src = chunk_artifact.aligned_shards.at(static_cast<size_t>(tid));
      if (src.order_bytes.size() % sizeof(uint32_t) != 0) {
        throw std::runtime_error("Reorder chunk order has a partial record.");
      }
      if (use_spill) {
        const std::string prefix =
            "aligned_shards/" + std::to_string(tid) + "/";
        for (size_t k = 0; k < src.order_bytes.size(); k += sizeof(uint32_t)) {
          uint32_t id = 0;
          std::memcpy(&id, src.order_bytes.data() + k, sizeof(id));
          id = global_read_id(id);
          std::memcpy(src.order_bytes.data() + k, &id, sizeof(id));
        }
        const bool append = chunk_idx != 0;
        spill_append(prefix + "read_bytes.bin", src.read_bytes, append);
        spill_append(prefix + "orientation_bytes.bin", src.orientation_bytes,
                     append);
        spill_append(prefix + "flag_bytes.bin", src.flag_bytes, append);
        spill_append(prefix + "position_bytes.bin", src.position_bytes, append);
        spill_append(prefix + "order_bytes.bin", src.order_bytes, append);
        spill_append(prefix + "read_length_bytes.bin", src.read_length_bytes,
                     append);
        continue;
      }

      auto &dst = artifact.aligned_shards.at(static_cast<size_t>(tid));
      dst.read_bytes += src.read_bytes;
      dst.orientation_bytes += src.orientation_bytes;
      dst.flag_bytes += src.flag_bytes;
      dst.position_bytes += src.position_bytes;
      dst.read_length_bytes += src.read_length_bytes;
      for (size_t k = 0; k < src.order_bytes.size(); k += sizeof(uint32_t)) {
        uint32_t id = 0;
        std::memcpy(&id, src.order_bytes.data() + k, sizeof(id));
        id = global_read_id(id);
        detail::append_binary(dst.order_bytes, id);
      }
    }
    artifact.singleton_count += chunk_artifact.singleton_count;
    if (use_spill) {
      // Flush singleton sequences to disk immediately (~7.4 GB per chunk for
      // sc-ATAC datasets) to keep RAM flat across all chunks.
      singleton_read_writer->write(chunk_artifact.singleton_read_bytes);
      std::string().swap(chunk_artifact.singleton_read_bytes);
    } else {
      artifact.singleton_read_bytes += chunk_artifact.singleton_read_bytes;
    }
    if (chunk_artifact.singleton_order_bytes.size() % sizeof(uint32_t) != 0) {
      throw std::runtime_error(
          "Reorder chunk singleton order has a partial record.");
    }
    for (size_t k = 0; k < chunk_artifact.singleton_order_bytes.size();
         k += sizeof(uint32_t)) {
      uint32_t id = 0;
      std::memcpy(&id,
                  std::span<const char>(chunk_artifact.singleton_order_bytes)
                      .subspan(k, sizeof(uint32_t))
                      .data(),
                  sizeof(uint32_t));
      id = global_read_id(id);
      detail::append_binary(artifact.singleton_order_bytes, id);
    }

    done0 += chunk0;
    done1 += chunk1;
    global_offset += reorder_state.numreads;
    ++chunk_idx;
  }

  if (use_spill) {
    singleton_read_writer->flush();
    singleton_read_output.close();
    if (!singleton_read_output) {
      throw std::runtime_error("Failed closing singleton reorder spill file.");
    }
    stream_file0.reset();
    stream_file1.reset();
    if (created_chunk_streams) {
      // Remove the temporary copies now that all chunks are read.
      std::error_code ec;
      std::filesystem::remove(
          std::filesystem::path(spill_dir) / "chunk_stream_0.bin", ec);
      std::filesystem::remove(
          std::filesystem::path(spill_dir) / "chunk_stream_1.bin", ec);
    }

    // Write all remaining in-memory buffers to their spill files.
    // This completes the same layout that spill_reorder_encoder_artifact
    // would produce; the workflow can then load via
    // load_reorder_encoder_artifact.
    spill_write("meta/shard_count.txt", std::to_string(reorder_state.num_thr));
    spill_write("meta/singleton_count.txt",
                std::to_string(artifact.singleton_count));

    spill_write("singleton_order_bytes.bin", artifact.singleton_order_bytes);
    if (!input_artifact.n_read_file.empty()) {
      spill_copy_file("n_read_bytes.bin", input_artifact.n_read_file);
      spill_copy_file("n_read_order_bytes.bin",
                      input_artifact.n_read_order_file);
    } else {
      artifact.n_read_bytes = std::move(input_artifact.n_read_bytes);
      artifact.n_read_order_bytes =
          std::move(input_artifact.n_read_order_bytes);
      spill_write("n_read_bytes.bin", artifact.n_read_bytes);
      spill_write("n_read_order_bytes.bin", artifact.n_read_order_bytes);
    }

    // Signal to the workflow that the full artifact is already on disk.
    artifact.singleton_read_file =
        (std::filesystem::path(spill_dir) / "singleton_read_bytes.bin")
            .string();
    SPRING_LOG_INFO("Done! Reorder artifact pre-spilled to " + spill_dir);
    return artifact;
  }

  if (use_chunked) {
    std::string().swap(input_artifact.clean_read_streams.at(0));
    std::string().swap(input_artifact.clean_read_streams.at(1));
  }

  if (!input_artifact.n_read_file.empty()) {
    artifact.n_read_bytes = read_file_contents(input_artifact.n_read_file);
    artifact.n_read_order_bytes =
        read_file_contents(input_artifact.n_read_order_file);
  } else {
    artifact.n_read_bytes = std::move(input_artifact.n_read_bytes);
    artifact.n_read_order_bytes = std::move(input_artifact.n_read_order_bytes);
  }
  SPRING_LOG_INFO("Done!");
  return artifact;
}
// NOLINTEND(readability-function-cognitive-complexity)

} // namespace spring

#endif // SPRING_READ_REORDERING_IMPL_H_
