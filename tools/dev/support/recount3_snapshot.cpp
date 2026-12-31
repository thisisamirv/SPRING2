#include "recount3_snapshot.h"
#include "gzip_input.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <filesystem>
#include <istream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace recount3_snapshot {
namespace {

constexpr std::array<std::string_view, 8> kFields = {
    "DataSource:Type", "snaptron_id", "chromosome",    "start", "end",
    "strand",          "samples",     "samples_count",
};
constexpr std::size_t kGtfColumnCount = 9;
constexpr std::size_t kGtfStrandColumn = 6;
constexpr std::size_t kSnaptronStrandColumn = 5;

auto split(std::string_view text, char delimiter) -> std::vector<std::string> {
  std::vector<std::string> result;
  std::size_t start = 0;
  for (;;) {
    const auto end = text.find(delimiter, start);
    result.emplace_back(text.substr(start, end - start));
    if (end == std::string_view::npos) {
      return result;
    }
    start = end + 1;
  }
}

auto tsv_fields(std::string_view line) -> std::vector<std::string> {
  std::vector<std::string> fields;
  std::string field;
  bool quoted = false;
  bool closed = false;
  for (std::size_t i = 0; i < line.size(); ++i) {
    const char ch = line.at(i);
    if (quoted) {
      if (ch == '"') {
        if (i + 1 < line.size() && line.at(i + 1) == '"') {
          field += '"';
          ++i;
        } else {
          quoted = false;
          closed = true;
        }
      } else {
        field += ch;
      }
    } else if (ch == '\t') {
      fields.push_back(std::move(field));
      field.clear();
      closed = false;
    } else if (ch == '"' && field.empty() && !closed) {
      quoted = true;
    } else if (closed) {
      throw std::runtime_error("Malformed quoted TSV field");
    } else {
      field += ch;
    }
  }
  if (quoted) {
    throw std::runtime_error("Unterminated quoted TSV field");
  }
  fields.push_back(std::move(field));
  return fields;
}

auto number(std::string_view text) -> std::size_t {
  std::size_t value = 0;
  const auto *const begin = text.data();
  const auto *const end =
      std::next(begin, static_cast<std::ptrdiff_t>(text.size()));
  const auto result = std::from_chars(begin, end, value);
  if (text.empty() || result.ec != std::errc{} || result.ptr != end) {
    throw std::runtime_error("Invalid integer: " + std::string(text));
  }
  return value;
}

auto attribute(const std::string &attributes, const char *name) -> std::string {
  for (const auto &part : split(attributes, ';')) {
    const auto first = part.find_first_not_of(' ');
    if (first == std::string::npos) {
      continue;
    }
    const auto separator = part.find(' ', first);
    if (separator == std::string::npos ||
        std::string_view(part).substr(first, separator - first) != name) {
      continue;
    }
    const auto start = part.find_first_not_of(' ', separator);
    if (start == std::string::npos) {
      return {};
    }
    auto value = part.substr(start);
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
      value = value.substr(1, value.size() - 2);
    }
    return value;
  }
  return {};
}

void append_field(std::string &output, const std::string &field) {
  if (field.find_first_of("\t\"\r\n") == std::string::npos) {
    output += field;
    return;
  }
  output += '"';
  for (const char ch : field) {
    if (ch == '"') {
      output += '"';
    }
    output += ch;
  }
  output += '"';
}

void strip_cr(std::string &line) {
  if (!line.empty() && line.back() == '\r') {
    line.pop_back();
  }
}

auto encode_query(std::string_view value) -> std::string {
  constexpr std::string_view hex = "0123456789ABCDEF";
  constexpr unsigned int kHexDigitMask = 15U;
  std::string result;
  for (const unsigned char ch : value) {
    if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
        (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' ||
        ch == '~') {
      result += static_cast<char>(ch);
    } else {
      result += '%';
      result += hex.at(ch >> 4U);
      result += hex.at(ch & kHexDigitMask);
    }
  }
  return result;
}
} // namespace

