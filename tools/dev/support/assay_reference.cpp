#include "assay_reference.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <future>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace assay_reference {
namespace {
constexpr std::size_t kChunkSize = std::size_t{4} * 1024U * 1024U;
constexpr unsigned int kGzipBufferBytes = 1024U * 1024U;
constexpr std::size_t kGzipReadBytes = 65536;
constexpr std::size_t kKmerLength = 31;
constexpr std::size_t kPrefixLength = 16;

struct Interval {
  std::string chrom;
  std::size_t start = 0;
  std::size_t end = 0;
  bool reverse = false;
};

class GzipInput {
public:
  explicit GzipInput(const std::filesystem::path &path)
      : file_(gzopen(path.string().c_str(), "rb")), path_(path.string()) {
    if (file_ == nullptr) {
      throw std::runtime_error("Cannot open " + path_);
    }
    if (gzbuffer(file_, kGzipBufferBytes) != 0) {
      gzclose(file_);
      file_ = nullptr;
      throw std::runtime_error("Cannot configure gzip input: " + path_);
    }
  }
  GzipInput(const GzipInput &) = delete;
  auto operator=(const GzipInput &) -> GzipInput & = delete;
  GzipInput(GzipInput &&) = delete;
  auto operator=(GzipInput &&) -> GzipInput & = delete;
  ~GzipInput() {
    if (file_ != nullptr) {
      gzclose(file_);
    }
  }

  auto getline(std::string &line) -> bool {
    line.clear();
    for (;;) {
      const auto newline = buffer_.find('\n', offset_);
      if (newline != std::string::npos) {
        line.append(buffer_, offset_, newline - offset_);
        offset_ = newline + 1;
        if (!line.empty() && line.back() == '\r') {
          line.pop_back();
        }
        return true;
      }
      line.append(buffer_, offset_, std::string::npos);
      std::array<char, kGzipReadBytes> bytes{};
      const int count =
          gzread(file_, bytes.data(), static_cast<unsigned int>(bytes.size()));
      int error = 0;
      const char *message = gzerror(file_, &error);
      if (count < 0 || (count == 0 && error != Z_OK && error != Z_STREAM_END)) {
        throw std::runtime_error(
            "Cannot decompress " + path_ + ": " +
            (message == nullptr ? "unknown error" : message));
      }
      buffer_.assign(bytes.data(), static_cast<std::size_t>(count));
      offset_ = 0;
      if (count == 0) {
        if (!line.empty() && line.back() == '\r') {
          line.pop_back();
        }
        return !line.empty();
      }
    }
  }

private:
  gzFile file_;
  std::string path_;
  std::string buffer_;
  std::size_t offset_ = 0;
};

auto number(std::string_view text) -> std::size_t {
  std::size_t value = 0;
  const auto *const end =
      std::next(text.data(), static_cast<std::ptrdiff_t>(text.size()));
  // from_chars consumes the explicit bounded range, not a C string.
  // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage)
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) {
    throw std::runtime_error("Invalid coordinate: " + std::string(text));
  }
  return value;
}

auto reverse_complement(std::string sequence) -> std::string {
  constexpr std::string_view bases = "ACGTRYSWKMBDHVNacgtryswkmbdhvn";
  constexpr std::string_view complements = "TGCAYRSWMKVHDBNtgcayrswmkvhdbn";
  for (char &base : sequence) {
    const auto index = bases.find(base);
    if (index != std::string_view::npos) {
      base = complements.at(index);
    }
  }
  std::ranges::reverse(sequence);
  return sequence;
}

