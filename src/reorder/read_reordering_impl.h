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
#include "parse_utils.h"
#include "platform.h"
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

namespace gsl {
// The GSL owner annotation preserves the C pointer type while marking
// ownership.
template <typename T> using owner = T;
} // namespace gsl

namespace spring {

inline constexpr size_t kDnaBitsPerBase = 2;
inline constexpr int kDnaWordBits = 64;
inline constexpr int kDnaBasesPerWord =
    kDnaWordBits / static_cast<int>(kDnaBitsPerBase);
inline constexpr size_t kDnaByteValues =
    static_cast<size_t>(std::numeric_limits<uint8_t>::max()) + 1;
inline constexpr uint8_t kDnaCodeT = 3;
inline constexpr uint32_t kSearchProgressWindow = 100000;
inline constexpr int kReorderDictionaryReferenceLength = 100;
inline constexpr int kReorderDictionaryHalfWindow = 32;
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
  // chartobitset uppercases and rejects non-ACGTN before indexing.
  std::vector<std::array<std::bitset<bitset_size>, kDnaByteValues>> basemask;
  std::vector<std::bitset<bitset_size> *> basemask_ptrs;
  explicit reorder_global(int max_readlen_param)
      : max_readlen(max_readlen_param) {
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
          ? (max_readlen / 2) - kReorderDictionaryHalfWindow
          : (max_readlen / 2) - (max_readlen * kReorderDictionaryHalfWindow /
                                 kReorderDictionaryReferenceLength);
  dict.at(0).end = (max_readlen / 2) - 1;
  dict.at(1).start = max_readlen / 2;
  dict.at(1).end = max_readlen > kReorderDictionaryReferenceLength
                       ? (max_readlen / 2) - 1 + kReorderDictionaryHalfWindow
                       : (max_readlen / 2) - 1 +
                             (max_readlen * kReorderDictionaryHalfWindow /
                              kReorderDictionaryReferenceLength);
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
  for (int block_index = 0;
       block_index <
       (static_cast<int>(kDnaBitsPerBase) * readlen / kDnaWordBits) + 1;
       block_index++) {
    std::uint64_t packed_bases =
        (encoded_bases & reorder_state.mask64).to_ullong();
    encoded_bases >>= kDnaWordBits;
    for (int read_index = kDnaBasesPerWord * block_index;
         read_index < (kDnaBasesPerWord * block_index) + kDnaBasesPerWord &&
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

namespace detail {

struct reference_count_update {
  std::reference_wrapper<std::array<std::span<int>, 4>> base_counts;
  std::span<char> oriented_read;
  int shift{0};
  uint16_t current_read_length{0};
  std::reference_wrapper<int> reference_length;
  int max_readlen{0};
};

inline auto reference_base_index(uint8_t base) -> unsigned {
  constexpr unsigned kReferenceBaseIndexMask = 0x06U;
  return (base & kReferenceBaseIndexMask) >> 1U;
}

inline void update_reverse_refcount(reference_count_update update) {
  auto &base_counts = update.base_counts.get();
  const auto oriented_read_view = update.oriented_read;
  const int shift = update.shift;
  const auto current_read_length = update.current_read_length;
  auto &reference_length = update.reference_length.get();
  if (current_read_length - shift >= reference_length) {
    // Walk downwards because the source and destination may overlap.
    for (int ref_index = current_read_length - shift - 1;
         ref_index >= current_read_length - shift - reference_length;
         ref_index--) {
      for (int base_index = 0; base_index < 4; base_index++) {
        spring::at(base_counts.at(base_index), ref_index) = spring::at(
            base_counts.at(base_index),
            ref_index - (current_read_length - shift - reference_length));
      }
      spring::at(base_counts.at(reference_base_index(static_cast<uint8_t>(
                     spring::at(oriented_read_view, ref_index)))),
                 ref_index) += 1;
    }
    for (int ref_index = 0;
         ref_index < current_read_length - shift - reference_length;
         ref_index++) {
      for (int base_index = 0; base_index < 4; base_index++) {
        spring::at(base_counts.at(base_index), ref_index) = 0;
      }
      spring::at(base_counts.at(reference_base_index(static_cast<uint8_t>(
                     spring::at(oriented_read_view, ref_index)))),
                 ref_index) = 1;
    }
    for (int ref_index = current_read_length - shift;
         std::cmp_less(ref_index, current_read_length); ref_index++) {
      for (int base_index = 0; base_index < 4; base_index++) {
        spring::at(base_counts.at(base_index), ref_index) = 0;
      }
      spring::at(base_counts.at(reference_base_index(static_cast<uint8_t>(
                     spring::at(oriented_read_view, ref_index)))),
                 ref_index) = 1;
    }
    reference_length = current_read_length;
  } else if (reference_length + shift <= update.max_readlen) {
    for (int ref_index = reference_length - current_read_length + shift;
         ref_index < reference_length; ref_index++) {
      spring::at(
          base_counts.at(reference_base_index(static_cast<uint8_t>(spring::at(
              oriented_read_view,
              ref_index - (reference_length - current_read_length + shift))))),
          ref_index) += 1;
    }
    for (int ref_index = reference_length; ref_index < reference_length + shift;
         ref_index++) {
      for (int base_index = 0; base_index < 4; base_index++) {
        spring::at(base_counts.at(base_index), ref_index) = 0;
      }
      spring::at(
          base_counts.at(reference_base_index(static_cast<uint8_t>(spring::at(
              oriented_read_view,
              ref_index - (reference_length - current_read_length + shift))))),
          ref_index) = 1;
    }
    reference_length = reference_length + shift;
  } else {
    for (int ref_index = 0; ref_index < update.max_readlen - shift;
         ref_index++) {
      for (int base_index = 0; base_index < 4; base_index++) {
        spring::at(base_counts.at(base_index), ref_index) = spring::at(
            base_counts.at(base_index),
            ref_index + (reference_length + shift - update.max_readlen));
      }
    }
    for (int ref_index = update.max_readlen - current_read_length;
         ref_index < update.max_readlen - shift; ref_index++) {
      spring::at(
          base_counts.at(reference_base_index(static_cast<uint8_t>(spring::at(
              oriented_read_view,
              ref_index - (update.max_readlen - current_read_length))))),
          ref_index) += 1;
    }
    for (int ref_index = update.max_readlen - shift;
         ref_index < update.max_readlen; ref_index++) {
      for (int base_index = 0; base_index < 4; base_index++) {
        spring::at(base_counts.at(base_index), ref_index) = 0;
      }
      spring::at(
          base_counts.at(reference_base_index(static_cast<uint8_t>(spring::at(
              oriented_read_view,
              ref_index - (update.max_readlen - current_read_length))))),
          ref_index) = 1;
    }
    reference_length = update.max_readlen;
  }
}

} // namespace detail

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
  const auto base_to_index = detail::reference_base_index;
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
      detail::update_reverse_refcount({
          .base_counts = base_counts,
          .oriented_read = oriented_read_view,
          .shift = shift,
          .current_read_length = current_read_length,
          .reference_length = reference_length,
          .max_readlen = reorder_state.max_readlen,
      });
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
    const bbhashdict &dictionary = spring::at(dictionaries, dictionary_index);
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
    if (slot_stage) {
      dictionary.prefetch_lookup_slot(key);
    } else {
      dictionary.prefetch_lookup_pilot(key);
    }
  }
}

template <size_t bitset_size> struct reorder_candidate_search {
  std::reference_wrapper<const std::bitset<bitset_size>> ref;
  std::reference_wrapper<
      const std::vector<std::vector<std::bitset<bitset_size>>>>
      length_masks;
  std::span<uint16_t> read_lengths;
  std::span<uint8_t> remaining_reads;
  std::span<std::bitset<bitset_size>> reads;
  std::span<SpringMutex> read_locks;
  std::reference_wrapper<uint32_t> matched_read_id;
  reorder_worker_context worker{};
  int max_readlen{0};
  int ref_len{0};
  int shift{0};
  bool use_reverse_match{false};
  bool mutate_dict{false};
  bool claim{false};
};

template <size_t bitset_size>
auto scan_reorder_candidates(
    std::span<const uint32_t> candidates,
    const reorder_candidate_search<bitset_size> &search) -> bool {
  constexpr size_t kCandidatePrefetch = 4;
  for (size_t ahead = 0;
       ahead < std::min(kCandidatePrefetch, candidates.size()); ++ahead) {
    prefetch_for_read(search.reads.data() + spring::at(candidates, ahead));
  }
  size_t candidate_index = 0;
  int64_t considered = 0;
  for (const uint32_t read_id : candidates) {
    if (candidate_index + kCandidatePrefetch < candidates.size()) {
      prefetch_for_read(
          search.reads.data() +
          spring::at(candidates, candidate_index + kCandidatePrefetch));
    }
    ++candidate_index;
    if (considered >= MAX_SEARCH_REORDER) {
      break;
    }
    if (!search.mutate_dict &&
        !owns_read(read_id, search.worker.id, search.worker.count)) {
      continue;
    }
    if (!is_remaining_read(search.remaining_reads, read_id)) {
      continue;
    }
    ++considered;

    const std::bitset<bitset_size> &length_mask =
        !search.use_reverse_match
            ? search.length_masks.get().at(0).at(
                  search.max_readlen -
                  std::min<int>(search.ref_len - search.shift,
                                spring::at(search.read_lengths, read_id)))
            : search.length_masks.get()
                  .at(search.shift)
                  .at(search.max_readlen -
                      std::min<int>(search.ref_len + search.shift,
                                    spring::at(search.read_lengths, read_id)));
    if (masked_hamming_dna(hamming_inputs<bitset_size>{
            .ref = search.ref.get(),
            .read = spring::at(search.reads, read_id),
            .length_mask = length_mask,
        }) > THRESH_REORDER) {
      continue;
    }
    if (!search.claim) {
      search.matched_read_id.get() = read_id;
      return true;
    }
    if (search.mutate_dict) {
      if (!spring::at(search.read_locks, lock_shard(read_id)).try_lock()) {
        continue;
      }
      const bool available = is_remaining_read(search.remaining_reads, read_id);
      if (available) {
        clear_remaining_read(search.remaining_reads, read_id);
        search.matched_read_id.get() = read_id;
      }
      spring::at(search.read_locks, lock_shard(read_id)).unlock();
      if (available) {
        return true;
      }
    } else {
      clear_remaining_read(search.remaining_reads, read_id);
      search.matched_read_id.get() = read_id;
      return true;
    }
  }
  return false;
}

struct reorder_secondary_bucket {
  std::span<const uint32_t> ids;
  int64_t end{0};
  int64_t count{0};
};

template <typename Secondary>
auto scan_reorder_secondary(
    const Secondary &secondary,
    const reorder_candidate_search<kDnaWordBits> &search,
    const std::bitset<kDnaWordBits> &index_mask,
    const reorder_secondary_bucket &bucket, SpringMutex &dictionary_lock)
    -> bool {
  const auto &length_mask =
      !search.use_reverse_match
          ? search.length_masks.get().at(0).at(
                search.max_readlen -
                std::min<int>(search.ref_len - search.shift,
                              search.max_readlen))
          : search.length_masks.get()
                .at(search.shift)
                .at(search.max_readlen -
                    std::min<int>(search.ref_len + search.shift,
                                  search.max_readlen));
  const uint32_t first_id = spring::at(bucket.ids, bucket.end - bucket.count);
  const uint32_t last_id = spring::at(bucket.ids, bucket.end - 1);
  dictionary_lock.unlock();
  return secondary.find(
      search.ref.get().to_ullong(), (length_mask & ~index_mask).to_ullong(),
      first_id, last_id, [&](uint32_t read_id) {
        if (!is_remaining_read(search.remaining_reads, read_id) ||
            !spring::at(search.read_locks, lock_shard(read_id)).try_lock()) {
          return false;
        }
        const bool available =
            is_remaining_read(search.remaining_reads, read_id);
        if (available) {
          clear_remaining_read(search.remaining_reads, read_id);
          search.matched_read_id.get() = read_id;
        }
        spring::at(search.read_locks, lock_shard(read_id)).unlock();
        return available;
      });
}

inline auto dictionary_window_matches(const bbhashdict &dictionary,
                                      const probe_target &target) -> bool {
  if (!target.reverse) {
    return dictionary.end + target.shift < target.ref_len;
  }
  return dictionary.end < target.ref_len + target.shift &&
         dictionary.start > target.shift;
}

inline auto lock_candidate_bucket(const bbhashdict &dictionary,
                                  uint64_t bucket_start_index,
                                  std::span<SpringMutex> dictionary_locks,
                                  bool lock_dict) -> bool {
  if (bucket_start_index >= dictionary.numkeys ||
      dictionary.is_empty_bin(bucket_start_index)) {
    return false;
  }
  return !lock_dict ||
         spring::at(dictionary_locks, lock_shard(bucket_start_index))
             .try_lock();
}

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
    reorder_worker_context worker, const bool mutate_dict,
    const bool claim = true) -> bool {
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
  const reorder_candidate_search<bitset_size> candidate_search{
      .ref = ref,
      .length_masks = length_masks,
      .read_lengths = read_lengths_view,
      .remaining_reads = remaining_reads_view,
      .reads = reads_view,
      .read_locks = read_locks_view,
      .matched_read_id = matched_read_id,
      .worker = worker,
      .max_readlen = reorder_state.max_readlen,
      .ref_len = ref_len,
      .shift = shift,
      .use_reverse_match = use_reverse_match,
      .mutate_dict = mutate_dict,
      .claim = claim,
  };
  const int maxsearch = MAX_SEARCH_REORDER;
  std::bitset<bitset_size> masked_ref_bits;
  uint64_t lookup_key = 0;
  std::array<int64_t, 2> bucket_range{};
  uint64_t bucket_start_index = 0;
  bool found_match = false;
  for (int dictionary_index = 0; dictionary_index < reorder_state.numdict;
       dictionary_index++) {
    if (!dictionary_window_matches(spring::at(dict_view, dictionary_index),
                                   {
                                       .shift = shift,
                                       .ref_len = ref_len,
                                       .reverse = use_reverse_match,
                                   })) {
      continue;
    }
    masked_ref_bits = ref & index_masks.at(dictionary_index);
    lookup_key =
        (masked_ref_bits >> 2 * spring::at(dict_view, dictionary_index).start)
            .to_ullong();
    bucket_start_index =
        spring::at(dict_view, dictionary_index).lookup(lookup_key);
    // claim=false probes are read-only. Taking try_lock (and skipping on
    // failure) under concurrent probes races and can drop the earliest shift
    // hit, breaking -t 1 bit-identical compress.
    const bool lock_dict = mutate_dict && claim;
    // Empty flags only transition to set during reordering; recheck after lock.
    if (!lock_candidate_bucket(spring::at(dict_view, dictionary_index),
                               bucket_start_index, dict_locks_view,
                               lock_dict)) {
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
    if constexpr (bitset_size == kDnaWordBits) {
      const auto *secondary =
          locks.secondary.empty()
              ? nullptr
              : spring::at(locks.secondary,
                           static_cast<std::size_t>(dictionary_index))
                    .bucket(bucket_start_index);
      if (secondary != nullptr && mutate_dict && claim) {
        found_match = scan_reorder_secondary(
            *secondary, candidate_search, index_masks.at(dictionary_index),
            {
                .ids = spring::at(dict_view, dictionary_index).read_ids(),
                .end = bucket_end,
                .count = to_copy,
            },
            spring::at(dict_locks_view,
                       detail::lock_shard(bucket_start_index)));
        if (found_match) {
          break;
        }
        continue;
      }
    }
    const auto scan_snapshot = [&](std::span<uint32_t> candidates) {
      for (int64_t i = 0; i < to_copy; ++i) {
        spring::at(candidates, static_cast<size_t>(i)) =
            spring::at(spring::at(dict_view, dictionary_index).read_ids(),
                       static_cast<size_t>(bucket_end - 1 - i));
      }
      if (lock_dict) {
        spring::at(dict_locks_view, detail::lock_shard(bucket_start_index))
            .unlock();
      }
      // Dead slots do not exhaust the search budget.
      return scan_reorder_candidates<bitset_size>(candidates, candidate_search);
    };
    // Most buckets are tiny, so keep the snapshot on the stack.
    constexpr size_t kInlineCandidates = 32;
    if (std::cmp_less_equal(to_copy, kInlineCandidates)) {
      std::array<uint32_t, kInlineCandidates> inline_candidates{};
      found_match = scan_snapshot(std::span<uint32_t>(inline_candidates)
                                      .first(static_cast<size_t>(to_copy)));
    } else {
      std::vector<uint32_t> heap_candidates(static_cast<size_t>(to_copy));
      found_match = scan_snapshot(heap_candidates);
    }

    if (found_match == 1) {
      break;
    }
  }
  return found_match;
}

using pending_reorder_deletions =
    std::array<std::list<std::pair<uint32_t, uint64_t>>, NUM_DICT_REORDER>;

inline void flush_reorder_deletions(
    pending_reorder_deletions &pending, std::span<bbhashdict> dictionaries,
    std::span<SpringMutex> dictionary_locks,
    std::array<ReorderSecondaryIndex, NUM_DICT_REORDER> &secondary_indexes) {
  std::array<int64_t, 2> bucket_range{};
  for (size_t dictionary_index = 0; dictionary_index < dictionaries.size();
       ++dictionary_index) {
    auto &dictionary = spring::at(dictionaries, dictionary_index);
    auto &deletions = pending.at(dictionary_index);
    for (auto it = deletions.begin(); it != deletions.end();) {
      const auto [read_id, bucket_start] = *it;
      auto &bucket_lock =
          spring::at(dictionary_locks, lock_shard(bucket_start));
      if (!bucket_lock.try_lock()) {
        ++it;
        continue;
      }
      dictionary.findpos(bucket_range.data(), bucket_start);
      if (!valid_bucket_range(dictionary, bucket_range.data())) {
        dictionary.mark_empty_bin(bucket_start);
        it = deletions.erase(it);
        bucket_lock.unlock();
        continue;
      }
      dictionary.remove(bucket_range.data(), bucket_start, read_id);
      secondary_indexes.at(dictionary_index).erase(bucket_start, read_id);
      it = deletions.erase(it);
      bucket_lock.unlock();
    }
  }
}

struct reorder_read_to_remove {
  uint32_t id{0};
  uint16_t length{0};
};

template <size_t bitset_size>
void remove_reorder_read(
    const std::bitset<bitset_size> &read, reorder_read_to_remove current,
    std::span<bbhashdict> dictionaries,
    const std::vector<std::bitset<bitset_size>> &index_masks,
    std::span<SpringMutex> dictionary_locks,
    std::array<ReorderSecondaryIndex, NUM_DICT_REORDER> &secondary_indexes,
    pending_reorder_deletions &pending) {
  std::array<int64_t, 2> bucket_range{};
  for (size_t index = 0; index < dictionaries.size(); ++index) {
    auto &dictionary = spring::at(dictionaries, index);
    if (dictionary.numkeys == 0 ||
        std::cmp_less_equal(current.length, dictionary.end)) {
      continue;
    }
    const auto masked = read & index_masks.at(index);
    const uint64_t key = (masked >> 2 * dictionary.start).to_ullong();
    const uint64_t bucket_start = (*dictionary.bphf)(key);
    if (bucket_start >= dictionary.numkeys ||
        dictionary.is_empty_bin(bucket_start)) {
      continue;
    }
    auto &bucket_lock = spring::at(dictionary_locks, lock_shard(bucket_start));
    if (!bucket_lock.try_lock()) {
      pending.at(index).emplace_back(current.id, bucket_start);
      continue;
    }
    dictionary.findpos(bucket_range.data(), bucket_start);
    if (!valid_bucket_range(dictionary, bucket_range.data())) {
      dictionary.mark_empty_bin(bucket_start);
      bucket_lock.unlock();
      continue;
    }
    dictionary.remove(bucket_range.data(), bucket_start, current.id);
    secondary_indexes.at(index).erase(bucket_start, current.id);
    bucket_lock.unlock();
  }
}

inline auto claim_reorder_seed(std::span<uint8_t> remaining_reads,
                               std::span<SpringMutex> remaining_locks,
                               std::span<SpringMutex> read_locks,
                               uint32_t read_id, bool mutate_dict) -> bool {
  if (mutate_dict) {
    auto &remaining_lock = spring::at(remaining_locks, lock_shard(read_id));
    auto &read_lock = spring::at(read_locks, lock_shard(read_id));
    remaining_lock.lock();
    read_lock.lock();
    const bool available = is_remaining_read(remaining_reads, read_id);
    if (available) {
      clear_remaining_read(remaining_reads, read_id);
    }
    read_lock.unlock();
    remaining_lock.unlock();
    return available;
  }
  if (is_remaining_read(remaining_reads, read_id)) {
    clear_remaining_read(remaining_reads, read_id);
    return true;
  }
  return false;
}

struct reorder_seed_cursor {
  int64_t start{0};
  int64_t stride{0};
};

inline auto find_reorder_seed(std::span<uint8_t> remaining_reads,
                              std::span<SpringMutex> remaining_locks,
                              std::span<SpringMutex> read_locks,
                              reorder_seed_cursor cursor, bool mutate_dict)
    -> int64_t {
  for (int64_t read_id = cursor.start;
       read_id >= 0 && std::cmp_less(read_id, remaining_reads.size());
       read_id += cursor.stride) {
    if (claim_reorder_seed(remaining_reads, remaining_locks, read_locks,
                           static_cast<uint32_t>(read_id), mutate_dict)) {
      return read_id;
    }
  }
  return -1;
}

inline auto last_reorder_owned_read(uint32_t count,
                                    reorder_worker_context worker) -> int64_t {
  int64_t read_id = static_cast<int64_t>(count) - 1;
  while (read_id >= 0 &&
         !owns_read(static_cast<uint32_t>(read_id), worker.id, worker.count)) {
    --read_id;
  }
  return read_id;
}

inline void append_unmatched_reorder_seed(std::string &output,
                                          bool previous_unmatched,
                                          int64_t previous_read_id) {
  if (previous_unmatched) {
    append_binary(output, static_cast<uint32_t>(previous_read_id));
  }
}

inline void drain_reorder_singletons(std::span<uint8_t> remaining_reads,
                                     std::span<SpringMutex> read_locks,
                                     reorder_worker_context worker,
                                     bool mutate_dict, uint32_t &unmatched,
                                     std::string &output) {
  for (int64_t read_id = worker.id;
       std::cmp_less(read_id, remaining_reads.size());
       read_id += worker.count) {
    const auto rid = static_cast<uint32_t>(read_id);
    if (!is_remaining_read(remaining_reads, rid)) {
      continue;
    }
    if (mutate_dict) {
      auto &read_lock = spring::at(read_locks, lock_shard(read_id));
      if (!read_lock.try_lock()) {
        continue;
      }
      const bool still_remaining = is_remaining_read(remaining_reads, rid);
      if (still_remaining) {
        clear_remaining_read(remaining_reads, rid);
        ++unmatched;
      }
      read_lock.unlock();
      if (still_remaining) {
        append_binary(output, rid);
      }
    } else {
      clear_remaining_read(remaining_reads, rid);
      ++unmatched;
      append_binary(output, rid);
    }
  }
}

struct reorder_progress_report {
  uint32_t numreads{0};
  uint32_t unmatched_in_window{0};
};

struct reorder_progress_state {
  std::chrono::steady_clock::time_point start{std::chrono::steady_clock::now()};
  std::chrono::steady_clock::time_point last_log{start};
  std::mutex mutex;
  std::atomic<uint32_t> placed_total{0};

  auto report(reorder_progress_report snapshot) -> bool {
    const uint32_t numreads = snapshot.numreads;
    const uint32_t placed = placed_total.load(std::memory_order_relaxed);
    if (auto *progress = ProgressBar::GlobalInstance();
        progress != nullptr && numreads > 0) {
      progress->update(std::min(1.0F, static_cast<float>(placed) /
                                          static_cast<float>(numreads)));
    }
    {
      std::scoped_lock const lock(mutex);
      const auto now = std::chrono::steady_clock::now();
      if (now - last_log >= std::chrono::seconds(kSecondsPerMinute)) {
        last_log = now;
        const auto elapsed_s =
            std::chrono::duration_cast<std::chrono::seconds>(now - start)
                .count();
        spring::Logger::log_info_lazy([&]() -> decltype(auto) {
          return ("Reorder pass: " +
                  format_uint_with_commas(std::min(placed, numreads)) + "/" +
                  format_uint_with_commas(numreads) + " reads, " +
                  std::to_string(elapsed_s) + " s elapsed");
        });
      }
    }
    return static_cast<float>(snapshot.unmatched_in_window) >
           STOP_CRITERIA_REORDER * kSearchProgressWindow;
  }
};

template <size_t bitset_size>
void build_reorder_secondary_indexes(
    const reorder_global<bitset_size> &state,
    std::span<bbhashdict> dictionaries,
    std::span<std::bitset<bitset_size>> reads, std::span<uint16_t> read_lengths,
    const std::vector<std::vector<std::bitset<bitset_size>>> &length_masks,
    const std::vector<std::bitset<bitset_size>> &index_masks,
    std::array<ReorderSecondaryIndex, NUM_DICT_REORDER> &indexes) {
  if constexpr (bitset_size == kDnaWordBits) {
    constexpr uint64_t kMaxSecondaryIndexBytes = 512ULL << 20U;
    constexpr uint64_t kMemoryBudgetDivisor = 64;
    uint64_t budget =
        std::min(kMaxSecondaryIndexBytes,
                 state.available_memory_bytes / kMemoryBudgetDivisor);
    const uint64_t initial_budget = budget;
    if (std::ranges::all_of(read_lengths, [&](uint16_t length) {
          return length == state.max_readlen;
        })) {
      for (int i = 0; i < state.numdict; ++i) {
        indexes.at(static_cast<std::size_t>(i))
            .build(spring::at(dictionaries, i), reads, budget,
                   (length_masks.at(0).at(0) & ~index_masks.at(i)).to_ullong());
      }
      const auto bucket_count = std::accumulate(
          indexes.begin(), indexes.end(), std::size_t{0},
          [](std::size_t total, const ReorderSecondaryIndex &index) {
            return total + index.bucket_count();
          });
      if (bucket_count != 0) {
        spring::Logger::log_info_lazy([&]() -> decltype(auto) {
          return ("Reorder secondary index: " +
                  format_uint_with_commas(bucket_count) + " buckets, " +
                  format_uint_with_commas(initial_budget - budget) + " bytes");
        });
      }
    }
  }
}

template <size_t bitset_size> struct reorder_shift_search {
  std::reference_wrapper<const reorder_global<bitset_size>> state;
  std::reference_wrapper<const std::vector<std::bitset<bitset_size>>>
      index_masks;
  std::reference_wrapper<
      const std::vector<std::vector<std::bitset<bitset_size>>>>
      length_masks;
  reorder_search_locks locks;
  uint16_t *read_lengths{nullptr};
  uint8_t *remaining_reads{nullptr};
  std::bitset<bitset_size> *reads{nullptr};
  bbhashdict *dictionaries{nullptr};
  reorder_worker_context worker{};
  int reference_length{0};
  bool mutate_dict{false};
};

struct reorder_shift_match {
  uint32_t read_id{0};
  int shift{0};
  bool reverse{false};
  bool found{false};
};

struct reorder_prefetch_step {
  int shift{0};
  bool slot_stage{false};
};

template <size_t bitset_size>
auto search_reorder_shifts(reorder_reference_bits<bitset_size> references,
                           const reorder_shift_search<bitset_size> &search)
    -> reorder_shift_match {
  const auto &state = search.state.get();
  const auto &index_masks = search.index_masks.get();
  const auto &length_masks = search.length_masks.get();
  std::bitset<bitset_size> fwd = references.forward.get();
  std::bitset<bitset_size> rev = references.reverse.get();
  const int shift_step = state.shift_step;
  const int num_steps = (state.maxshift + shift_step - 1) / shift_step;
  constexpr int kPilotAhead = 4;
  constexpr int kSlotAhead = 2;
  constexpr uint32_t kLookaheadMinKeys = 1U << 20U;
  const std::span<const bbhashdict> dict_ahead(search.dictionaries,
                                               state.numdict);
  const bool lookahead_enabled =
      std::ranges::any_of(dict_ahead, [](const bbhashdict &dictionary) -> bool {
        return dictionary.numkeys >= kLookaheadMinKeys;
      });
  const auto prefetch_ahead = [&](reorder_reference_bits<bitset_size> ahead,
                                  reorder_prefetch_step step) {
    if (!lookahead_enabled || step.shift >= state.maxshift) {
      return;
    }
    prefetch_shift_probes<bitset_size>(ahead.forward.get(), index_masks,
                                       dict_ahead,
                                       {
                                           .shift = step.shift,
                                           .ref_len = search.reference_length,
                                           .reverse = false,
                                       },
                                       step.slot_stage);
    prefetch_shift_probes<bitset_size>(ahead.reverse.get(), index_masks,
                                       dict_ahead,
                                       {
                                           .shift = step.shift,
                                           .ref_len = search.reference_length,
                                           .reverse = true,
                                       },
                                       step.slot_stage);
  };
  std::bitset<bitset_size> pilot_fwd = references.forward.get();
  std::bitset<bitset_size> pilot_rev = references.reverse.get();
  std::bitset<bitset_size> slot_fwd;
  std::bitset<bitset_size> slot_rev;
  if (lookahead_enabled) {
    for (int warm = 0; warm < kPilotAhead; ++warm) {
      prefetch_ahead({.forward = pilot_fwd, .reverse = pilot_rev},
                     {.shift = warm * shift_step, .slot_stage = false});
      pilot_fwd >>= 2 * shift_step;
      pilot_rev <<= 2 * shift_step;
    }
    slot_fwd = references.forward.get() >> (2 * shift_step * kSlotAhead);
    slot_rev = references.reverse.get() << (2 * shift_step * kSlotAhead);
  }
  for (int step_index = 0; step_index < num_steps; ++step_index) {
    const int shift = step_index * shift_step;
    if (shift >= state.maxshift) {
      break;
    }
    if (lookahead_enabled) {
      prefetch_ahead({.forward = pilot_fwd, .reverse = pilot_rev},
                     {
                         .shift = shift + (kPilotAhead * shift_step),
                         .slot_stage = false,
                     });
      prefetch_ahead({.forward = slot_fwd, .reverse = slot_rev},
                     {
                         .shift = shift + (kSlotAhead * shift_step),
                         .slot_stage = true,
                     });
      pilot_fwd >>= 2 * shift_step;
      pilot_rev <<= 2 * shift_step;
      slot_fwd >>= 2 * shift_step;
      slot_rev <<= 2 * shift_step;
    }
    uint32_t probe_id = 0;
    if (search_match<bitset_size>(
            fwd, index_masks, search.locks, length_masks, search.read_lengths,
            search.remaining_reads, search.reads, search.dictionaries, probe_id,
            false, shift, search.reference_length, state, search.worker,
            search.mutate_dict, /*claim=*/true)) {
      return {
          .read_id = probe_id,
          .shift = shift,
          .reverse = false,
          .found = true,
      };
    }
    if (search_match<bitset_size>(
            rev, index_masks, search.locks, length_masks, search.read_lengths,
            search.remaining_reads, search.reads, search.dictionaries, probe_id,
            true, shift, search.reference_length, state, search.worker,
            search.mutate_dict, /*claim=*/true)) {
      return {
          .read_id = probe_id,
          .shift = shift,
          .reverse = true,
          .found = true,
      };
    }
    fwd >>= 2 * shift_step;
    rev <<= 2 * shift_step;
  }
  return {};
}

struct reorder_match_outputs {
  std::reference_wrapper<std::string> orientation;
  std::reference_wrapper<std::string> flags;
  std::reference_wrapper<std::string> positions;
  std::reference_wrapper<std::string> order;
  std::reference_wrapper<std::string> read_lengths;
};

template <size_t bitset_size> struct reorder_match_context {
  std::reference_wrapper<const reorder_global<bitset_size>> state;
  reorder_reference_bits<bitset_size> references;
  std::reference_wrapper<std::array<std::span<int>, 4>> base_counts;
  std::span<std::bitset<bitset_size>> reads;
  std::span<uint16_t> read_lengths;
  std::reference_wrapper<int> reference_length;
  std::reference_wrapper<int64_t> reference_position;
  std::reference_wrapper<int64_t> current_position;
  reorder_match_outputs outputs;
  uint32_t previous_read_id{0};
  bool previous_unmatched{false};
  bool left_search{false};
};

template <size_t bitset_size>
void apply_reorder_match(const reorder_shift_match &match,
                         const reorder_match_context<bitset_size> &context) {
  auto &reference_length = context.reference_length.get();
  auto &reference_position = context.reference_position.get();
  auto &current_position = context.current_position.get();
  const int previous_reference_length = reference_length;
  const uint32_t read_id = match.read_id;
  updaterefcount<bitset_size>(spring::at(context.reads, read_id),
                              context.references, context.base_counts.get(),
                              false, match.reverse, match.shift,
                              spring::at(context.read_lengths, read_id),
                              reference_length, context.state.get());
  if (!match.reverse) {
    if (!context.left_search) {
      current_position = reference_position + match.shift;
      reference_position = current_position;
    } else {
      current_position = reference_position + previous_reference_length -
                         match.shift -
                         spring::at(context.read_lengths, read_id);
      reference_position = reference_position + previous_reference_length -
                           match.shift - reference_length;
    }
  } else {
    if (!context.left_search) {
      current_position = reference_position + previous_reference_length +
                         match.shift -
                         spring::at(context.read_lengths, read_id);
      reference_position = reference_position + previous_reference_length +
                           match.shift - reference_length;
    } else {
      current_position = reference_position - match.shift;
      reference_position = current_position;
    }
  }
  if (context.previous_unmatched) {
    context.outputs.orientation.get().push_back('d');
    append_binary(context.outputs.order.get(), context.previous_read_id);
    context.outputs.flags.get().push_back('0');
    int64_t const zero = 0;
    append_binary(context.outputs.positions.get(), zero);
    append_binary(context.outputs.read_lengths.get(),
                  spring::at(context.read_lengths, context.previous_read_id));
  }
  context.outputs.orientation.get().push_back(
      match.reverse != context.left_search ? 'r' : 'd');
  append_binary(context.outputs.order.get(), read_id);
  context.outputs.flags.get().push_back('1');
  append_binary(context.outputs.positions.get(), current_position);
  append_binary(context.outputs.read_lengths.get(),
                spring::at(context.read_lengths, read_id));
}

template <size_t bitset_size> struct reorder_worker_shared {
  std::reference_wrapper<const reorder_global<bitset_size>> state;
  std::span<std::bitset<bitset_size>> reads;
  std::span<bbhashdict> dictionaries;
  std::span<uint16_t> read_lengths;
  std::span<uint8_t> remaining_reads;
  std::span<SpringMutex> dictionary_locks;
  std::span<SpringMutex> read_locks;
  std::span<SpringMutex> remaining_locks;
  std::reference_wrapper<const std::vector<std::bitset<bitset_size>>>
      index_masks;
  std::reference_wrapper<
      const std::vector<std::vector<std::bitset<bitset_size>>>>
      length_masks;
  std::reference_wrapper<std::array<ReorderSecondaryIndex, NUM_DICT_REORDER>>
      secondary_indexes;
  std::reference_wrapper<std::vector<uint32_t>> unmatched_counts;
  std::reference_wrapper<std::vector<std::string>> singleton_order_buffers;
  std::reference_wrapper<std::vector<reorder_encoder_shard>> aligned_shards;
  mutable reorder_progress_state progress;
  int num_threads{0};
  bool mutate_dict{false};
};

template <size_t bitset_size>
void run_reorder_worker(int64_t thread_id_i64,
                        const reorder_worker_shared<bitset_size> &shared) {
  const auto &reorder_state = shared.state.get();
  const auto read_view = shared.reads;
  const auto dict_view = shared.dictionaries;
  const auto read_lengths_view = shared.read_lengths;
  const auto remaining_reads_view = shared.remaining_reads;
  const auto dict_locks_data_view = shared.dictionary_locks;
  const auto read_locks_data_view = shared.read_locks;
  const auto remaining_read_lock_data_view = shared.remaining_locks;
  const auto &index_masks_data = shared.index_masks.get();
  const auto &length_masks_data = shared.length_masks.get();
  auto &secondary_indexes = shared.secondary_indexes.get();
  auto &unmatched_counts_data = shared.unmatched_counts.get();
  auto &singleton_order_buffers_data = shared.singleton_order_buffers.get();
  auto &aligned_shards_data = shared.aligned_shards.get();
  auto &progress = shared.progress;
  const int num_thr = shared.num_threads;
  const bool mutate_dict = shared.mutate_dict;
  auto *read_lengths = read_lengths_view.data();
  auto *remaining_reads = remaining_reads_view.data();
  auto *read = read_view.data();
  auto *dict = dict_view.data();
  const int thread_id = static_cast<int>(thread_id_i64);
  const int64_t scan_stride = num_thr;
  bool done = false;
  int64_t remaining_read_scan = detail::last_reorder_owned_read(
      reorder_state.numreads, {.id = thread_id, .count = num_thr});
  std::string orientation_output;
  std::string flag_output;
  std::string position_output;
  std::string order_output;
  std::string singleton_order_output;
  std::string read_length_output;

  unmatched_counts_data.at(thread_id) = 0;
  std::bitset<bitset_size> reference_read;
  std::bitset<bitset_size> reverse_reference_read;

  int64_t seed_read_id = 0;

  detail::pending_reorder_deletions pending_bin_deletions;

  bool stop_searching = false;
  uint32_t thread_read_count = 0;
  uint32_t unmatched_reads_in_window = 0;

  std::array<std::vector<int>, 4> base_counts_storage;
  std::array<std::span<int>, 4> base_counts{};
  for (int base_index = 0; base_index < 4; base_index++) {
    base_counts_storage.at(static_cast<size_t>(base_index))
        .resize(static_cast<size_t>(reorder_state.max_readlen));
    base_counts.at(static_cast<size_t>(base_index)) =
        std::span<int>(base_counts_storage.at(static_cast<size_t>(base_index)));
  }
  bool previous_read_unmatched = false;
  bool left_search_start = false;
  bool left_search = false;
  int64_t current_read_id = 0;
  int64_t previous_read_id = 0;
  int reference_length = 0;
  int64_t reference_position = 0;
  int64_t current_read_position = 0;

  // Claim an initial owned seed.
  current_read_id = detail::find_reorder_seed(
      remaining_reads_view, remaining_read_lock_data_view, read_locks_data_view,
      {.start = thread_id, .stride = scan_stride}, mutate_dict);
  done = current_read_id < 0;
  if (!done) {
    unmatched_counts_data.at(thread_id)++;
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
      const reorder_progress_report snapshot{
          .numreads = reorder_state.numreads,
          .unmatched_in_window = unmatched_reads_in_window,
      };
      if (progress.report(snapshot)) {
        stop_searching = true;
      }
      unmatched_reads_in_window = 0;
    }
    thread_read_count++;
    progress.placed_total.fetch_add(1, std::memory_order_relaxed);

    if (mutate_dict) {
      detail::flush_reorder_deletions(pending_bin_deletions, dict_view,
                                      dict_locks_data_view, secondary_indexes);
    }

    // Fast-path: drain remaining owned singletons once match rate collapses.
    if (stop_searching) {
      detail::append_unmatched_reorder_seed(
          singleton_order_output, previous_read_unmatched, previous_read_id);
      detail::drain_reorder_singletons(
          remaining_reads_view, read_locks_data_view,
          {.id = thread_id, .count = num_thr}, mutate_dict,
          unmatched_counts_data.at(thread_id), singleton_order_output);
      break;
    }

    if (left_search_start) {
      left_search_start = false;
    } else if (mutate_dict) {
      detail::remove_reorder_read(
          spring::at(read_view, current_read_id),
          {
              .id = static_cast<uint32_t>(current_read_id),
              .length = spring::at(read_lengths_view, current_read_id),
          },
          dict_view, index_masks_data, dict_locks_data_view, secondary_indexes,
          pending_bin_deletions);
    }
    bool found_match = false;
    if ((reference_position <
         MAX_CONTIG_GROWTH - (2 * reorder_state.max_readlen)) &&
        reorder_state.shift_step > 0) {
      // Historical early-exit shift loop: first (shift, forward-then-reverse)
      // hit wins. Probe+claim in one pass — faster than scoring every shift.
      const auto match = detail::search_reorder_shifts<bitset_size>(
          {.forward = reference_read, .reverse = reverse_reference_read},
          {
              .state = reorder_state,
              .index_masks = index_masks_data,
              .length_masks = length_masks_data,
              .locks =
                  {
                      .dictionary = dict_locks_data_view,
                      .read = read_locks_data_view,
                      .secondary = secondary_indexes,
                  },
              .read_lengths = read_lengths,
              .remaining_reads = remaining_reads,
              .reads = read,
              .dictionaries = dict,
              .worker = {.id = thread_id, .count = num_thr},
              .reference_length = reference_length,
              .mutate_dict = mutate_dict,
          });
      found_match = match.found;

      if (found_match == 1) {
        current_read_id = match.read_id;
        detail::apply_reorder_match<bitset_size>(
            match,
            {
                .state = reorder_state,
                .references =
                    {
                        .forward = reference_read,
                        .reverse = reverse_reference_read,
                    },
                .base_counts = base_counts,
                .reads = read_view,
                .read_lengths = read_lengths_view,
                .reference_length = reference_length,
                .reference_position = reference_position,
                .current_position = current_read_position,
                .outputs =
                    {
                        .orientation = orientation_output,
                        .flags = flag_output,
                        .positions = position_output,
                        .order = order_output,
                        .read_lengths = read_length_output,
                    },
                .previous_read_id = static_cast<uint32_t>(previous_read_id),
                .previous_unmatched = previous_read_unmatched,
                .left_search = left_search,
            });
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
        const int64_t next_seed = detail::find_reorder_seed(
            remaining_reads_view, remaining_read_lock_data_view,
            read_locks_data_view,
            {.start = remaining_read_scan, .stride = -scan_stride},
            mutate_dict);
        if (next_seed >= 0) {
          current_read_id = next_seed;
          remaining_read_scan = next_seed - scan_stride;
          found_match = true;
          unmatched_counts_data.at(thread_id)++;
        }
        if (found_match == 0) {
          detail::append_unmatched_reorder_seed(singleton_order_output,
                                                previous_read_unmatched,
                                                previous_read_id);
          done = true;
        } else {
          updaterefcount<bitset_size>(
              spring::at(read_view, current_read_id),
              {.forward = reference_read, .reverse = reverse_reference_read},
              base_counts, true, false, 0,
              spring::at(read_lengths_view, current_read_id), reference_length,
              reorder_state);
          reference_position = 0;
          current_read_position = 0;
          detail::append_unmatched_reorder_seed(singleton_order_output,
                                                previous_read_unmatched,
                                                previous_read_id);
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
}

} // namespace detail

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
  detail::build_reorder_secondary_indexes(reorder_state, dict_view, read_view,
                                          read_lengths_view, length_masks,
                                          index_masks, secondary_indexes);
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
  const detail::reorder_worker_shared<bitset_size> worker{
      .state = reorder_state,
      .reads = read_view,
      .dictionaries = dict_view,
      .read_lengths = read_lengths_view,
      .remaining_reads = remaining_reads_view,
      .dictionary_locks = dict_locks_data_view,
      .read_locks = read_locks_data_view,
      .remaining_locks = remaining_read_lock_data_view,
      .index_masks = index_masks_data,
      .length_masks = length_masks_data,
      .secondary_indexes = secondary_indexes,
      .unmatched_counts = unmatched_counts_data,
      .singleton_order_buffers = singleton_order_buffers_data,
      .aligned_shards = artifact.aligned_shards,
      .progress = {},
      .num_threads = num_thr,
      .mutate_dict = mutate_dict,
  };
  parallel_for(0, num_thr, num_thr, [&](int64_t thread_id_i64) {
    detail::run_reorder_worker(thread_id_i64, worker);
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
    spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
      return ("Recovered leftover reorder reads as singletons: " +
              format_uint_with_commas(recovered_singletons));
    });
  }

  artifact.singleton_order_bytes.clear();
  for (std::string const &singleton_orders : singleton_order_buffers) {
    artifact.singleton_order_bytes.append(singleton_orders);
  }
  artifact.singleton_count = static_cast<uint32_t>(
      artifact.singleton_order_bytes.size() / sizeof(uint32_t));
  const uint32_t unmatched_total = std::accumulate(
      unmatched_counts.begin(), unmatched_counts.end(), uint32_t{0});
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Reordering done, " + format_uint_with_commas(unmatched_total) +
            " were unmatched");
  });
}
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

  const auto write_error = std::ranges::find_if(
      write_errors, [](const std::string &error) { return !error.empty(); });
  if (write_error != write_errors.end()) {
    throw std::runtime_error(*write_error);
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

// Fast-path reorder for archives with very few distinct sequences. Reads in
// the same first-dictionary bucket share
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
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Low-diversity fast path (keys=" +
            format_uint_with_commas(dictionary.numkeys) +
            ", reads=" + format_uint_with_commas(reorder_state.numreads) +
            ", threads=" + std::to_string(num_thr) + ")");
  });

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

  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Reordering done, " +
            format_uint_with_commas(artifact.singleton_count) +
            " were unmatched");
  });
}

