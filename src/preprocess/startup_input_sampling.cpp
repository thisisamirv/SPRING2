#include "startup_input_sampling.h"

#include "input_preparation.h"
#include "io_utils.h"
#include "text_format.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <limits>
#include <stdexcept>
#include <string>

namespace spring {
namespace {

constexpr uint64_t kSampleFragments = 10000;

auto sample_line(std::istream &input, std::string &line, bool &saw_crlf,
                 line_form_counts &forms) -> bool {
  if (!std::getline(input, line)) {
    return false;
  }
  const bool crlf = !line.empty() && line.back() == '\r';
  if (!input.eof()) {
    if (crlf) {
      ++forms.crlf;
    } else {
      ++forms.lf;
    }
  }
  if (crlf) {
    saw_crlf = true;
    line.pop_back();
  }
  return true;
}

auto sample_fastq(std::istream &input, std::string &sequence, bool &saw_crlf,
                  line_form_counts &forms) -> bool {
  std::string header;
  if (!sample_line(input, header, saw_crlf, forms) ||
      (header.empty() && input_exhausted(input))) {
    return false;
  }
  std::string plus;
  std::string quality;
  if (!sample_line(input, sequence, saw_crlf, forms) ||
      !sample_line(input, plus, saw_crlf, forms) ||
      !sample_line(input, quality, saw_crlf, forms)) {
    throw std::runtime_error("Invalid FASTQ while sampling startup reads.");
  }
  if (plus == "+") {
    ++forms.bare_plus;
  } else if (plus_repeats_header(plus, header)) {
    ++forms.repeated_plus;
  }
  return true;
}

auto sample_fasta(std::istream &input, std::string &pending_header,
                  std::string &sequence, bool &saw_crlf,
                  line_form_counts &forms) -> bool {
  std::string line;
  if (pending_header.empty()) {
    while (sample_line(input, line, saw_crlf, forms)) {
      if (!line.empty() && (line.front() == '>' || line.front() == '@')) {
        pending_header = line;
        break;
      }
    }
  }
  if (pending_header.empty()) {
    return false;
  }
  pending_header.clear();
  sequence.clear();
  while (sample_line(input, line, saw_crlf, forms)) {
    if (!line.empty() && (line.front() == '>' || line.front() == '@')) {
      pending_header = line;
      break;
    }
    sequence += line;
  }
  return true;
}

void note_sequence(const std::string &sequence,
                   input_detection_summary &summary) {
  const auto length = static_cast<uint32_t>(
      (std::min)(sequence.size(), static_cast<std::size_t>(
                                      std::numeric_limits<uint32_t>::max())));
  summary.max_read_length = (std::max)(summary.max_read_length, length);
  summary.contains_non_acgtn_symbols |=
      std::ranges::any_of(sequence, [](char base) {
        return base != 'A' && base != 'C' && base != 'G' && base != 'T' &&
               base != 'N' && base != '\r' && base != '\n';
      });
}

} // namespace

auto sample_startup_input(const std::string &input_1,
                          const std::string &input_2, bool paired_end,
                          bool fasta_input) -> input_detection_summary {
  gzip_istream first(input_1);
  if (!first.is_open()) {
    throw std::runtime_error("Can't open input for startup sampling: " +
                             input_1);
  }
  gzip_istream second;
  if (paired_end && !second.open(input_2)) {
    throw std::runtime_error("Can't open input for startup sampling: " +
                             input_2);
  }

  input_detection_summary summary;
  std::string pending_1;
  std::string pending_2;
  std::string sequence;
  const auto read = [&](std::istream &input, std::string &pending,
                        std::size_t stream) {
    const bool found = fasta_input
                           ? sample_fasta(input, pending, sequence,
                                          summary.use_crlf_by_stream.at(stream),
                                          summary.sampled_forms.at(stream))
                           : sample_fastq(input, sequence,
                                          summary.use_crlf_by_stream.at(stream),
                                          summary.sampled_forms.at(stream));
    if (found) {
      note_sequence(sequence, summary);
    }
    return found;
  };
  while (summary.sampled_fragments < kSampleFragments &&
         read(first, pending_1, 0)) {
    if (paired_end && !read(second, pending_2, 1)) {
      throw std::runtime_error(
          "Paired-end input truncated during startup sampling.");
    }
    ++summary.sampled_fragments;
  }
  return summary;
}

} // namespace spring
