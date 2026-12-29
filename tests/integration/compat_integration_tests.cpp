#include "app/command_api.h"
#include "archive/inspection/archive_audit.h"
#include "archive/inspection/archive_preview.h"
#include "command_line.h"
#include "common/progress.h"
#include "decompression/archive_record_reconstruction.h"
#include "decompression/archive_stream_reader.h"
#include "doctest/doctest.h"
#include "filesystem_helpers.h"
#include "test_file_io.h"
#include "test_paths.h"
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using spring::ArchiveAuditStatus;
using spring::decompress;
using spring::log_level;
using spring::Logger;
using spring::preview;
using spring::ReadRecord;
using spring::report_archive_audit;
using spring::SpringReader;
using test_support::asset_path;
using test_support::check_bytes_equal;
using test_support::q;
using test_support::read_file_binary;
using test_support::read_gzip_file_binary;
using test_support::ScopedDirectoryCleanup;
using test_support::spring_exe;
using test_support::system_status;

namespace {

constexpr std::string_view kCompatDecompressRoot{"compat_decompress_tmp"};

class CoutCapture {
public:
  explicit CoutCapture(std::ostream &sink)
      : previous_(std::cout.rdbuf(sink.rdbuf())) {}
  ~CoutCapture() noexcept {
    try {
      std::cout.rdbuf(previous_);
    } catch (...) {
      previous_ = nullptr;
    }
  }
  CoutCapture(const CoutCapture &) = delete;
  auto operator=(const CoutCapture &) -> CoutCapture & = delete;
  CoutCapture(CoutCapture &&) = delete;
  auto operator=(CoutCapture &&) -> CoutCapture & = delete;

private:
  std::streambuf *previous_;
};

struct CompatFixture {
  std::string id;
  std::string kind;
  std::string archive;
  std::string expected_version;
  std::string ref_r1;
  std::string ref_r2;
  std::string ref_r3;
  std::string ref_i1;
  std::string ref_i2;
  bool refs_gzipped = false;
  std::vector<std::string> checks;
  std::string expected_assay;
};

auto normalize_newlines(std::string text) -> std::string {
  std::erase(text, '\r');
  return text;
}

auto normalize_record_id(std::string_view text) -> std::string_view {
  if (!text.empty() && (text.front() == '@' || text.front() == '>')) {
    text.remove_prefix(1);
  }
  return text;
}

auto trim(std::string value) -> std::string {
  while (!value.empty() &&
         std::isspace(static_cast<unsigned char>(value.front())) != 0) {
    value.erase(value.begin());
  }
  while (!value.empty() &&
         std::isspace(static_cast<unsigned char>(value.back())) != 0) {
    value.pop_back();
  }
  return value;
}

auto split(const std::string &value, char delim) -> std::vector<std::string> {
  std::vector<std::string> parts;
  std::string current;
  for (const char ch : value) {
    if (ch == delim) {
      parts.push_back(current);
      current.clear();
      continue;
    }
    current.push_back(ch);
  }
  parts.push_back(current);
  return parts;
}

auto has_check(const CompatFixture &fixture, const char *name) -> bool {
  return std::ranges::find(fixture.checks, name) != fixture.checks.end();
}

auto load_reference_bytes(const std::string &relative_path, const bool gzipped)
    -> const std::string & {
  static std::unordered_map<std::string, std::string> cache;
  std::string cache_key = relative_path;
  cache_key.push_back('\0');
  cache_key.push_back(gzipped ? '1' : '0');
  if (const auto found = cache.find(cache_key); found != cache.end()) {
    return found->second;
  }

  const std::string path = asset_path(relative_path);
  if (!fs::exists(path)) {
    throw std::runtime_error("Missing compatibility reference: " + path);
  }
  std::string bytes =
      gzipped ? read_gzip_file_binary(path) : read_file_binary(path);
  return cache
      .emplace(std::move(cache_key), normalize_newlines(std::move(bytes)))
      .first->second;
}

constexpr unsigned char kGzipId1 = 0x1F;
constexpr unsigned char kGzipId2 = 0x8B;

auto load_restored_bytes(const fs::path &path) -> std::string {
  if (fs::exists(path)) {
    const std::string bytes = read_file_binary(path.generic_string());
    if (bytes.size() >= 2 &&
        static_cast<unsigned char>(bytes.at(0)) == kGzipId1 &&
        static_cast<unsigned char>(bytes.at(1)) == kGzipId2) {
      // decompress(..., unzip=false) may still emit gzip when the archive
      // recorded gzipped inputs; compare the inflated payload.
      return normalize_newlines(read_gzip_file_binary(path.generic_string()));
    }
    return normalize_newlines(bytes);
  }
  const fs::path gzip_path = path.generic_string() + ".gz";
  REQUIRE_MESSAGE(fs::exists(gzip_path), "Missing restored output "
                                             << path.generic_string() << " or "
                                             << gzip_path.generic_string());
  return normalize_newlines(read_gzip_file_binary(gzip_path.generic_string()));
}

auto load_compat_manifest() -> std::vector<CompatFixture> {
  constexpr std::size_t kId = 0;
  constexpr std::size_t kKind = 1;
  constexpr std::size_t kArchive = 2;
  constexpr std::size_t kExpectedVersion = 3;
  constexpr std::size_t kRefR1 = 4;
  constexpr std::size_t kRefR2 = 5;
  constexpr std::size_t kRefR3 = 6;
  constexpr std::size_t kRefI1 = 7;
  constexpr std::size_t kRefI2 = 8;
  constexpr std::size_t kRefsGzipped = 9;
  constexpr std::size_t kChecks = 10;
  constexpr std::size_t kExpectedAssay = 11;
  constexpr std::size_t kColumnCount = kExpectedAssay + 1;
  const fs::path manifest_path = test_support::mint_asset_path("manifest.tsv");
  INFO("compat manifest=" << manifest_path.generic_string());
  REQUIRE(fs::exists(manifest_path));

  std::ifstream input(manifest_path);
  REQUIRE(input.is_open());

  std::vector<CompatFixture> fixtures;
  std::string line;
  bool saw_header = false;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.empty() || line.front() == '#') {
      continue;
    }
    if (!saw_header) {
      saw_header = true;
      if (line.starts_with("id\t")) {
        continue;
      }
    }
    const auto cols = split(line, '\t');
    REQUIRE_MESSAGE(cols.size() >= kColumnCount, "Bad manifest row: " << line);
    CompatFixture fixture;
    fixture.id = trim(cols.at(kId));
    fixture.kind = trim(cols.at(kKind));
    fixture.archive = trim(cols.at(kArchive));
    fixture.expected_version = trim(cols.at(kExpectedVersion));
    fixture.ref_r1 = trim(cols.at(kRefR1));
    fixture.ref_r2 = trim(cols.at(kRefR2));
    fixture.ref_r3 = trim(cols.at(kRefR3));
    fixture.ref_i1 = trim(cols.at(kRefI1));
    fixture.ref_i2 = trim(cols.at(kRefI2));
    fixture.refs_gzipped = trim(cols.at(kRefsGzipped)) == "1";
    for (std::string check : split(cols.at(kChecks), ',')) {
      check = trim(check);
      if (!check.empty()) {
        fixture.checks.push_back(check);
      }
    }
    fixture.expected_assay = trim(cols.at(kExpectedAssay));
    fixtures.push_back(std::move(fixture));
  }
  REQUIRE_FALSE(fixtures.empty());
  return fixtures;
}