namespace detail {

inline constexpr unsigned kReorderLogMebibyteShift = 20U;

template <size_t bitset_size>
void configure_reorder_shift(reorder_global<bitset_size> &reorder_state,
                             const compression_params &cp) {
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
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return (
          "Ignoring invalid SPRING2_MAX_REORDER_SHIFT; using auto maxshift " +
          std::to_string(reorder_state.maxshift));
    });
  } else if (shift_settings.max_shift_overridden) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Reorder maxshift configured by SPRING2_MAX_REORDER_SHIFT: " +
              std::to_string(reorder_state.maxshift) +
              (shift_settings.max_shift_uncapped ? " (uncapped)" : ""));
    });
  }
  if (shift_settings.invalid_shift_step_override) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Ignoring invalid SPRING2_REORDER_SHIFT_STEP; using auto step " +
              std::to_string(reorder_state.shift_step));
    });
  } else if (shift_settings.shift_step_overridden) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Reorder shift step overridden by SPRING2_REORDER_SHIFT_STEP: " +
              std::to_string(reorder_state.shift_step));
    });
  }
  if (!shift_settings.max_shift_overridden &&
      !shift_settings.shift_step_overridden) {
    if (shift_settings.dense) {
      spring::Logger::log_info_lazy([&]() -> decltype(auto) {
        return ("Reorder shift search: dense (step=" +
                std::to_string(reorder_state.shift_step) +
                ", maxshift=" + std::to_string(reorder_state.maxshift) +
                ", readlen=" + std::to_string(reorder_state.max_readlen) +
                " bp, level=" + std::to_string(cp.encoding.compression_level) +
                ")");
      });
    } else {
      spring::Logger::log_info_lazy([&]() -> decltype(auto) {
        return ("Reorder shift search: coarse (step=" +
                std::to_string(reorder_state.shift_step) +
                ", maxshift=" + std::to_string(reorder_state.maxshift) +
                ", readlen=" + std::to_string(reorder_state.max_readlen) +
                " bp, level=" + std::to_string(cp.encoding.compression_level) +
                ", ~" +
                std::to_string(
                    (reorder_state.maxshift / reorder_state.shift_step) + 1) +
                " iterations vs " +
                std::to_string(reorder_state.max_readlen / 2) + " dense)");
      });
    }
  }
}

