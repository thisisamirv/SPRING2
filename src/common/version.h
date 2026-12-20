// Declares the shared SPRING2 version string embedded in the CLI, metadata,
// and tests.

#ifndef SPRING_VERSION_H_
#define SPRING_VERSION_H_

namespace spring {
// Kept as a null-terminated array for existing C-string and resource consumers.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays)
constexpr char VERSION[] = "1.5.0";
} // namespace spring

#endif // SPRING_VERSION_H_
