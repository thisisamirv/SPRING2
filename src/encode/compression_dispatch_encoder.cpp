// DNA/archive I/O / pipeline TUs Explicit encoder-template instantiations kept
// in a dedicated translation unit so they do not force reorder code into the
// same compile.

#include "compression/workflow/compression_dispatch_internal.h"
#include "encoder_impl.h"
#include "params.h"
#include "read_reordering.h"
#include "stream_reordering.h"
#include <array>
#include <cstddef>

namespace spring::dispatch_detail {

namespace {
template <size_t bitset_size>
[[nodiscard]] auto call_encoder_main(const reorder_encoder_artifact &artifact,
                                     compression_params &params)
    -> reordered_stream_artifact {
  return encoder_main<bitset_size>(artifact, params);
}
} // namespace

const std::array<encoder_template_main_fn, 24> encoder_dispatchers = {
    &call_encoder_main<kBitsetStep * 1>,  &call_encoder_main<kBitsetStep * 2>,
    &call_encoder_main<kBitsetStep * 3>,  &call_encoder_main<kBitsetStep * 4>,
    &call_encoder_main<kBitsetStep * 5>,  &call_encoder_main<kBitsetStep * 6>,
    &call_encoder_main<kBitsetStep * 7>,  &call_encoder_main<kBitsetStep * 8>,
    &call_encoder_main<kBitsetStep * 9>,  &call_encoder_main<kBitsetStep * 10>,
    &call_encoder_main<kBitsetStep * 11>, &call_encoder_main<kBitsetStep * 12>,
    &call_encoder_main<kBitsetStep * 13>, &call_encoder_main<kBitsetStep * 14>,
    &call_encoder_main<kBitsetStep * 15>, &call_encoder_main<kBitsetStep * 16>,
    &call_encoder_main<kBitsetStep * 17>, &call_encoder_main<kBitsetStep * 18>,
    &call_encoder_main<kBitsetStep * 19>, &call_encoder_main<kBitsetStep * 20>,
    &call_encoder_main<kBitsetStep * 21>, &call_encoder_main<kBitsetStep * 22>,
    &call_encoder_main<kBitsetStep * 23>, &call_encoder_main<kBitsetStep * 24>,
};

} // namespace spring::dispatch_detail