struct reorder_spill_files {
  std::filesystem::path directory;

  void write(const std::filesystem::path &name, const std::string &data,
             bool append = false) const {
    const auto path = directory / name;
    std::filesystem::create_directories(path.parent_path());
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
  }

  void copy(const std::filesystem::path &name,
            const std::string &source_path) const {
    const auto destination = directory / name;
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
    constexpr std::size_t kCopyBufferBytes = 1U << 16U;
    std::array<char, kCopyBufferBytes> buffer{};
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
  }
};

struct reorder_stream_closer {
  void operator()(gsl::owner<std::FILE *> stream) const noexcept {
    if (std::fclose(stream) != 0) {
      std::perror("Failed to close spilled read stream");
    }
  }
};

inline auto open_reorder_stream(const char *path)
    -> std::unique_ptr<std::FILE, reorder_stream_closer> {
  return std::unique_ptr<std::FILE, reorder_stream_closer>(
      platform::open_binary_read(path));
}

struct reorder_input_streams {
  std::unique_ptr<std::FILE, reorder_stream_closer> first;
  std::unique_ptr<std::FILE, reorder_stream_closer> second;
  std::ofstream singleton_output;
  std::unique_ptr<BufferedDiskWriter> singleton_writer;
  bool created_chunk_streams{false};

