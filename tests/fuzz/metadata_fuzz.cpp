#include "archive_integrity.h"
#include "bundle_manifest.h"
#include "params.h"
#include "text_format.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ios>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

extern "C" auto LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
    -> int {
  std::string bytes(size, '\0');
  if (size > 0) {
    std::memcpy(bytes.data(), data, size);
  }

  try {
    std::istringstream input(bytes, std::ios::binary);
    spring::compression_params params{};
    spring::read_compression_params(input, params);
  } catch (const std::runtime_error &error) {
    // Invalid metadata is expected; continue testing the text formats.
    static_cast<void>(error);
  }

  for (const bool default_crlf : {false, true}) {
    try {
      spring::text_format_restorer restorer(bytes, default_crlf, false);
      static_cast<void>(restorer.restore("@a\nAC\n+\nII\n"));
      static_cast<void>(restorer.matches_original());
    } catch (const std::runtime_error &error) {
      static_cast<void>(error);
    }
  }

  std::optional<spring::bundle_manifest> bundle;
  try {
    bundle = spring::read_bundle_manifest_from_string(bytes);
  } catch (const std::runtime_error &error) {
    // Invalid manifests are expected fuzz inputs.
    static_cast<void>(error);
  }
  if (bundle) {
    const std::string serialized = spring::serialize_bundle_manifest(*bundle);
    if (spring::serialize_bundle_manifest(
            spring::read_bundle_manifest_from_string(serialized)) !=
        serialized) {
      std::abort();
    }
  }

  std::optional<spring::archive_integrity_manifest> integrity;
  try {
    integrity = spring::parse_integrity_manifest(bytes);
  } catch (const std::runtime_error &error) {
    // Invalid manifests are expected fuzz inputs.
    static_cast<void>(error);
  }
  if (integrity) {
    const std::string serialized =
        spring::serialize_integrity_manifest(*integrity);
    if (spring::serialize_integrity_manifest(
            spring::parse_integrity_manifest(serialized)) != serialized) {
      std::abort();
    }
  }
  return 0;
}
