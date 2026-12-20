// Declares small parsing and string-conversion helpers used across command
// handling and record parsing code.

#ifndef SPRING_PARSE_UTILS_H_
#define SPRING_PARSE_UTILS_H_

#include <cstdint>
#include <string>

namespace spring {

void remove_CR_from_end(std::string &str);
auto has_suffix(const std::string &value, const std::string &suffix) -> bool;

auto parse_int_or_throw(const std::string &value, const char *error_message)
    -> int;
auto parse_double_or_throw(const std::string &value, const char *error_message)
    -> double;
auto parse_uint64_or_throw(const std::string &value, const char *error_message)
    -> uint64_t;

// Decimal digits with ',' every three places from the right (e.g. 241219622
// -> "241,219,622"). Locale-independent; for human-readable byte counts in
// logs.
auto format_uint_with_commas(uint64_t value) -> std::string;

// True for CLI switch tokens (-t, --threads, --). False for bare values and
// numeric literals that start with '-' (e.g. -5, -1.5) so arity parsers do not
// treat negative numbers as missing option arguments.
auto is_cli_option_token(const std::string &token) -> bool;

// ID pattern recognition.
auto find_id_pattern(const std::string &id_1, const std::string &id_2)
    -> uint8_t;
auto check_id_pattern(const std::string &id_1, const std::string &id_2,
                      uint8_t paired_id_code) -> bool;
void modify_id(std::string &id, uint8_t paired_id_code);

} // namespace spring

#endif // SPRING_PARSE_UTILS_H_