void check_lane(const CompatFixture &fixture, const fs::path &output,
                const std::string &ref_rel, const char *lane_label) {
  if (ref_rel.empty()) {
    return;
  }
  check_bytes_equal(load_restored_bytes(output),
                    load_reference_bytes(ref_rel, fixture.refs_gzipped),
                    (fixture.id + " " + lane_label).c_str());
}

void check_decompress(const CompatFixture &fixture) {
  const std::string archive_path =
      test_support::mint_asset_path(fixture.archive);
  REQUIRE(fs::exists(archive_path));

  const fs::path work = fs::path(kCompatDecompressRoot) / fixture.id;
  fs::remove_all(work);
  fs::create_directories(work);

  const bool multi_lane = !fixture.ref_r2.empty() || !fixture.ref_r3.empty() ||
                          !fixture.ref_i1.empty() || !fixture.ref_i2.empty();

  // Quiet + discard stdout so progress bars / integrity.meta warnings stay out
  // of CTest logs. Capture only wraps decompress so assertion messages remain.
  std::ostringstream discarded;
  if (!multi_lane) {
    const fs::path output = work / "restored";
    {
      const CoutCapture capture(discarded);
      CHECK_NOTHROW(decompress({archive_path}, {output.generic_string()}, 1,
                               log_level::quiet, fixture.refs_gzipped));
    }
    check_lane(fixture, output, fixture.ref_r1, "R1");
  } else if (!fixture.ref_r3.empty() || !fixture.ref_i1.empty() ||
             !fixture.ref_i2.empty()) {
    // Grouped: single -o prefix writes role suffixes (.R1/.R2/.R3/.I1/.I2).
    const fs::path prefix = work / "restored";
    {
      const CoutCapture capture(discarded);
      CHECK_NOTHROW(decompress({archive_path}, {prefix.generic_string()}, 1,
                               log_level::quiet, fixture.refs_gzipped));
    }
    check_lane(fixture, work / "restored.R1", fixture.ref_r1, "R1");
    check_lane(fixture, work / "restored.R2", fixture.ref_r2, "R2");
    check_lane(fixture, work / "restored.R3", fixture.ref_r3, "R3");
    check_lane(fixture, work / "restored.I1", fixture.ref_i1, "I1");
    check_lane(fixture, work / "restored.I2", fixture.ref_i2, "I2");
  } else {
    const fs::path out_r1 = work / "restored.R1";
    const fs::path out_r2 = work / "restored.R2";
    {
      const CoutCapture capture(discarded);
      CHECK_NOTHROW(decompress(
          {archive_path}, {out_r1.generic_string(), out_r2.generic_string()}, 1,
          log_level::quiet, fixture.refs_gzipped));
    }
    check_lane(fixture, out_r1, fixture.ref_r1, "R1");
    check_lane(fixture, out_r2, fixture.ref_r2, "R2");
  }

  fs::remove_all(work);
}