auto region_interval(const std::string &name) -> Interval {
  const auto separator = name.rfind("::");
  const auto colon =
      name.find(':', separator == std::string::npos ? 0 : separator + 2);
  const auto dash = name.find('-', colon == std::string::npos ? 0 : colon + 1);
  if (separator == std::string::npos || colon == std::string::npos ||
      dash == std::string::npos || colon == separator + 2) {
    throw std::runtime_error("Invalid reference region: " + name);
  }
  std::size_t end = name.size();
  bool reverse = false;
  if (end >= 3 && name.at(end - 3) == '(' && name.at(end - 1) == ')' &&
      (name.at(end - 2) == '+' || name.at(end - 2) == '-')) {
    reverse = name.at(end - 2) == '-';
    end -= 3;
  }
  const auto start =
      number(std::string_view(name).substr(colon + 1, dash - colon - 1));
  const auto stop =
      number(std::string_view(name).substr(dash + 1, end - dash - 1));
  if (stop < start) {
    throw std::runtime_error("Invalid reference region: " + name);
  }
  return {
      .chrom = name.substr(separator + 2, colon - separator - 2),
      .start = start,
      .end = stop,
      .reverse = reverse,
  };
}

auto read_exons(const std::filesystem::path &path,
                const std::vector<std::string> &transcripts)
    -> std::map<std::string, std::vector<Interval>> {
  std::map<std::string, std::vector<Interval>> exons;
  std::ranges::for_each(transcripts, [&](const auto &name) {
    exons.emplace(name, std::vector<Interval>{});
  });
  GzipInput input(path);
  std::string line;
  while (input.getline(line)) {
    if (line.find("\texon\t") == std::string::npos) {
      continue;
    }
    const auto attribute = line.find("transcript_id \"");
    if (attribute == std::string::npos) {
      continue;
    }
    const auto start = attribute + std::string_view("transcript_id \"").size();
    const auto end = line.find('"', start);
    if (end == std::string::npos) {
      continue;
    }
    const auto wanted = exons.find(line.substr(start, end - start));
    if (wanted == exons.end()) {
      continue;
    }
    constexpr std::size_t kGtfFieldCount = 9;
    constexpr std::size_t kStrandField = 6;
    std::array<std::string_view, kGtfFieldCount> fields{};
    std::size_t offset = 0;
    for (std::size_t index = 0; index < fields.size(); ++index) {
      const auto tab = line.find('\t', offset);
      if (index < fields.size() - 1 && tab == std::string::npos) {
        throw std::runtime_error("Invalid exon in GENCODE annotation");
      }
      fields.at(index) = std::string_view(line).substr(
          offset, tab == std::string::npos ? std::string::npos : tab - offset);
      offset = tab == std::string::npos ? line.size() : tab + 1;
    }
    if (fields.at(kStrandField) != "+" && fields.at(kStrandField) != "-") {
      throw std::runtime_error("Invalid exon in GENCODE annotation");
    }
    const auto first = number(fields.at(3));
    const auto last = number(fields.at(4));
    if (first == 0 || last < first) {
      throw std::runtime_error("Invalid exon in GENCODE annotation");
    }
    wanted->second.push_back({
        .chrom = std::string(fields.at(0)),
        .start = first - 1,
        .end = last,
        .reverse = fields.at(kStrandField) == "-",
    });
  }
  for (auto &[name, entries] : exons) {
    if (entries.empty()) {
      throw std::runtime_error("Missing exons for " + name);
    }
    if (std::ranges::any_of(entries, [&entries](const auto &entry) {
          return entry.chrom != entries.front().chrom ||
                 entry.reverse != entries.front().reverse;
        })) {
      throw std::runtime_error("Inconsistent exon location for " + name);
    }
    const bool reverse = entries.front().reverse;
    std::ranges::stable_sort(
        entries, [reverse](const Interval &lhs, const Interval &rhs) {
          return reverse ? lhs.start > rhs.start : lhs.start < rhs.start;
        });
  }
  return exons;
}

