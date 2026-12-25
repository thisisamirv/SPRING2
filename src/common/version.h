// Declares the shared SPRING2 version string embedded in the CLI, metadata,
// and tests.

#ifndef SPRING_VERSION_H_
#define SPRING_VERSION_H_

#include <string_view>

namespace spring {
inline constexpr std::string_view VERSION = "2.0.0";
} // namespace spring

#endif // SPRING_VERSION_H_
