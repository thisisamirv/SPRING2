// Shared helpers for building std::ios open modes without signed bit-or.

#ifndef SPRING_STREAM_MODES_H_
#define SPRING_STREAM_MODES_H_

#include <ios>

namespace spring {

// Combine binary mode with extra flags (e.g. std::ios::app, std::ios::ate).
// The standard open-mode type is a bitmask that some implementations model as
// a signed enum, so the combination is done on unsigned values.
[[nodiscard]] inline auto binary_open_mode(const std::ios::openmode extra = {})
    -> std::ios::openmode {
  return static_cast<std::ios::openmode>(
      static_cast<unsigned>(std::ios::binary) | static_cast<unsigned>(extra));
}

} // namespace spring

#endif // SPRING_STREAM_MODES_H_