  void open(reorder_input_artifact &input, const std::string &spill_dir,
            bool use_spill) {
    const bool input_streams_on_disk = !input.clean_read_files.at(0).empty();
    if (use_spill) {
      namespace fs = std::filesystem;
      fs::create_directories(spill_dir);
      const std::string s0 = spill_dir + "/chunk_stream_0.bin";
      const std::string s1 = spill_dir + "/chunk_stream_1.bin";
      if (!input_streams_on_disk) {
        write_stream(s0, input.clean_read_streams.at(0));
        std::string().swap(input.clean_read_streams.at(0));
        spring::Logger::log_info_lazy([&]() -> decltype(auto) {
          return (
              "Spilled read stream 0 (" +
              std::to_string(fs::file_size(s0) >> kReorderLogMebibyteShift) +
              " MiB) to disk; freed from RAM");
        });
        write_stream(s1, input.clean_read_streams.at(1));
        std::string().swap(input.clean_read_streams.at(1));
        spring::Logger::log_info_lazy([&]() -> decltype(auto) {
          return (
              "Spilled read stream 1 (" +
              std::to_string(fs::file_size(s1) >> kReorderLogMebibyteShift) +
              " MiB) to disk; freed from RAM");
        });
        created_chunk_streams = true;
      }
      first = open_reorder_stream(input_streams_on_disk
                                      ? input.clean_read_files.at(0).c_str()
                                      : s0.c_str());
      second = open_reorder_stream(input_streams_on_disk
                                       ? input.clean_read_files.at(1).c_str()
                                       : s1.c_str());
      if (!first || !second) {
        throw std::runtime_error(
            "Failed to open spilled stream files for reading.");
      }
      const fs::path singleton_path =
          fs::path(spill_dir) / "singleton_read_bytes.bin";
      singleton_output.open(singleton_path, spring::binary_open_mode());
      if (!singleton_output) {
        throw std::runtime_error("Cannot write spill file: " +
                                 singleton_path.string());
      }
      singleton_writer = std::make_unique<BufferedDiskWriter>(singleton_output,
                                                              singleton_path);
    } else if (input_streams_on_disk) {
      first = open_reorder_stream(input.clean_read_files.at(0).c_str());
      second = open_reorder_stream(input.clean_read_files.at(1).c_str());
      if (!first || !second) {
        throw std::runtime_error(
            "Failed to open preprocessing streams for reading.");
      }
    }
  }

