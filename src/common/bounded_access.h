// Bounds-checked element access for containers that lack .at() (span,
// string_view) or where clang-tidy rejects unchecked operator[].

#ifndef SPRING_BOUNDED_ACCESS_H_
#define SPRING_BOUNDED_ACCESS_H_

#include <cstddef>
#include <iterator>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace spring {

template <typename Container>
constexpr auto at(Container &&container, std::size_t index) -> decltype(auto) {
  if (index >= std::size(container)) {
    throw std::out_of_range("spring::at: index out of range");
  }
  // Single intentional unchecked access after an explicit bounds check.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
  return std::forward<Container>(container)[index];
}

// Pointer into a container at `offset`, without pointer arithmetic in the
// caller.
template <typename Container>
auto offset_data(Container &container, std::size_t offset)
    -> decltype(container.data()) {
  using element_type = std::remove_pointer_t<decltype(container.data())>;
  const std::span<element_type> bytes(container.data(), container.size());
  return bytes.subspan(offset).data();
}

} // namespace spring

#endif // SPRING_BOUNDED_ACCESS_H_