template <typename Callback>
void genome_chunks(const std::filesystem::path &path, Callback callback) {
  GzipInput input(path);
  std::string line;
  std::string chrom;
  std::string buffer;
  std::size_t position = 0;
  while (input.getline(line)) {
    if (!line.empty() && line.front() == '>') {
      if (!buffer.empty()) {
        callback(chrom, position, buffer);
        buffer.clear();
      }
      const auto end = line.find_first_of(" \t\v\f\r", 1);
      chrom = line.substr(1, end == std::string::npos ? end : end - 1);
      position = 0;
    } else {
      if (chrom.empty()) {
        throw std::runtime_error("Genome sequence precedes its FASTA header");
      }
      buffer += line;
      if (buffer.size() >= kChunkSize) {
        callback(chrom, position, buffer);
        position += buffer.size();
        buffer.clear();
      }
    }
  }
  if (!buffer.empty()) {
    callback(chrom, position, buffer);
  }
}

auto extract(const std::filesystem::path &genome,
             const std::map<std::string, Interval> &intervals)
    -> std::map<std::string, std::string> {
  std::map<std::string, std::vector<std::pair<std::string, Interval>>> by_chrom;
  std::map<std::string, std::string> sequences;
  for (const auto &[name, interval] : intervals) {
    by_chrom[interval.chrom].emplace_back(name, interval);
    sequences.emplace(name, "");
  }
  genome_chunks(genome, [&](const std::string &chrom, std::size_t position,
                            const std::string &chunk) {
    const auto found = by_chrom.find(chrom);
    if (found == by_chrom.end()) {
      return;
    }
    for (const auto &[name, interval] : found->second) {
      const auto start = std::max(position, interval.start);
      const auto end = std::min(position + chunk.size(), interval.end);
      if (start < end) {
        sequences.at(name).append(chunk, start - position, end - start);
      }
    }
  });
  for (const auto &[name, interval] : intervals) {
    auto &sequence = sequences.at(name);
    if (sequence.size() != interval.end - interval.start) {
      throw std::runtime_error("Genome is missing or truncated at " + name);
    }
    if (interval.reverse) {
      sequence = reverse_complement(std::move(sequence));
    }
  }
  return sequences;
}

auto uppercase(std::string sequence) -> std::string {
  std::ranges::transform(sequence, sequence.begin(), [](unsigned char base) {
    return static_cast<char>(std::toupper(base));
  });
  return sequence;
}

auto candidates(const Config &config,
                const std::map<std::string, std::vector<Interval>> &exons,
                const std::map<std::string, std::string> &transcripts)
    -> std::map<std::string, std::size_t> {
  std::map<std::string, std::set<std::size_t>> owners;
  for (std::size_t index = 0; index < config.transcripts.size(); ++index) {
    const auto &name = config.transcripts.at(index);
    const auto sequence = uppercase(transcripts.at(name));
    const auto &entries = exons.at(name);
    std::size_t boundary = 0;
    for (std::size_t exon = 0; exon + 1 < entries.size(); ++exon) {
      boundary += entries.at(exon).end - entries.at(exon).start;
      for (std::size_t left = 1; left < kKmerLength; ++left) {
        if (boundary < left ||
            boundary - left + kKmerLength > sequence.size()) {
          continue;
        }
        auto kmer = sequence.substr(boundary - left, kKmerLength);
        if (kmer.find_first_not_of("ACGT") != std::string::npos) {
          continue;
        }
        kmer = std::min(kmer, reverse_complement(kmer));
        owners[kmer].insert(index);
      }
    }
  }
  std::map<std::string, std::size_t> result;
  for (const auto &[kmer, indices] : owners) {
    if (indices.size() == 1) {
      result.emplace(kmer, *indices.begin());
    }
  }
  return result;
}

auto prefix(std::string_view sequence) -> std::uint32_t {
  std::uint32_t value = 0;
  for (const char base : sequence.substr(0, kPrefixLength)) {
    value <<= 2U;
    switch (base) {
    case 'C':
      value |= 1U;
      break;
    case 'G':
      value |= 2U;
      break;
    case 'T':
      value |= 3U;
      break;
    default:
      break;
    }
  }
  return value;
}

