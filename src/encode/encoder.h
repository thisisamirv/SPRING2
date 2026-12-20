// Declares encoder interfaces and shared state used by the overlap-based
// read encoding stage.

#ifndef SPRING_ENCODER_H_
#define SPRING_ENCODER_H_

#include "params.h"
#include "raii.h"
#include "read_reordering.h"
#include "stream_reordering.h"
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <list>
#include <span>
#include <string>
#include <vector>

namespace spring {

// Forward declarations for types defined in bitset_dictionary.h or
// encoder_impl.h
class bbhashdict;
struct compression_params;
template <size_t bitset_size> struct encoder_global_b;

struct encoder_global {
  uint32_t numreads = 0;
  uint32_t numreads_s = 0;
  uint32_t numreads_N = 0;
  int numdict_s = NUM_DICT_ENCODER;

  int max_readlen = 0;
  int num_thr = 0;

  // 256×256 so writecontig can index any uint8_t after uppercasing; unset
  // entries stay '\0' and must be rejected rather than emitted.
  std::array<std::array<char, 256>, 256> enc_noise{};
  bool bisulfite_ternary = false;
  // 'C' => pack {A,G,T}; 'G' => pack {A,C,T}. Meaningful only when ternary.
  char bisulfite_ternary_escape_base = 'C';
  // When non-empty, the encoder flushes per-thread metadata to this directory
  // instead of accumulating all entries in RAM.  Set from
  // compression_params::encoding::encoder_metadata_spill_dir.
  std::string metadata_spill_dir;
};

struct contig_reads {
  std::string read;
  int64_t pos = 0;
  char RC = 0;
  uint32_t order = 0;
  uint16_t read_length = 0;
};

struct encoded_metadata_buffer {
  std::string sequence_bytes;
  uint64_t sequence_base_count = 0;
  std::vector<uint64_t> position_entries;
  std::string noise_serialized;
  std::vector<uint16_t> noise_positions;
  std::vector<uint32_t> read_order_entries;
  std::string orientation_entries;
  std::vector<uint16_t> read_length_entries;
};

struct encoder_lock_groups {
  std::span<SpringMutex> read;
  std::span<SpringMutex> dictionary;
};

// Non-template helpers (definitions in encoder.cpp)
[[nodiscard]] auto buildcontig(std::list<contig_reads> &current_contig,
                               const uint32_t &list_size) -> std::string;

auto writecontig(const std::string &ref,
                 std::list<contig_reads> &current_contig,
                 encoded_metadata_buffer &metadata_output,
                 const encoder_global &eg, uint64_t &abs_pos) -> void;

[[nodiscard]] auto pack_compress_seq(
    const encoder_global &encoder_state,
    const std::vector<encoded_metadata_buffer> &thread_metadata_outputs,
    uint64_t *thread_sequence_lengths) -> std::string;

auto getDataParams(encoder_global &eg, const compression_params &cp,
                   const reorder_encoder_artifact &reorder_artifact) -> void;

auto correct_order(uint32_t *order_s, const encoder_global &eg,
                   reorder_encoder_artifact &reorder_artifact) -> void;

// Template interface (definitions in encoder_impl.h)
template <size_t bitset_size>
auto bitsettostring(std::bitset<bitset_size> encoded_bases, uint16_t readlen,
                    const encoder_global_b<bitset_size> &egb) -> std::string;

template <size_t bitset_size>
void encode(std::bitset<bitset_size> *reads, bbhashdict *dictionaries,
            const uint32_t *read_orders, uint16_t *read_lengths,
            uint8_t *remaining_reads, const encoder_lock_groups &locks,
            std::vector<encoded_metadata_buffer> &thread_metadata_outputs,
            const reorder_encoder_artifact &reorder_artifact,
            const encoder_global &encoder_state,
            const encoder_global_b<bitset_size> &egb);

template <size_t bitset_size>
void setglobalarrays(encoder_global &encoder_state,
                     encoder_global_b<bitset_size> &egb);

template <size_t bitset_size>
void readsingletons(std::bitset<bitset_size> *read, uint32_t *order_s,
                    uint16_t *read_lengths_s,
                    const reorder_encoder_artifact &reorder_artifact,
                    const encoder_global &encoder_state,
                    const encoder_global_b<bitset_size> &egb);

template <size_t bitset_size>
auto encoder_main(const reorder_encoder_artifact &reorder_artifact,
                  compression_params &cp) -> reordered_stream_artifact;

} // namespace spring

#endif // SPRING_ENCODER_H_