  void close_spill(const std::string &spill_dir) {
    singleton_writer->flush();
    singleton_output.close();
    if (!singleton_output) {
      throw std::runtime_error("Failed closing singleton reorder spill file.");
    }
    first.reset();
    second.reset();
    if (created_chunk_streams) {
      std::error_code ec;
      std::filesystem::remove(
          std::filesystem::path(spill_dir) / "chunk_stream_0.bin", ec);
      std::filesystem::remove(
          std::filesystem::path(spill_dir) / "chunk_stream_1.bin", ec);
    }
  }

private:
  static void write_stream(const std::string &path, const std::string &data) {
    std::ofstream file(path, spring::binary_open_mode());
    if (!file) {
      throw std::runtime_error("Cannot spill read stream: " + path);
    }
    if (!data.empty()) {
      write_disk_bytes(file, path, data);
    }
    if (!file) {
      throw std::runtime_error("Failed writing spilled read stream: " + path);
    }
  }
};

inline auto read_reorder_input_file(const std::string &path) -> std::string {
  const std::ifstream input(path, spring::binary_open_mode());
  if (!input.is_open()) {
    throw std::runtime_error("Cannot open preprocessing stream: " + path);
  }
  std::ostringstream contents(std::ios::binary);
  contents << input.rdbuf();
  if (input.bad()) {
    throw std::runtime_error("Failed reading preprocessing stream: " + path);
  }
  return contents.str();
}

inline void finalize_reorder_spill(reorder_encoder_artifact &artifact,
                                   reorder_input_artifact &input,
                                   const reorder_spill_files &spill,
                                   int num_threads,
                                   bool singleton_order_spilled) {
  spill.write("meta/shard_count.txt", std::to_string(num_threads));
  spill.write("meta/singleton_count.txt",
              std::to_string(artifact.singleton_count));
  if (!singleton_order_spilled) {
    spill.write("singleton_order_bytes.bin", artifact.singleton_order_bytes);
  }
  if (!input.n_read_file.empty()) {
    spill.copy("n_read_bytes.bin", input.n_read_file);
    spill.copy("n_read_order_bytes.bin", input.n_read_order_file);
  } else {
    artifact.n_read_bytes = std::move(input.n_read_bytes);
    artifact.n_read_order_bytes = std::move(input.n_read_order_bytes);
    spill.write("n_read_bytes.bin", artifact.n_read_bytes);
    spill.write("n_read_order_bytes.bin", artifact.n_read_order_bytes);
  }
  artifact.singleton_read_file =
      (spill.directory / "singleton_read_bytes.bin").string();
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Done! Reorder artifact pre-spilled to " +
            spill.directory.string());
  });
}

