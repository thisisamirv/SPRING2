#include "sra_metadata.h"

#include "common/sra_accessions.h"
#include "metadata_http.h"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace spring {
namespace {

constexpr int kHttpOk = 200;

auto split_tsv_row(std::string_view row) -> sra_metadata_record {
  sra_metadata_record result;
  for (std::size_t i = 0; i < result.size(); ++i) {
    const auto tab = row.find('\t');
    if ((i + 1 == result.size()) != (tab == std::string_view::npos)) {
      throw std::runtime_error("ENA returned an invalid metadata row.");
    }
    result.at(i) = row.substr(0, tab);
    if (tab != std::string_view::npos) {
      row.remove_prefix(tab + 1);
    }
  }
  return result;
}

auto next_line(std::string_view &text) -> std::string_view {
  const auto end = text.find('\n');
  auto line = text.substr(0, end);
  if (end == std::string_view::npos) {
    text = {};
  } else {
    text.remove_prefix(end + 1);
  }
  if (line.ends_with('\r')) {
    line.remove_suffix(1);
  }
  return line;
}

} // namespace

auto parse_sra_metadata(std::string_view response, std::string_view accession)
    -> sra_metadata_record {
  const auto header = split_tsv_row(next_line(response));
  for (std::size_t i = 0; i < header.size(); ++i) {
    if (header.at(i) != kSraMetadataFields.at(i)) {
      throw std::runtime_error("ENA returned unexpected metadata fields.");
    }
  }
  if (response.empty()) {
    throw std::runtime_error("ENA returned no metadata for " +
                             std::string(accession) + ".");
  }
  auto record = split_tsv_row(next_line(response));
  if (!response.empty() || record.front() != accession) {
    throw std::runtime_error("ENA returned unexpected results for " +
                             std::string(accession) + ".");
  }
  return record;
}

auto fetch_sra_metadata(const sra_accession_set &accessions) -> sra_metadata {
  if (accessions.empty()) {
    throw std::runtime_error(
        "--fetch-metadata requires an SRA number recorded in the archive.");
  }

  std::string fields;
  for (const auto field : kSraMetadataFields) {
    if (!fields.empty()) {
      fields += ',';
    }
    fields += field;
  }

  sra_metadata records;
  records.reserve(accessions.size());
  for (const auto &accession : accessions) {
    if (!is_sra_run_accession(accession)) {
      throw std::runtime_error("Invalid SRA accession: " + accession);
    }
    metadata_http_response response{};
    try {
      std::string path = "/ena/portal/api/filereport?accession=";
      path += accession;
      path += "&result=read_run&fields=";
      path += fields;
      path += "&format=tsv";
      response = metadata_http_get(path);
    } catch (const std::runtime_error &error) {
      throw std::runtime_error("Failed to fetch metadata for " + accession +
                               ": " + error.what());
    }
    if (response.status != kHttpOk) {
      throw std::runtime_error("ENA returned HTTP " +
                               std::to_string(response.status) + " for " +
                               accession + ".");
    }
    records.push_back(parse_sra_metadata(response.body, accession));
  }
  return records;
}

} // namespace spring