auto read_regions(const std::filesystem::path &annotation,
                  const std::vector<std::string> &transcripts)
    -> std::vector<Region> {
  const std::set<std::string> wanted(transcripts.begin(), transcripts.end());
  if (wanted.size() != transcripts.size()) {
    throw std::runtime_error("Duplicate selected transcript IDs");
  }
  struct Gene {
    std::string chromosome;
    std::size_t start{};
    std::size_t end{};
    std::string strand;
  };
  std::map<std::string, Gene> genes;
  std::map<std::string, std::string> selected;
  std::set<std::string> selected_transcripts;
  std::vector<std::string> order;
  spring::dev::GzipInput input(annotation);
  std::string line;
  while (input.getline(line)) {
    if (!line.empty() && line.front() == '#') {
      continue;
    }
    const auto fields = split(line, '\t');
    if (fields.size() != kGtfColumnCount) {
      throw std::runtime_error("Malformed GTF row");
    }
    if (fields.at(2) != "gene" && fields.at(2) != "transcript") {
      continue;
    }
    const auto gene_id = attribute(fields.at(8), "gene_id");
    if (fields.at(2) == "transcript") {
      const auto transcript = attribute(fields.at(8), "transcript_id");
      if (wanted.contains(transcript)) {
        if (gene_id.empty()) {
          throw std::runtime_error("Selected transcript has no gene ID");
        }
        if (!selected_transcripts.insert(transcript).second ||
            !selected.emplace(gene_id, transcript).second) {
          throw std::runtime_error(
              "Selected transcript IDs do not map one-to-one to genes");
        }
        order.push_back(gene_id);
      }
    } else {
      if (gene_id.empty()) {
        throw std::runtime_error("GTF gene row has no gene ID");
      }
      genes.insert_or_assign(gene_id, Gene{
                                          .chromosome = fields.at(0),
                                          .start = number(fields.at(3)),
                                          .end = number(fields.at(4)),
                                          .strand = fields.at(kGtfStrandColumn),
                                      });
    }
  }
  if (selected.size() != transcripts.size()) {
    throw std::runtime_error(
        "Selected transcript IDs do not map one-to-one to genes");
  }
  std::vector<Region> result;
  for (const auto &gene_id : order) {
    const auto gene = genes.find(gene_id);
    if (gene == genes.end()) {
      throw std::runtime_error("Missing GTF gene row for " + gene_id);
    }
    result.push_back({
        .transcript = selected.at(gene_id),
        .chromosome = gene->second.chromosome,
        .start = gene->second.start,
        .end = gene->second.end,
        .strand = gene->second.strand,
    });
  }
  return result;
}

auto read_samples(std::istream &input) -> std::vector<std::size_t> {
  const std::set<std::string> excluded_runs = {
      "SRR554369",   "SRR16559779", "SRR2876096",  "ENCFF000MNC", "ENCFF312AWH",
      "ENCFF672ONG", "ENCFF951LHO", "ENCFF774CPY", "ENCFF160WRX",
  };
  const std::set<std::string> excluded_studies = {"PRJNA774147", "PRJNA283282"};
  const std::array<std::string_view, 4> required = {
      "rail_id",
      "run_accession",
      "study_accession",
      "library_strategy",
  };
  std::array<std::size_t, 4> columns{};
  std::vector<std::size_t> result;
  std::set<std::size_t> seen;
  std::string line;
  bool header = false;
  while (std::getline(input, line)) {
    strip_cr(line);
    if ((!line.empty() && line.front() == '#') || line.empty()) {
      continue;
    }
    const auto fields = tsv_fields(line);
    if (!header) {
      for (std::size_t i = 0; i < required.size(); ++i) {
        const auto found = std::ranges::find(fields, required.at(i));
        if (found == fields.end()) {
          throw std::runtime_error("Missing cohort column: " +
                                   std::string(required.at(i)));
        }
        columns.at(i) = static_cast<std::size_t>(found - fields.begin());
      }
      header = true;
      continue;
    }
    if (*std::ranges::max_element(columns) >= fields.size()) {
      throw std::runtime_error("Malformed sample cohort row");
    }
    const auto id = number(fields.at(columns.at(0)));
    const auto &run = fields.at(columns.at(1));
    if (fields.at(columns.at(3)) != "RNA-Seq") {
      throw std::runtime_error("Non-RNA-seq sample in cohort: " + run);
    }
    if (excluded_runs.contains(run) ||
        excluded_studies.contains(fields.at(columns.at(2)))) {
      throw std::runtime_error("Benchmark sample in cohort: " + run);
    }
    if (!seen.insert(id).second) {
      throw std::runtime_error("Duplicate recount3 rail ID: " +
                               std::to_string(id));
    }
    result.push_back(id);
  }
  if (input.bad()) {
    throw std::runtime_error("Cannot read sample cohort");
  }
  if (result.empty()) {
    throw std::runtime_error("The pinned sample cohort is empty");
  }
  return result;
}