struct reorder_chunk_merge {
  uint32_t chunk0{0};
  uint32_t done0{0};
  uint32_t done1{0};
  uint32_t total0{0};
  uint32_t chunk_index{0};
  int num_threads{0};
  bool use_spill{false};
  BufferedDiskWriter *singleton_writer{nullptr};
  std::reference_wrapper<const reorder_spill_files> spill_files;
  std::span<const uint32_t> read_ids;
  BufferedDiskWriter *singleton_order_writer{nullptr};

  [[nodiscard]] auto global_read_id(uint32_t local_id) const -> uint32_t {
    if (!read_ids.empty()) {
      return spring::at(read_ids, local_id);
    }
    return local_id < chunk0 ? done0 + local_id
                             : total0 + done1 + (local_id - chunk0);
  }
};

struct reorder_chunk_plan {
  uint32_t chunk_reads{0};
  bool use_chunked{false};
  bool use_spill{false};
};

template <size_t bitset_size>
auto plan_reorder_chunks(const reorder_global<bitset_size> &reorder_state,
                         const compression_params &cp) -> reorder_chunk_plan {
  const std::string &spill_dir = cp.encoding.reorder_spill_dir;
  uint32_t chunk_reads = 0;
  const auto env = read_environment_variable("SPRING2_REORDER_CHUNK_SIZE");
  if (env) {
    const auto override_reads =
        static_cast<uint64_t>(std::strtoull(env->c_str(), nullptr, 10));
    if (override_reads > 0) {
      chunk_reads = static_cast<uint32_t>(std::min<uint64_t>(
          override_reads, std::numeric_limits<uint32_t>::max()));
    }
  }
  if (chunk_reads == 0) {
    const reorder_chunk_sizing sizing{
        .available_memory_bytes = cp.encoding.available_memory_bytes,
        .bytes_per_read =
            (bitset_size / 8U) + (spill_dir.empty() ? 0U : sizeof(uint32_t)),
    };
    chunk_reads = spill_dir.empty() ? compute_reorder_chunk_reads(sizing)
                                    : compute_disk_reorder_chunk_reads(sizing);
  }
  const bool use_chunked = reorder_state.numreads > chunk_reads;
  if (!spill_dir.empty()) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Disk-backed reorder chunk cap: " +
              format_uint_with_commas(chunk_reads) + " reads (" +
              format_uint_with_commas(cp.encoding.available_memory_bytes >>
                                      kReorderLogMebibyteShift) +
              " MiB available)");
    });
  } else if (chunk_reads > kDefaultReorderChunkReads) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Reorder chunk cap raised to " +
              format_uint_with_commas(chunk_reads) +
              " reads from memory budget (" +
              format_uint_with_commas(cp.encoding.available_memory_bytes >>
                                      kReorderLogMebibyteShift) +
              " MiB)");
    });
  }
  if (use_chunked) {
    const uint64_t num_chunks =
        (static_cast<uint64_t>(reorder_state.numreads) + chunk_reads - 1) /
        chunk_reads;
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Large dataset: splitting " +
              format_uint_with_commas(reorder_state.numreads) + " reads into " +
              format_uint_with_commas(num_chunks) + " chunks of up to " +
              format_uint_with_commas(chunk_reads) +
              " reads to reduce working-set pressure");
    });
  }
  return {
      .chunk_reads = chunk_reads,
      .use_chunked = use_chunked,
      .use_spill = use_chunked && !spill_dir.empty(),
  };
}

inline void merge_reorder_chunk(reorder_encoder_artifact &artifact,
                                reorder_encoder_artifact &chunk,
                                const reorder_chunk_merge &merge) {
  for (int tid = 0; tid < merge.num_threads; ++tid) {
    auto &src = chunk.aligned_shards.at(static_cast<size_t>(tid));
    if (src.order_bytes.size() % sizeof(uint32_t) != 0) {
      throw std::runtime_error("Reorder chunk order has a partial record.");
    }
    if (merge.use_spill) {
      const std::string prefix = "aligned_shards/" + std::to_string(tid) + "/";
      for (size_t offset = 0; offset < src.order_bytes.size();
           offset += sizeof(uint32_t)) {
        uint32_t id = 0;
        const auto bytes =
            std::span<char>(src.order_bytes).subspan(offset, sizeof(id));
        std::memcpy(&id, bytes.data(), sizeof(id));
        id = merge.global_read_id(id);
        std::memcpy(bytes.data(), &id, sizeof(id));
      }
      const bool append = merge.chunk_index != 0;
      const auto &spill = merge.spill_files.get();
      spill.write(prefix + "read_bytes.bin", src.read_bytes, append);
      spill.write(prefix + "orientation_bytes.bin", src.orientation_bytes,
                  append);
      spill.write(prefix + "flag_bytes.bin", src.flag_bytes, append);
      spill.write(prefix + "position_bytes.bin", src.position_bytes, append);
      spill.write(prefix + "order_bytes.bin", src.order_bytes, append);
      spill.write(prefix + "read_length_bytes.bin", src.read_length_bytes,
                  append);
      continue;
    }

    auto &dst = artifact.aligned_shards.at(static_cast<size_t>(tid));
    dst.read_bytes += src.read_bytes;
    dst.orientation_bytes += src.orientation_bytes;
    dst.flag_bytes += src.flag_bytes;
    dst.position_bytes += src.position_bytes;
    dst.read_length_bytes += src.read_length_bytes;
    for (size_t offset = 0; offset < src.order_bytes.size();
         offset += sizeof(uint32_t)) {
      uint32_t id = 0;
      const auto bytes =
          std::span<const char>(src.order_bytes).subspan(offset, sizeof(id));
      std::memcpy(&id, bytes.data(), sizeof(id));
      append_binary(dst.order_bytes, merge.global_read_id(id));
    }
  }
  artifact.singleton_count += chunk.singleton_count;
  if (merge.use_spill) {
    merge.singleton_writer->write(chunk.singleton_read_bytes);
    std::string().swap(chunk.singleton_read_bytes);
  } else {
    artifact.singleton_read_bytes += chunk.singleton_read_bytes;
  }
  if (chunk.singleton_order_bytes.size() % sizeof(uint32_t) != 0) {
    throw std::runtime_error(
        "Reorder chunk singleton order has a partial record.");
  }
  for (size_t offset = 0; offset < chunk.singleton_order_bytes.size();
       offset += sizeof(uint32_t)) {
    uint32_t id = 0;
    const auto bytes = std::span<const char>(chunk.singleton_order_bytes)
                           .subspan(offset, sizeof(id));
    std::memcpy(&id, bytes.data(), sizeof(id));
    const uint32_t global_id = merge.global_read_id(id);
    if (merge.singleton_order_writer != nullptr) {
      const auto global_bytes =
          std::bit_cast<std::array<char, sizeof(global_id)>>(global_id);
      merge.singleton_order_writer->write(
          {global_bytes.data(), global_bytes.size()});
    } else {
      append_binary(artifact.singleton_order_bytes, global_id);
    }
  }
}

inline auto
reorder_elapsed_string(const std::chrono::steady_clock::duration &value)
    -> std::string {
  std::ostringstream stream;
  stream << std::fixed << std::setprecision(3)
         << static_cast<double>(
                std::chrono::duration_cast<std::chrono::milliseconds>(value)
                    .count()) /
                kMillisecondsPerSecond;
  return stream.str();
}

template <size_t bitset_size>
auto process_reorder_chunk(std::vector<std::bitset<bitset_size>> &chunk_read,
                           std::vector<uint16_t> &chunk_read_lengths,
                           reorder_global<bitset_size> &reorder_state,
                           const compression_params &cp)
    -> reorder_encoder_artifact {
  std::array<bbhashdict, NUM_DICT_REORDER> chunk_dict;
  initialize_reorder_dict_ranges(chunk_dict, reorder_state.max_readlen);
  if (reorder_state.numreads > 0) {
    spring::Logger::log_info_lazy(
        [&]() -> decltype(auto) { return "Building reorder dictionaries"; });
    const auto dictionary_stage_start = std::chrono::steady_clock::now();
    constructdictionary<bitset_size>(
        chunk_read.data(), chunk_dict.data(), chunk_read_lengths.data(),
        {
            .numdict = reorder_state.numdict,
            .numreads = reorder_state.numreads,
            .bpb = 2,
            .use_external_mphf = cp.encoding.use_external_mphf,
            .mphf_tmp_dir = cp.encoding.mphf_tmp_dir,
            .available_memory_bytes = cp.encoding.available_memory_bytes,
        });
    const auto dictionary_stage_end = std::chrono::steady_clock::now();
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Reorder dictionary stage time: " +
              reorder_elapsed_string(dictionary_stage_end -
                                     dictionary_stage_start) +
              " s");
    });
  }
  const bool use_low_diversity_fast_path =
      reorder_state.numreads > 0 && chunk_dict.at(0).numkeys > 0 &&
      reorder_state.numreads / chunk_dict.at(0).numkeys >
          kLowDiversityReadsPerKeyThreshold;
  spring::Logger::log_info_lazy(
      [&]() -> decltype(auto) { return "Reordering reads"; });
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
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Reorder pass time: " +
            reorder_elapsed_string(reorder_stage_end - reorder_stage_start) +
            " s");
  });
  spring::Logger::log_info_lazy(
      [&]() -> decltype(auto) { return "Writing to file"; });
  const auto write_stage_start = std::chrono::steady_clock::now();
  writetofile<bitset_size>(chunk_read.data(), chunk_read_lengths.data(),
                           reorder_state, chunk_artifact);
  const auto write_stage_end = std::chrono::steady_clock::now();
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Reorder write time: " +
            reorder_elapsed_string(write_stage_end - write_stage_start) + " s");
  });
  return chunk_artifact;
}

struct spilled_singleton_chunk {
  std::streamoff read_offset{0};
  size_t order_offset{0};
  uint32_t remaining{0};
};

inline auto similarity_partition_hash(uint64_t value) -> uint64_t {
  constexpr unsigned int kFirstShift = 30;
  constexpr unsigned int kSecondShift = 27;
  constexpr unsigned int kFinalShift = 31;
  constexpr uint64_t kFirstMultiplier = 0xbf58476d1ce4e5b9ULL;
  constexpr uint64_t kSecondMultiplier = 0x94d049bb133111ebULL;
  value = (value ^ (value >> kFirstShift)) * kFirstMultiplier;
  value = (value ^ (value >> kSecondShift)) * kSecondMultiplier;
  return value ^ (value >> kFinalShift);
}