void check_preview(const CompatFixture &fixture) {
  const std::string archive_path =
      test_support::mint_asset_path(fixture.archive);
  REQUIRE(fs::exists(archive_path));

  std::ostringstream preview_output;
  {
    const CoutCapture capture(preview_output);
    CHECK_NOTHROW(preview(archive_path));
  }

  const std::string output = preview_output.str();
  const std::string needle = "Archive Version:   " + fixture.expected_version;
  CHECK_MESSAGE(output.find(needle) != std::string::npos,
                "Preview missing '" << needle << "' for " << fixture.id
                                    << "\n--- preview ---\n"
                                    << output);
  if (fixture.kind == "legacy_spring") {
    CHECK(output.find(
              "Original Inputs:   Unavailable in legacy spring archives") !=
          std::string::npos);
  }
  CHECK(output.find("Assay Type:") == std::string::npos);
}

void check_audit(const CompatFixture &fixture) {
  const std::string archive_path =
      test_support::mint_asset_path(fixture.archive);
  REQUIRE(fs::exists(archive_path));
  // Discard the audit report from CTest logs; failures surface as a failed
  // status.
  std::ostringstream discarded;
  Logger::set_level(log_level::quiet);
  const ArchiveAuditStatus status =
      report_archive_audit(archive_path, discarded, false);
  CHECK_MESSAGE(status != ArchiveAuditStatus::failed, "Audit failed for "
                                                          << fixture.id << "\n"
                                                          << discarded.str());
}

struct FastqRecordView {
  std::string_view id;
  std::string_view sequence;
  std::string_view quality;
};

auto next_fastq_line(const std::string_view bytes, std::size_t &offset,
                     std::string_view &line) -> bool {
  if (offset >= bytes.size()) {
    return false;
  }
  const std::size_t newline = bytes.find('\n', offset);
  if (newline == std::string_view::npos) {
    line = bytes.substr(offset);
    offset = bytes.size();
  } else {
    line = bytes.substr(offset, newline - offset);
    offset = newline + 1;
  }
  return true;
}

auto next_fastq_record(const std::string_view bytes, std::size_t &offset,
                       FastqRecordView &record) -> bool {
  std::string_view plus;
  return next_fastq_line(bytes, offset, record.id) &&
         next_fastq_line(bytes, offset, record.sequence) &&
         next_fastq_line(bytes, offset, plus) &&
         next_fastq_line(bytes, offset, record.quality);
}

auto fastq_record_matches(const ReadRecord &actual,
                          const FastqRecordView &expected) -> bool {
  return normalize_record_id(actual.id) == normalize_record_id(expected.id) &&
         actual.sequence == expected.sequence &&
         actual.quality == expected.quality;
}