auto request_path(const std::vector<Region> &regions,
                  const std::vector<std::size_t> &samples) -> std::string {
  std::string locations;
  for (const auto &region : regions) {
    if (!locations.empty()) {
      locations += ',';
    }
    locations += region.chromosome + ':' + std::to_string(region.start) + '-' +
                 std::to_string(region.end);
  }
  std::string ids;
  for (const auto id : samples) {
    if (!ids.empty()) {
      ids += ',';
    }
    ids += std::to_string(id);
  }
  return "/srav3h/snaptron?regions=" + encode_query(locations) +
         "&contains=1&fields=" +
         encode_query("snaptron_id,chromosome,start,end,strand,samples,"
                      "samples_count") +
         "&sids=" + encode_query(ids);
}

auto annotate(std::istream &input, const std::vector<Region> &regions)
    -> Snapshot {
  Snapshot result{
      .text = "# Snaptron srav3h junction snapshot (recount3-derived human SRA "
              "v3)\n"
              "# owner_transcript_id: unique GENCODE v49 selected-gene span "
              "and strand "
              "match\n"
              "DataSource:Type\tsnaptron_"
              "id\tchromosome\tstart\tend\tstrand\tsamples\t"
              "samples_count\towner_transcript_id\n",
      .rows = 0,
      .skipped = 0,
  };
  std::string line;
  if (!std::getline(input, line)) {
    throw std::runtime_error("Missing Snaptron header");
  }
  strip_cr(line);
  const auto header = tsv_fields(line);
  if (header.size() != kFields.size() ||
      !std::equal(header.begin(), header.end(), kFields.begin())) {
    throw std::runtime_error("Unexpected Snaptron fields");
  }
  while (std::getline(input, line)) {
    strip_cr(line);
    if (line.empty()) {
      continue;
    }
    const auto fields = tsv_fields(line);
    if (fields.size() != kFields.size()) {
      throw std::runtime_error("Malformed Snaptron row");
    }
    if (fields.at(0) != "srav3h:I") {
      throw std::runtime_error("Unexpected Snaptron source: " + fields.at(0));
    }
    const auto start = number(fields.at(3));
    const auto end = number(fields.at(4));
    const Region *owner = nullptr;
    bool ambiguous = false;
    for (const auto &region : regions) {
      if (region.chromosome == fields.at(2) &&
          region.strand == fields.at(kSnaptronStrandColumn) &&
          region.start <= start && start <= end && end <= region.end) {
        if (owner != nullptr) {
          ambiguous = true;
          break;
        }
        owner = &region;
      }
    }
    if (owner == nullptr || ambiguous) {
      ++result.skipped;
      continue;
    }
    for (const auto &field : fields) {
      append_field(result.text, field);
      result.text += '\t';
    }
    append_field(result.text, owner->transcript);
    result.text += '\n';
    ++result.rows;
  }
  if (input.bad()) {
    throw std::runtime_error("Cannot read Snaptron response");
  }
  return result;
}

} // namespace recount3_snapshot
