// Declares low-level byte-pointer helpers used by binary I/O and archive
// serialization code throughout the project.

#ifndef SPRING_CORE_UTILS_H_
#define SPRING_CORE_UTILS_H_

namespace spring {

template <typename T> inline auto byte_ptr(T *value) -> char * {
  // C++ permits byte access through char pointers for object representations.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void)
  return reinterpret_cast<char *>(value);
}

template <typename T> inline auto byte_ptr(const T *value) -> const char * {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void)
  return reinterpret_cast<const char *>(value);
}

template <typename T>
inline auto unsigned_byte_ptr(T *value) -> unsigned char * {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void)
  return reinterpret_cast<unsigned char *>(value);
}

template <typename T>
inline auto unsigned_byte_ptr(const T *value) -> const unsigned char * {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void)
  return reinterpret_cast<const unsigned char *>(value);
}

} // namespace spring

#endif // SPRING_CORE_UTILS_H_