template <size_t bitset_size>
auto similarity_partition_key(const std::bitset<bitset_size> &read,
                              uint16_t length) -> uint64_t {
  constexpr unsigned int kKmerLength = 15;
  constexpr uint64_t kKmerMask = (uint64_t{1} << (2U * kKmerLength)) - 1;
  uint64_t forward = 0;
  uint64_t reverse = 0;
  uint64_t minimum = std::numeric_limits<uint64_t>::max();
  for (size_t base = 0; base < length; ++base) {
    const uint64_t digit =
        static_cast<uint64_t>(read.test(2 * base)) |
        (static_cast<uint64_t>(read.test((2 * base) + 1)) << 1U);
    forward = ((forward << 2U) | digit) & kKmerMask;
    reverse = (reverse >> 2U) | ((3U - digit) << (2U * (kKmerLength - 1)));
    if (base + 1 >= kKmerLength) {
      minimum = std::min(minimum,
                         similarity_partition_hash(std::min(forward, reverse)));
    }
  }
  return similarity_partition_hash(minimum);
}

template <size_t bitset_size> struct reorder_similarity_partitions {
  static constexpr size_t kBuckets = 16;
  std::array<std::filesystem::path, kBuckets> paths;
  std::array<uint32_t, kBuckets> counts{};
  std::array<std::ifstream, kBuckets> inputs;
  size_t current = 0;

  void build(reorder_input_streams &streams, reorder_global<bitset_size> &state,
             const std::filesystem::path &directory, uint32_t chunk_reads,
             const std::array<uint32_t, 2> &totals) {
    std::array<std::ofstream, kBuckets> outputs;
    std::array<std::unique_ptr<BufferedDiskWriter>, kBuckets> writers;
    for (size_t index = 0; index < kBuckets; ++index) {
      paths.at(index) = directory / ("similarity_partition_" +
                                     std::to_string(index) + ".bin");
      outputs.at(index).open(paths.at(index), spring::binary_open_mode());
      if (!outputs.at(index)) {
        throw std::runtime_error("Cannot create similarity partition: " +
                                 paths.at(index).string());
      }
      writers.at(index) = std::make_unique<BufferedDiskWriter>(
          outputs.at(index), paths.at(index));
    }
    constexpr uint32_t kMaxBatch = 4096;
    const uint32_t batch = std::min(kMaxBatch, chunk_reads);
    for (size_t mate = 0; mate < 2; ++mate) {
      const uint32_t total = totals.at(mate);
      for (uint32_t offset = 0; offset < total;) {
        const uint32_t count = std::min(batch, total - offset);
        std::vector<std::bitset<bitset_size>> reads(count);
        std::vector<uint16_t> lengths(count);
        state.numreads = count;
        state.numreads_array = mate == 0 ? std::array<uint32_t, 2>{count, 0}
                                         : std::array<uint32_t, 2>{0, count};
        readDnaFileChunkFromFile<bitset_size>(reads.data(), lengths.data(),
                                              streams.first.get(),
                                              streams.second.get(), state);
        for (uint32_t index = 0; index < count; ++index) {
          const uint16_t length = lengths.at(index);
          const uint32_t id = (mate == 0 ? 0 : totals.at(0)) + offset + index;
          const size_t bucket =
              similarity_partition_key(reads.at(index), length) % kBuckets;
          const auto len_bytes =
              std::bit_cast<std::array<char, sizeof(length)>>(length);
          const auto id_bytes = std::bit_cast<std::array<char, sizeof(id)>>(id);
          writers.at(bucket)->write({len_bytes.data(), len_bytes.size()});
          writers.at(bucket)->write({id_bytes.data(), id_bytes.size()});
          const size_t packed_size = (static_cast<size_t>(length) + 3) / 4;
          writers.at(bucket)->write({byte_ptr(&reads.at(index)), packed_size});
          ++counts.at(bucket);
        }
        offset += count;
      }
    }
    for (size_t index = 0; index < kBuckets; ++index) {
      writers.at(index)->flush();
      outputs.at(index).close();
      if (!outputs.at(index)) {
        throw std::runtime_error("Cannot close similarity partition: " +
                                 paths.at(index).string());
      }
      inputs.at(index).open(paths.at(index), spring::binary_open_mode());
      if (!inputs.at(index)) {
        throw std::runtime_error("Cannot read similarity partition: " +
                                 paths.at(index).string());
      }
    }
  }

  void read(std::vector<std::bitset<bitset_size>> &reads,
            std::vector<uint16_t> &lengths, std::vector<uint32_t> &ids) {
    for (size_t index = 0; index < reads.size(); ++index) {
      while (current < kBuckets && counts.at(current) == 0) {
        remove_current();
      }
      if (current == kBuckets) {
        throw std::runtime_error("Similarity partitions exhausted early.");
      }
      auto &file = inputs.at(current);
      file.read(byte_ptr(&lengths.at(index)), sizeof(uint16_t));
      file.read(byte_ptr(&ids.at(index)), sizeof(uint32_t));
      if (!file) {
        throw std::runtime_error("Truncated similarity partition header.");
      }
      validate_packed_read_length<bitset_size>(lengths.at(index));
      const size_t size = (static_cast<size_t>(lengths.at(index)) + 3) / 4;
      file.read(byte_ptr(&reads.at(index)), static_cast<std::streamsize>(size));
      if (!file) {
        throw std::runtime_error("Truncated similarity partition payload.");
      }
      --counts.at(current);
    }
  }

  void finish() {
    while (current < kBuckets) {
      if (counts.at(current) != 0) {
        throw std::runtime_error("Similarity partition has unread data.");
      }
      remove_current();
    }
  }

private:
  void remove_current() {
    inputs.at(current).close();
    if (!std::filesystem::remove(paths.at(current))) {
      throw std::runtime_error("Cannot remove similarity partition: " +
                               paths.at(current).string());
    }
    ++current;
  }
};

template <size_t bitset_size>
auto match_spilled_singletons(reorder_encoder_artifact &artifact,
                              std::vector<spilled_singleton_chunk> &sources,
                              uint32_t chunk_reads,
                              reorder_global<bitset_size> &reorder_state,
                              const compression_params &cp,
                              const reorder_spill_files &spill) -> bool {
  if (sources.size() < 2 || chunk_reads < 2) {
    return false;
  }

  const auto singleton_path = spill.directory / "singleton_read_bytes.bin";
  const auto input_path = spill.directory / "singleton_original.bin";
  const auto order_path = spill.directory / "singleton_order_bytes.bin";
  const auto input_order_path =
      spill.directory / "singleton_original_order.bin";
  if (!std::in_range<std::streamoff>(artifact.singleton_order_bytes.size())) {
    throw std::runtime_error("Singleton order exceeds stream range.");
  }
  spill.write("singleton_original_order.bin", artifact.singleton_order_bytes);
  std::string().swap(artifact.singleton_order_bytes);
  std::filesystem::rename(singleton_path, input_path);
  std::ifstream input(input_path, spring::binary_open_mode());
  std::ifstream order_input(input_order_path, spring::binary_open_mode());
  std::ofstream output(singleton_path, spring::binary_open_mode());
  std::ofstream order_output(order_path, spring::binary_open_mode());
  if (!input || !order_input || !output || !order_output) {
    throw std::runtime_error("Cannot open cross-chunk singleton streams.");
  }
  BufferedDiskWriter singleton_writer(output, singleton_path);
  BufferedDiskWriter order_writer(order_output, order_path);

  const uint32_t original_count = artifact.singleton_count;
  uint32_t remaining = original_count;
  artifact.singleton_count = 0;
  size_t source_index = 0;
  constexpr uint32_t kMaxSourceBatchReads = 4096;
  const uint32_t source_batch = std::max<uint32_t>(
      1,
      std::min<uint32_t>(kMaxSourceBatchReads,
                         static_cast<uint32_t>(chunk_reads / sources.size())));
  std::string sequence;
  sequence.reserve(static_cast<size_t>(reorder_state.max_readlen));
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Matching spilled singletons across reorder chunks (" +
            format_uint_with_commas(remaining) + " reads)");
  });
  while (remaining > 0) {
    const uint32_t count = std::min(remaining, chunk_reads);
    std::vector<std::bitset<bitset_size>> reads(count);
    std::vector<uint16_t> lengths(count);
    std::vector<uint32_t> read_ids(count);
    uint32_t loaded = 0;
    while (loaded < count) {
      auto &source = sources.at(source_index);
      input.seekg(source.read_offset);
      order_input.seekg(static_cast<std::streamoff>(source.order_offset));
      if (!input || !order_input) {
        throw std::runtime_error("Cannot seek cross-chunk singleton stream.");
      }
      const uint32_t take =
          std::min({source.remaining, source_batch, count - loaded});
      for (uint32_t index = 0; index < take; ++index) {
        uint32_t length = 0;
        input.read(byte_ptr(&length), sizeof(length));
        if (!input ||
            length > static_cast<uint32_t>(reorder_state.max_readlen)) {
          throw std::runtime_error("Invalid cross-chunk singleton length.");
        }
        sequence.resize(length);
        input.read(sequence.data(), static_cast<std::streamsize>(length));
        if (!input) {
          throw std::runtime_error("Truncated cross-chunk singleton stream.");
        }
        lengths.at(loaded) = static_cast<uint16_t>(length);
        chartobitset<bitset_size>(sequence.data(), static_cast<int>(length),
                                  reads.at(loaded),
                                  reorder_state.basemask_ptrs.data());
        order_input.read(byte_ptr(&read_ids.at(loaded)), sizeof(uint32_t));
        if (!order_input) {
          throw std::runtime_error("Truncated cross-chunk singleton order.");
        }
        source.order_offset += sizeof(uint32_t);
        ++loaded;
      }
      source.read_offset = input.tellg();
      if (source.read_offset < 0) {
        throw std::runtime_error("Cannot locate cross-chunk singleton stream.");
      }
      source.remaining -= take;
      remaining -= take;
      if (source.remaining == 0) {
        source = sources.back();
        sources.pop_back();
        if (!sources.empty()) {
          source_index %= sources.size();
        }
      } else {
        source_index = (source_index + 1) % sources.size();
      }
    }

    reorder_state.numreads = count;
    reorder_state.numreads_array = {count, 0};
    reorder_state.numdict =
        count < DICT_SINGLE_STAGE_READ_THRESHOLD ? 1 : NUM_DICT_REORDER;
    auto chunk = process_reorder_chunk(reads, lengths, reorder_state, cp);
    merge_reorder_chunk(artifact, chunk,
                        {
                            .chunk_index = 1,
                            .num_threads = reorder_state.num_thr,
                            .use_spill = true,
                            .singleton_writer = &singleton_writer,
                            .spill_files = spill,
                            .read_ids = read_ids,
                            .singleton_order_writer = &order_writer,
                        });
  }
  singleton_writer.flush();
  order_writer.flush();
  output.close();
  order_output.close();
  if (!output || !order_output) {
    throw std::runtime_error("Cannot close cross-chunk singleton streams.");
  }
  input.close();
  order_input.close();
  if (!std::filesystem::remove(input_path)) {
    throw std::runtime_error("Cannot remove original singleton stream.");
  }
  if (!std::filesystem::remove(input_order_path)) {
    throw std::runtime_error("Cannot remove original singleton order stream.");
  }
  spring::Logger::log_info_lazy([&]() -> decltype(auto) {
    return ("Cross-chunk reorder incorporated " +
            format_uint_with_commas(original_count - artifact.singleton_count) +
            " singleton reads into aligned chains");
  });
  return true;
}

} // namespace detail

