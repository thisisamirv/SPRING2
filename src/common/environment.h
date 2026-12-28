// Owned environment-variable reads shared by configuration code.

#ifndef SPRING_ENVIRONMENT_H_
#define SPRING_ENVIRONMENT_H_

#include <optional>
#include <string>
#include <string_view>

namespace spring {

// Returns nullopt when a variable is absent and an empty string when it is
// present but empty. On POSIX, callers must ensure the process environment is
// not being mutated concurrently while this function reads/copies the value.
[[nodiscard]] auto read_environment_variable(std::string_view variable_name)
    -> std::optional<std::string>;

} // namespace spring

#endif // SPRING_ENVIRONMENT_H_
