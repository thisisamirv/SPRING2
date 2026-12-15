// Declares small parsing and string-conversion helpers used across command
// handling and record parsing code.

#ifndef SPRING_PARSE_UTILS_H_
#define SPRING_PARSE_UTILS_H_

#include <cstdint>
#include <string>

namespace spring {

void remove_CR_from_end(std::string &str);
bool has_suffix(const std::string &value, const std::string &suffix);

int parse_int_or_throw(const std::string &value, const char *error_message);
double parse_double_or_throw(const std::string &value,
                             const char *error_message);
uint64_t parse_uint64_or_throw(const std::string &value,
                               const char *error_message);

// Decimal digits with ',' every three places from the right (e.g. 241219622
// -> "241,219,622"). Locale-independent; for human-readable byte counts in
// logs.
std::string format_uint_with_commas(uint64_t value);

// True for CLI switch tokens (-t, --threads, --). False for bare values and
// numeric literals that start with '-' (e.g. -5, -1.5) so arity parsers do not
// treat negative numbers as missing option arguments.
bool is_cli_option_token(const std::string &token);

// ID pattern recognition.
uint8_t find_id_pattern(const std::string &id_1, const std::string &id_2);
bool check_id_pattern(const std::string &id_1, const std::string &id_2,
                      uint8_t paired_id_code);
void modify_id(std::string &id, const uint8_t paired_id_code);

} // namespace spring

#endif // SPRING_PARSE_UTILS_H_