auto screen(const std::filesystem::path &genome,
            const std::map<std::string, std::size_t> &candidate_map,
            unsigned int threads) -> std::set<std::string> {
  std::unordered_map<std::string, std::string> oriented;
  std::unordered_set<std::uint32_t> prefixes;
  for (const auto &[canonical, owner] : candidate_map) {
    static_cast<void>(owner);
    oriented.emplace(canonical, canonical);
    oriented.emplace(reverse_complement(canonical), canonical);
  }
  if (oriented.empty()) {
    return {};
  }
  for (const auto &[sequence, canonical] : oriented) {
    static_cast<void>(canonical);
    prefixes.insert(prefix(sequence));
  }
  const auto scan = [&](const std::string &sequence) {
    std::set<std::string> found;
    if (sequence.size() < kKmerLength) {
      return found;
    }
    auto rolling = prefix(std::string_view(sequence).substr(0, kPrefixLength));
    for (std::size_t pos = 0; pos + kKmerLength <= sequence.size(); ++pos) {
      if (prefixes.contains(rolling)) {
        const auto match = oriented.find(sequence.substr(pos, kKmerLength));
        if (match != oriented.end()) {
          found.insert(match->second);
        }
      }
      if (pos + kKmerLength < sequence.size()) {
        const char base = sequence.at(pos + kPrefixLength);
        rolling <<= 2U;
        switch (base) {
        case 'C':
          rolling |= 1U;
          break;
        case 'G':
          rolling |= 2U;
          break;
        case 'T':
          rolling |= 3U;
          break;
        default:
          break;
        }
      }
    }
    return found;
  };
  std::set<std::string> found;
  std::deque<std::future<std::set<std::string>>> pending;
  const auto collect = [&] {
    const auto partial = pending.front().get();
    found.insert(partial.begin(), partial.end());
    pending.pop_front();
  };
  std::string previous;
  std::string tail;
  genome_chunks(genome, [&](const std::string &chrom, std::size_t,
                            const std::string &chunk) {
    if (chrom != previous) {
      tail.clear();
      previous = chrom;
    }
    auto sequence = tail + uppercase(chunk);
    tail = sequence.substr(sequence.size() > kKmerLength - 1
                               ? sequence.size() - (kKmerLength - 1)
                               : 0);
    if (threads == 1) {
      const auto partial = scan(sequence);
      found.insert(partial.begin(), partial.end());
    } else {
      pending.push_back(
          std::async(std::launch::async, scan, std::move(sequence)));
      if (pending.size() >= threads) {
        collect();
      }
    }
  });
  while (!pending.empty()) {
    collect();
  }
  return found;
}
} // namespace

// The paths are distinct inputs in the existing reference-building API.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
auto build(const std::filesystem::path &genome,
           const std::filesystem::path &annotation, const Config &config,
           unsigned int threads) -> std::string {
  if (threads == 0) {
    throw std::runtime_error("--threads must be at least 1");
  }
  const auto exons = read_exons(annotation, config.transcripts);
  std::map<std::string, Interval> intervals;
  std::ranges::for_each(config.regions, [&](const auto &name) {
    intervals.emplace(name, region_interval(name));
  });
  for (const auto &[name, entries] : exons) {
    for (std::size_t index = 0; index < entries.size(); ++index) {
      intervals.emplace(name + ":" + std::to_string(index), entries.at(index));
    }
  }
  std::cerr << "Extracting reference regions from the genome...\n";
  const auto extracted = extract(genome, intervals);
  std::map<std::string, std::string> transcripts;
  for (const auto &name : config.transcripts) {
    const auto &entries = exons.at(name);
    auto &sequence = transcripts[name];
    for (std::size_t index = 0; index < entries.size(); ++index) {
      const auto exon =
          entries.front().reverse ? entries.size() - 1 - index : index;
      sequence += extracted.at(name + ":" + std::to_string(exon));
    }
  }
  const auto candidate_map = candidates(config, exons, transcripts);
  std::cerr << "Screening " << candidate_map.size()
            << " junction candidates against the genome...\n";
  const auto genomic = screen(genome, candidate_map, threads);
  std::string output;
  const auto record = [&](const std::string &name,
                          const std::string &sequence) {
    output += ">" + name + "\n" + sequence + "\n";
  };
  for (const auto &name : config.transcripts) {
    record("RNA_EXON_" + name, transcripts.at(name));
  }
  for (const auto &name : config.regions) {
    record(name, extracted.at(name));
  }
  std::size_t index = 0;
  for (const auto &[kmer, owner] : candidate_map) {
    if (!genomic.contains(kmer)) {
      auto suffix = std::to_string(index++);
      if (suffix.size() < 4) {
        suffix.insert(0, 4 - suffix.size(), '0');
      }
      record("RNA_JUNCTION_" + std::to_string(owner) + "_" + suffix, kmer);
    }
  }
  return output;
}