void check_paired_reader(SpringReader &reader, const CompatFixture &fixture) {
  const std::string &r1_reference =
      load_reference_bytes(fixture.ref_r1, fixture.refs_gzipped);
  const std::string &r2_reference =
      load_reference_bytes(fixture.ref_r2, fixture.refs_gzipped);
  std::size_t r1_offset = 0;
  std::size_t r2_offset = 0;
  ReadRecord actual_r1;
  ReadRecord actual_r2;
  FastqRecordView expected_r1;
  FastqRecordView expected_r2;
  std::size_t count = 0;
  std::string first_mismatch;
  while (reader.next(actual_r1, actual_r2)) {
    const bool have_expected =
        next_fastq_record(r1_reference, r1_offset, expected_r1) &&
        next_fastq_record(r2_reference, r2_offset, expected_r2);
    if (!have_expected) {
      if (first_mismatch.empty()) {
        first_mismatch = "reference ended before pair " + std::to_string(count);
      }
      ++count;
      continue;
    }
    const bool r1_matches = fastq_record_matches(actual_r1, expected_r1);
    const bool r2_matches = fastq_record_matches(actual_r2, expected_r2);
    if ((!r1_matches || !r2_matches) && first_mismatch.empty()) {
      first_mismatch = "reader mismatch at pair " + std::to_string(count) +
                       " (R1 match=" + (r1_matches ? "true" : "false") +
                       ", R2 match=" + (r2_matches ? "true" : "false") + ")";
    }
    ++count;
  }
  const bool references_consumed =
      r1_offset == r1_reference.size() && r2_offset == r2_reference.size();
  const bool reader_matches =
      count > 0 && references_consumed && first_mismatch.empty();
  CHECK_MESSAGE(
      reader_matches,
      "SpringReader mismatch for "
          << fixture.id << ": " << (count == 0 ? "no records" : first_mismatch)
          << (references_consumed ? "" : " reference has extra records"));
}

void check_single_reader(SpringReader &reader, const CompatFixture &fixture) {
  ReadRecord record;
  std::size_t record_count = 0;
  std::string invalid_quality_id;
  while (reader.next(record)) {
    const std::string_view normalized_id = normalize_record_id(record.id);
    if (normalized_id.empty() || record.sequence.empty()) {
      continue;
    }
    if (invalid_quality_id.empty() && !record.quality.empty() &&
        record.quality.size() != record.sequence.size()) {
      invalid_quality_id.assign(normalized_id);
    }
    ++record_count;
  }
  CHECK_MESSAGE(record_count > 0,
                "SpringReader produced no records for " << fixture.id);
  CHECK_MESSAGE(invalid_quality_id.empty(),
                "SpringReader returned a quality length mismatch for "
                    << fixture.id << " at " << invalid_quality_id);
}

void check_reader(const CompatFixture &fixture) {
  const std::string archive_path =
      test_support::mint_asset_path(fixture.archive);
  REQUIRE(fs::exists(archive_path));
  SpringReader reader(archive_path, 1);

  if (!fixture.ref_r2.empty() && fixture.ref_r3.empty() &&
      fixture.ref_i1.empty() && fixture.ref_i2.empty()) {
    check_paired_reader(reader, fixture);
    return;
  }

  check_single_reader(reader, fixture);
}

TEST_CASE("Compat manifest fixtures decompress under current SPRING2") {
  const fs::path work_root = kCompatDecompressRoot;
  fs::remove_all(work_root);
  const ScopedDirectoryCleanup cleanup(work_root);

  const auto fixtures = load_compat_manifest();
  for (const CompatFixture &fixture : fixtures) {
    INFO("fixture id=" << fixture.id << " archive=" << fixture.archive);
    REQUIRE(fs::exists(test_support::mint_asset_path(fixture.archive)));

    if (fixture.expected_version == "1.5.0" &&
        !fixture.expected_assay.empty() && fixture.expected_assay != "dna") {
      const auto archive = q(test_support::mint_asset_path(fixture.archive));
      const auto output = q((work_root / (fixture.id + ".out")).string());
      std::string command = spring_exe();
      command += " -d -i ";
      command += archive;
      command += " -o ";
      command += output;
      command += " -t 1";
      CHECK(system_status(command) != 0);
      CHECK(system_status(spring_exe() + " -p --audit -i " + archive) != 0);
      continue;
    }

    if (has_check(fixture, "decompress")) {
      check_decompress(fixture);
    }
    if (has_check(fixture, "preview")) {
      check_preview(fixture);
    }
    if (has_check(fixture, "audit")) {
      check_audit(fixture);
    }
    if (has_check(fixture, "reader")) {
      check_reader(fixture);
    }
  }
}

} // namespace
