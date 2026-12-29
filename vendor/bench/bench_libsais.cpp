#include "../scripts/libsais.h"
#include "benchmark.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

// Match the sample spacing used by the retained libbsc BWT wrapper.
auto sampling_stride(int32_t length) -> int32_t {
  constexpr int32_t kBwtTargetSampleCount = 8;
  constexpr unsigned int kByteShift = 8U;
  constexpr unsigned int kHalfWordShift = 16U;
  auto bits = static_cast<std::uint32_t>(length / kBwtTargetSampleCount);
  bits |= bits >> 1U;
  bits |= bits >> 2U;
  bits |= bits >> 4U;
  bits |= bits >> kByteShift;
  bits |= bits >> kHalfWordShift;
  return static_cast<int32_t>((bits >> 1U) + 1U);
}

auto run_pattern(const benchmark::Options &options, const char *pattern)
    -> void {
  const auto input = benchmark::make_bytes(options.size, pattern);
  const auto length = static_cast<int32_t>(input.size());
  const auto stride = sampling_stride(length);
  const auto sample_count = (static_cast<std::size_t>(length - 1) /
                             static_cast<std::size_t>(stride)) +
                            1;
  std::vector<int32_t> forward_workspace(input.size());
  std::vector<int32_t> inverse_workspace(input.size() + 1);
  std::vector<int32_t> samples(sample_count);
  std::vector<unsigned char> transformed(input.size());
  std::vector<unsigned char> sampled(input.size());
  std::vector<unsigned char> output(input.size());

  const auto index = libsais_bwt(input.data(), transformed.data(),
                                 forward_workspace.data(), length);
  benchmark::require(index > 0 && index <= length, "libsais BWT failed");
  benchmark::require(libsais_bwt_aux(input.data(), sampled.data(),
                                     forward_workspace.data(), length, stride,
                                     samples.data()) == 0,
                     "libsais sampled BWT failed");
  benchmark::require(transformed == sampled && samples.front() == index,
                     "libsais BWT variants disagree");
  for (const auto sample : samples) {
    benchmark::require(sample > 0 && sample <= length,
                       "libsais sample index out of range");
  }
  const auto reset_output = [&] {
    for (std::size_t i = 0; i < input.size(); ++i) {
      output.at(i) = static_cast<unsigned char>(input.at(i) ^ UINT8_MAX);
    }
  };
  reset_output();
  benchmark::require(libsais_unbwt(transformed.data(), output.data(),
                                   inverse_workspace.data(), length,
                                   index) == 0,
                     "libsais inverse BWT failed");
  benchmark::require(output == input, "libsais inverse BWT mismatch");
  reset_output();
  benchmark::require(libsais_unbwt_aux(sampled.data(), output.data(),
                                       inverse_workspace.data(), length, stride,
                                       samples.data()) == 0,
                     "libsais sampled inverse BWT failed");
  benchmark::require(output == input, "libsais sampled inverse BWT mismatch");

  const double mib = static_cast<double>(input.size()) / 1048576.0;
  const std::string prefix = std::string(pattern) + "/";
  // Buffers and inverse fixtures are reused; libsais' internal allocations
  // remain part of each call. Out-of-place calls do not require a per-iteration
  // copy.
  benchmark::run("libsais", prefix + "bwt", "MiB/s", mib, options, [&] {
    const auto result = libsais_bwt(input.data(), transformed.data(),
                                    forward_workspace.data(), length);
    benchmark::require(result > 0 && result <= length, "libsais BWT failed");
    benchmark::consume(static_cast<std::uint64_t>(result) + transformed.at(0));
  });
  benchmark::run("libsais", prefix + "bwt_sampled", "MiB/s", mib, options, [&] {
    const auto result =
        libsais_bwt_aux(input.data(), sampled.data(), forward_workspace.data(),
                        length, stride, samples.data());
    benchmark::require(result == 0, "libsais sampled BWT failed");
    benchmark::consume(static_cast<std::uint64_t>(samples.at(0)) +
                       sampled.at(0));
  });
  benchmark::run("libsais", prefix + "unbwt", "MiB/s", mib, options, [&] {
    const auto result = libsais_unbwt(transformed.data(), output.data(),
                                      inverse_workspace.data(), length, index);
    benchmark::require(result == 0, "libsais inverse BWT failed");
    benchmark::consume(output.at(0));
  });
  benchmark::run(
      "libsais", prefix + "unbwt_sampled", "MiB/s", mib, options, [&] {
        const auto result = libsais_unbwt_aux(sampled.data(), output.data(),
                                              inverse_workspace.data(), length,
                                              stride, samples.data());
        benchmark::require(result == 0, "libsais sampled inverse BWT failed");
        benchmark::consume(output.at(0));
      });
}

} // namespace

auto main(int argc, char **argv) -> int {
  return benchmark::run_main(
      argc, argv, "libsais", [](const benchmark::Options &options) {
        for (const char *pattern : {"dna", "qualities", "random"}) {
          run_pattern(options, pattern);
        }
      });
}