auto default_config() -> Config {
  return {
      .transcripts =
          {
              "ENST00000229239.10",
              "ENST00000298556.8",
              "ENST00000309268.11",
              "ENST00000318607.10",
              "ENST00000376263.8",
              "ENST00000391857.9",
              "ENST00000392514.9",
              "ENST00000439602.7",
              "ENST00000646664.1",
              "ENST00000648006.3",
              "ENST00000850956.1",
          },
      .regions =
          {
              "ATAC_PROMOTER_RPS18::chr6:33271075-33273075(+)",
              "ATAC_PROMOTER_EEF1A1::chr6:73520575-73522575(-)",
              "ATAC_PROMOTER_ACTB::chr7:5529601-5531601(-)",
              "ATAC_PROMOTER_CFL1::chr11:65823103-65825103(-)",
              "ATAC_PROMOTER_GAPDH::chr12:6533012-6535012(+)",
              "ATAC_PROMOTER_TUBA1B::chr12:49130395-49132395(-)",
              "ATAC_PROMOTER_HNRNPA1::chr12:54279193-54281193(+)",
              "ATAC_PROMOTER_RPLP0::chr12:120196375-120198375(-)",
              "ATAC_PROMOTER_HSP90AA1::chr14:102086774-102088774(-)",
              "ATAC_PROMOTER_B2M::chr15:44710253-44712253(+)",
              "ATAC_PROMOTER_RPL13A::chr19:49486510-49488510(+)",
              "DNA_INTRON_CTRL_chr1_A::chr1:28000000-28200000",
              "DNA_INTRON_CTRL_chr1_B::chr1:91000000-91200000",
              "DNA_INTRON_CTRL_chr3_A::chr3:34000000-34200000",
              "DNA_INTRON_CTRL_chr3_B::chr3:122000000-122200000",
              "DNA_INTRON_CTRL_chr5_A::chr5:18000000-18200000",
              "DNA_INTRON_CTRL_chr5_B::chr5:98000000-98200000",
              "DNA_INTRON_CTRL_chr7_A::chr7:70000000-70200000",
              "DNA_INTRON_CTRL_chr7_B::chr7:140000000-140200000",
              "DNA_INTRON_CTRL_chr12_A::chr12:32000000-32200000",
              "DNA_INTRON_CTRL_chr12_B::chr12:50000000-50200000",
              "DNA_INTRON_CTRL_chr17_A::chr17:10000000-10200000",
              "DNA_INTRON_CTRL_chr17_B::chr17:40000000-40200000",
              "DNA_INTRON_CTRL_chr19_A::chr19:30000000-30200000",
              "DNA_INTRON_CTRL_chr19_B::chr19:45000000-45200000",
              "GENOME_BACKBONE_chr1::chr1:10000000-10400000",
              "GENOME_BACKBONE_chr3::chr3:80000000-80400000",
              "GENOME_BACKBONE_chr5::chr5:60000000-60400000",
              "GENOME_BACKBONE_chr7::chr7:50000000-50400000",
              "GENOME_BACKBONE_chr12::chr12:15000000-15400000",
              "GENOME_BACKBONE_chr17::chr17:30000000-30400000",
              "GENOME_BACKBONE_chr19::chr19:42000000-42400000",
          },
  };
}
} // namespace assay_reference
