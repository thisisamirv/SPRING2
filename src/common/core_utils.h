// Declares low-level byte-pointer helpers used by binary I/O and archive
// serialization code throughout the project.

#ifndef SPRING_CORE_UTILS_H_
#define SPRING_CORE_UTILS_H_

#include <type_traits>

namespace spring {

namespace detail {

template <typename Byte, typename T>
inline auto representation_ptr(T *value)
    -> std::conditional_t<std::is_const_v<T>, const Byte, Byte> * {
  // C++ permits char and unsigned char access to object representations.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,bugprone-casting-through-void)
  return reinterpret_cast<
      std::conditional_t<std::is_const_v<T>, const Byte, Byte> *>(value);
}

} // namespace detail

template <typename T> inline auto byte_ptr(T *value) {
  return detail::representation_ptr<char>(value);
}

template <typename T> inline auto unsigned_byte_ptr(T *value) {
  return detail::representation_ptr<unsigned char>(value);
}

} // namespace spring

#endif // SPRING_CORE_UTILS_H_
