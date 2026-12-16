// Chooses concrete template instantiations for reorder and encoder bitset sizes
// based on the dataset's read-length requirements.

#include "compression_dispatch_internal.h"
#include "params.h"
#include "read_reordering.h"
#include "stream_reordering.h"

#include <cstddef>
#include <stdexcept>
#include <utility>

namespace spring {
namespace {

auto dispatch_index(const size_t requested_bitset_size,
                    const size_t max_supported_bitset_size) -> size_t {
  // Template entry points are instantiated in 64-bit increments only.
  if (requested_bitset_size < dispatch_detail::kBitsetStep ||
      requested_bitset_size > max_supported_bitset_size ||
      (requested_bitset_size % dispatch_detail::kBitsetStep) != 0) {
    throw std::runtime_error("Wrong bitset size.");
  }

  return (requested_bitset_size / dispatch_detail::kBitsetStep) - 1;
}

} // namespace

auto rounded_bitset_size(const size_t encoded_bits_per_read) -> size_t {
  if (encoded_bits_per_read == 0) {
    throw std::runtime_error(
        "Cannot select reorder/encoder bitset size: max_readlen is 0 (no "
        "reads or empty sequences).");
  }
  return ((encoded_bits_per_read - 1) / dispatch_detail::kBitsetStep *
          dispatch_detail::kBitsetStep) +
         dispatch_detail::kBitsetStep;
}

auto call_reorder(reorder_input_artifact artifact, const compression_params &cp)
    -> reorder_encoder_artifact {
  const size_t reorder_bitset_size =
      rounded_bitset_size(2 * static_cast<size_t>(cp.read_info.max_readlen));
  return dispatch_detail::reorder_dispatchers.at(dispatch_index(
      reorder_bitset_size, dispatch_detail::kMaxReorderBitsetSize))(
      std::move(artifact), cp);
}

// Encoder templates take a mutable compression_params and update it in place.
auto call_encoder(const reorder_encoder_artifact &artifact,
                  // NOLINTNEXTLINE(misc-const-correctness)
                  compression_params &cp) -> reordered_stream_artifact {
  const size_t encoder_bitset_size =
      rounded_bitset_size(3 * static_cast<size_t>(cp.read_info.max_readlen));
  return dispatch_detail::encoder_dispatchers.at(dispatch_index(
      encoder_bitset_size, dispatch_detail::kMaxEncoderBitsetSize))(artifact,
                                                                    cp);
}

} // namespace spring
