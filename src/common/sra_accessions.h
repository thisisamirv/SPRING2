#ifndef SPRING_SRA_ACCESSIONS_H_
#define SPRING_SRA_ACCESSIONS_H_

#include <algorithm>
#include <cstddef>
#include <functional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace spring {

inline constexpr std::string_view kSraAccessionsMember = "sra_accessions.txt";
inline constexpr std::size_t kMaxSraMetadataBytes =
    std::size_t{16} * 1024U * 1024U;
inline constexpr std::string_view kSraAccessionLinePrefix = "accession=";
inline constexpr std::size_t kSraAccessionLineOverheadBytes =
    kSraAccessionLinePrefix.size() + 1;
using sra_accession_set = std::set<std::string, std::less<>>;

[[nodiscard]] inline auto is_sra_digit(char value) -> bool {
  return value >= '0' && value <= '9';
}

[[nodiscard]] inline auto is_srr_accession(std::string_view accession) -> bool {
  return accession.starts_with("SRR") && accession.size() > 3 &&
         std::ranges::all_of(accession.substr(3), is_sra_digit);
}

[[nodiscard]] inline auto srr_accession_from_header(std::string_view header)
    -> std::string_view {
  if (header.empty() || (header.front() != '@' && header.front() != '>')) {
    return {};
  }
  header.remove_prefix(1);
  if (!header.starts_with("SRR")) {
    return {};
  }
  std::size_t end = 3;
  while (end < header.size() && is_sra_digit(header.at(end))) {
    ++end;
  }
  if (end == 3) {
    return {};
  }
  const auto accession = header.substr(0, end);
  if (end < header.size() && header.at(end) == '.') {
    ++end;
    const auto spot_begin = end;
    while (end < header.size() && is_sra_digit(header.at(end))) {
      ++end;
    }
    if (end == spot_begin) {
      return {};
    }
  }
  if (end < header.size() && header.at(end) != ' ' && header.at(end) != '\t' &&
      header.at(end) != '/') {
    return {};
  }
  return accession;
}

inline void note_srr_accession(sra_accession_set &accessions,
                               std::string_view header) {
  const auto accession = srr_accession_from_header(header);
  if (!accession.empty() && !accessions.contains(accession)) {
    accessions.emplace(accession);
  }
}

[[nodiscard]] inline auto
serialize_sra_accessions(const sra_accession_set &accessions) -> std::string {
  std::string result = "version=SPRING2_SRA_V1\n";
  const std::size_t max_content_bytes =
      kMaxSraMetadataBytes - kSraAccessionLineOverheadBytes;
  for (const auto &accession : accessions) {
    if (result.size() > max_content_bytes ||
        accession.size() > max_content_bytes - result.size()) {
      throw std::runtime_error("SRA accession metadata exceeds maximum size.");
    }
    result += kSraAccessionLinePrefix;
    result += accession;
    result += '\n';
  }
  return result;
}

[[nodiscard]] inline auto parse_sra_accessions(std::string_view text)
    -> sra_accession_set {
  constexpr std::string_view version = "version=SPRING2_SRA_V1\n";
  if (!text.starts_with(version) || text.size() > kMaxSraMetadataBytes) {
    throw std::runtime_error("Invalid SRA accession metadata.");
  }
  text.remove_prefix(version.size());
  sra_accession_set accessions;
  while (!text.empty()) {
    const auto end = text.find('\n');
    if (end == std::string_view::npos ||
        !text.substr(0, end).starts_with(kSraAccessionLinePrefix)) {
      throw std::runtime_error("Invalid SRA accession metadata.");
    }
    const auto accession = text.substr(kSraAccessionLinePrefix.size(),
                                       end - kSraAccessionLinePrefix.size());
    if (!is_srr_accession(accession) || !accessions.emplace(accession).second) {
      throw std::runtime_error("Invalid SRA accession metadata.");
    }
    text.remove_prefix(end + 1);
  }
  if (accessions.empty()) {
    throw std::runtime_error("Empty SRA accession metadata.");
  }
  return accessions;
}

} // namespace spring

#endif // SPRING_SRA_ACCESSIONS_H_