template <size_t bitset_size>
auto reorder_main(reorder_input_artifact input_artifact,
                  const compression_params &cp) -> reorder_encoder_artifact {
  if (!std::in_range<int>(cp.read_info.max_readlen)) {
    throw std::runtime_error(
        "Reorder maximum read length exceeds supported range.");
  }
  reorder_global<bitset_size> reorder_state(
      static_cast<int>(cp.read_info.max_readlen));
  reorder_state.paired_end = cp.encoding.paired_end;
  reorder_state.available_memory_bytes = cp.encoding.available_memory_bytes;

  reorder_state.max_readlen = static_cast<int>(cp.read_info.max_readlen);
  reorder_state.num_thr = cp.encoding.num_thr;
  detail::configure_reorder_shift(reorder_state, cp);
  const uint64_t total_clean_reads =
      static_cast<uint64_t>(cp.read_info.num_reads_clean.at(0)) +
      cp.read_info.num_reads_clean.at(1);
  if (!std::in_range<uint32_t>(total_clean_reads)) {
    throw std::runtime_error("Clean read count exceeds reorder ID range.");
  }
  reorder_state.numreads = static_cast<uint32_t>(total_clean_reads);
  reorder_state.numreads_array.at(0) = cp.read_info.num_reads_clean.at(0);
  reorder_state.numreads_array.at(1) = cp.read_info.num_reads_clean.at(1);
  reorder_state.numdict =
      (reorder_state.numreads < DICT_SINGLE_STAGE_READ_THRESHOLD)
          ? 1
          : NUM_DICT_REORDER;
  spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
    return ("Reorder dictionary configuration: active_dicts=" +
            std::to_string(reorder_state.numdict) +
            ", clean_reads=" + format_uint_with_commas(reorder_state.numreads));
  });
  if (reorder_state.num_thr > 1) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return ("Reorder mode: shared-dict parallel (threads=" +
              std::to_string(reorder_state.num_thr) + ")");
    });
  } else {
    spring::Logger::log_info_lazy(
        [&]() -> decltype(auto) { return "Reorder mode: deterministic"; });
  }

  setglobalarrays(reorder_state);

  // Memory-backed reorder uses a 50 M-read floor and may scale up with the
  // memory budget. Disk-backed reorder uses a smaller cap because each chunk
  // also materializes encoded output before spilling it.
  const std::string &spill_dir = cp.encoding.reorder_spill_dir;
  const auto plan = detail::plan_reorder_chunks(reorder_state, cp);
  const uint32_t kReorderChunkReads = plan.chunk_reads;
  const uint32_t total0 = reorder_state.numreads_array.at(0);
  const uint32_t total1 = reorder_state.numreads_array.at(1);
  const bool use_chunked = plan.use_chunked;

  // In disk_path mode the reorder artifact directory is passed as spill_dir.
  // Spilling streams + singleton sequences per chunk prevents accumulating
  // ~29 GB (streams) + ~7 GB/chunk (singleton_read_bytes) in RAM.
  const bool use_spill = plan.use_spill;
  const detail::reorder_spill_files spill_files{.directory = spill_dir};

  detail::reorder_input_streams streams;
  streams.open(input_artifact, spill_dir, use_spill);
  const bool use_similarity_partitions = use_spill && kReorderChunkReads >= 2;
  detail::reorder_similarity_partitions<bitset_size> partitions;
  if (use_similarity_partitions) {
    spring::Logger::log_info_lazy([&]() -> decltype(auto) {
      return "Partitioning disk-backed reads by similarity";
    });
    partitions.build(streams, reorder_state, spill_dir, kReorderChunkReads,
                     {total0, total1});
  }

  reorder_encoder_artifact artifact;
  artifact.aligned_shards.assign(reorder_state.num_thr, {});

  size_t cursor1 = 0;
  size_t cursor2 = 0; // byte cursors into clean_read_streams
  uint32_t done0 = 0;
  uint32_t done1 = 0;
  uint32_t global_offset = 0;
  uint32_t chunk_idx = 0;
  std::streamoff singleton_offset = 0;
  std::vector<detail::spilled_singleton_chunk> singleton_chunks;
  const uint64_t num_chunks =
      (static_cast<uint64_t>(total0) + total1 + kReorderChunkReads - 1) /
      kReorderChunkReads;
  // Keep source metadata bounded by the same read cap, even for tiny chunks.
  const uint64_t chunks_per_singleton_group = std::max<uint64_t>(
      1, (num_chunks + kReorderChunkReads - 1) / kReorderChunkReads);
  uint64_t last_singleton_group = std::numeric_limits<uint64_t>::max();

  while (global_offset < total0 + total1) {
    const uint32_t rem0 = use_similarity_partitions ? 0 : total0 - done0;
    const uint32_t rem1 = use_similarity_partitions ? 0 : total1 - done1;
    const uint32_t rem = total0 + total1 - global_offset;
    const uint32_t chunk_total =
        use_chunked ? std::min(rem, kReorderChunkReads) : rem;
    // Partitioned reads are mapped to their original IDs during the merge.
    const uint32_t chunk0 =
        use_similarity_partitions
            ? chunk_total
            : std::min(rem0,
                       static_cast<uint32_t>(
                           static_cast<uint64_t>(chunk_total) * rem0 / rem));
    const uint32_t chunk1 =
        use_similarity_partitions ? 0 : std::min(rem1, chunk_total - chunk0);

    reorder_state.numreads_array.at(0) = chunk0;
    reorder_state.numreads_array.at(1) = chunk1;
    reorder_state.numreads = chunk0 + chunk1;
    reorder_state.numdict =
        (reorder_state.numreads < DICT_SINGLE_STAGE_READ_THRESHOLD)
            ? 1
            : NUM_DICT_REORDER;

    if (use_chunked) {
      spring::Logger::log_info_lazy([&]() -> decltype(auto) {
        return ("Reorder chunk " + format_uint_with_commas(chunk_idx + 1) +
                " (" + format_uint_with_commas(reorder_state.numreads) +
                " reads, global offset " +
                format_uint_with_commas(global_offset) + ")");
      });
    }

    std::vector<std::bitset<bitset_size>> chunk_read(reorder_state.numreads);
    std::vector<uint16_t> chunk_read_lengths(reorder_state.numreads);
    std::vector<uint32_t> partition_ids;

    if (use_similarity_partitions) {
      partition_ids.resize(reorder_state.numreads);
      partitions.read(chunk_read, chunk_read_lengths, partition_ids);
    } else if (streams.first != nullptr) {
      readDnaFileChunkFromFile<bitset_size>(
          chunk_read.data(), chunk_read_lengths.data(), streams.first.get(),
          streams.second.get(), reorder_state);
    } else if (use_chunked) {
      readDnaFileChunk<bitset_size>(chunk_read.data(),
                                    chunk_read_lengths.data(), input_artifact,
                                    cursor1, cursor2, reorder_state);
    } else {
      spring::Logger::log_info_lazy(
          [&]() -> decltype(auto) { return "Reading file"; });
      readDnaFile<bitset_size>(chunk_read.data(), chunk_read_lengths.data(),
                               input_artifact, reorder_state);
      // Free streams now that all reads are decoded — not used again.
      std::string().swap(input_artifact.clean_read_streams.at(0));
      std::string().swap(input_artifact.clean_read_streams.at(1));
      spring::Logger::log_debug_lazy([&]() -> decltype(auto) {
        return "Freed raw clean-read byte streams after decode.";
      });
    }

    reorder_encoder_artifact chunk_artifact = detail::process_reorder_chunk(
        chunk_read, chunk_read_lengths, reorder_state, cp);

    if (use_spill && kReorderChunkReads >= 2 &&
        chunk_artifact.singleton_count != 0) {
      if (!std::in_range<std::streamoff>(
              chunk_artifact.singleton_read_bytes.size()) ||
          singleton_offset >
              std::numeric_limits<std::streamoff>::max() -
                  static_cast<std::streamoff>(
                      chunk_artifact.singleton_read_bytes.size())) {
        throw std::runtime_error(
            "Singleton spill offset exceeds stream range.");
      }
      const uint64_t group = chunk_idx / chunks_per_singleton_group;
      if (group != last_singleton_group) {
        singleton_chunks.push_back({
            .read_offset = singleton_offset,
            .order_offset = artifact.singleton_order_bytes.size(),
            .remaining = 0,
        });
        last_singleton_group = group;
      }
      singleton_chunks.back().remaining += chunk_artifact.singleton_count;
    }
    if (use_spill && kReorderChunkReads >= 2) {
      singleton_offset += static_cast<std::streamoff>(
          chunk_artifact.singleton_read_bytes.size());
    }

    // Map each chunk back to the original clean-read order, using either the
    // partition IDs or the offsets of the two mate streams.
    detail::merge_reorder_chunk(
        artifact, chunk_artifact,
        {
            .chunk0 = chunk0,
            .done0 = done0,
            .done1 = done1,
            .total0 = total0,
            .chunk_index = chunk_idx,
            .num_threads = reorder_state.num_thr,
            .use_spill = use_spill,
            .singleton_writer = streams.singleton_writer.get(),
            .spill_files = spill_files,
            .read_ids = partition_ids,
        });

    if (!use_similarity_partitions) {
      done0 += chunk0;
      done1 += chunk1;
    }
    global_offset += reorder_state.numreads;
    ++chunk_idx;
  }

  if (use_spill) {
    if (use_similarity_partitions) {
      partitions.finish();
    }
    streams.close_spill(spill_dir);
    const bool singleton_order_spilled = detail::match_spilled_singletons(
        artifact, singleton_chunks, kReorderChunkReads, reorder_state, cp,
        spill_files);
    // Write all remaining in-memory buffers to their spill files.
    // This completes the same layout that spill_reorder_encoder_artifact
    // would produce; the workflow can then load via
    // load_reorder_encoder_artifact.
    detail::finalize_reorder_spill(artifact, input_artifact, spill_files,
                                   reorder_state.num_thr,
                                   singleton_order_spilled);
    return artifact;
  }

  if (use_chunked) {
    std::string().swap(input_artifact.clean_read_streams.at(0));
    std::string().swap(input_artifact.clean_read_streams.at(1));
  }

  if (!input_artifact.n_read_file.empty()) {
    artifact.n_read_bytes =
        detail::read_reorder_input_file(input_artifact.n_read_file);
    artifact.n_read_order_bytes =
        detail::read_reorder_input_file(input_artifact.n_read_order_file);
  } else {
    artifact.n_read_bytes = std::move(input_artifact.n_read_bytes);
    artifact.n_read_order_bytes = std::move(input_artifact.n_read_order_bytes);
  }
  spring::Logger::log_info_lazy([&]() -> decltype(auto) { return "Done!"; });
  return artifact;
}
} // namespace spring

#endif // SPRING_READ_REORDERING_IMPL_H_
