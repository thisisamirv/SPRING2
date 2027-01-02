// Merged unit tests. Sources: archive_integrity_unit_tests.cpp,
// archive_metadata_version_unit_tests.cpp, bundle_manifest_unit_tests.cpp
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>

#ifdef __MINGW32__
// MinGW splits these Winsock declarations into separate headers.
#if __has_include(<_timeval.h>)
#include <_timeval.h>
#endif
#if __has_include(<psdk_inc/_fd_types.h>)
#include <psdk_inc/_fd_types.h>
#endif
#if __has_include(<psdk_inc/_socket_types.h>)
#include <psdk_inc/_socket_types.h>
#endif
#if __has_include(<psdk_inc/_wsadata.h>)
#include <psdk_inc/_wsadata.h>
#endif
#endif
#include <minwindef.h>
#include <ws2tcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <pthread.h> // IWYU pragma: keep
// POSIX signal types and functions are declared by this header.
// NOLINTNEXTLINE(hicpp-deprecated-headers,modernize-deprecated-headers)
#include <signal.h>
#include <sys/select.h> // IWYU pragma: keep
#include <sys/socket.h>
#include <sys/time.h> // IWYU pragma: keep
#include <unistd.h>
#endif

#include "../../src/app/command_internal.h"
#include "../../src/archive/archive_index.h"
#include "../../src/archive/archive_integrity.h"
#include "../../src/archive/bundle_manifest.h"
#include "../../src/archive/fs_utils.h"
#include "../../src/archive/inspection/assay_bisulfite.h"
#include "../../src/archive/inspection/assay_detector.h"
#include "../../src/archive/inspection/metadata_http.h"
#include "../../src/archive/inspection/sra_metadata.h"
#include "../../src/archive/sha256.h"
#include "../../src/archive/tar_utils.h"
#include "../../src/common/bounded_access.h"
#ifdef _WIN32
#include "../../src/common/core_utils.h"
#endif
#include "../../src/common/params.h"
#include "../../src/decompression/archive_record_reconstruction.h"
#include "../../src/decompression/workflow/archive_decompression_plan.h"
#include "../../tools/dev/support/recount3_http.h"
#ifdef __linux__
#include "../../vendor/httplib.h"
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <openssl/asn1.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/ssl.h>
#include <openssl/tls1.h>
#include <openssl/types.h>
#include <openssl/x509.h>
// POSIX fileno is declared by this header.
// NOLINTNEXTLINE(hicpp-deprecated-headers,modernize-deprecated-headers)
#include <stdio.h>
#endif
#include "../support/doctest/doctest.h"
#include "io_utils.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#ifdef __linux__
#include <cstdio>
#endif
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <limits>
#include <memory>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

// --- from archive_integrity_unit_tests.cpp ---

using spring::archive_integrity_status;
using spring::sha256_digest;
using spring::tar_archive_source;

TEST_CASE("Tar writer streams complete sources and rejects short reads") {
  const std::string input = "streamed payload";
  std::string bytes;
  spring::tar::Writer writer(&bytes);
  std::size_t offset = 0;
  const auto payload_offset = writer.add_file_source(
      "payload", input.size(), [&](char *dst, std::size_t requested) {
        const auto count =
            std::min({requested, std::size_t{2}, input.size() - offset});
        std::copy_n(input.begin() + static_cast<std::ptrdiff_t>(offset), count,
                    dst);
        offset += count;
        return count;
      });
  writer.finish();
  spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
  spring::tar::Entry entry;
  REQUIRE(reader.next(entry));
  CHECK(entry.path == "payload");
  CHECK(entry.payload_offset == payload_offset);
  CHECK(bytes.substr(static_cast<size_t>(payload_offset), input.size()) ==
        input);
  CHECK(reader.read_payload() == input);
  std::string incomplete;
  spring::tar::Writer short_writer(&incomplete);
  CHECK_THROWS_AS(short_writer.add_file_source(
                      "payload", 1, [](char *, std::size_t) { return 0U; }),
                  std::runtime_error);
}

TEST_CASE("Tar payload offsets account for padding, pax and nested streams") {
  const std::string long_name(120, 'x');
  std::string nested;
  spring::tar::Writer nested_writer(&nested);
  const auto empty_offset = nested_writer.add_file_bytes("empty", "");
  const auto first_offset = nested_writer.add_file_bytes("first", "abc");
  const auto long_offset = nested_writer.add_file_bytes(long_name, "payload");
  nested_writer.finish();
  CHECK(nested.substr(static_cast<size_t>(first_offset), 3) == "abc");
  CHECK(nested.substr(static_cast<size_t>(long_offset), 7) == "payload");

  std::string outer;
  spring::tar::Writer outer_writer(&outer);
  const auto nested_offset = outer_writer.add_file_bytes("nested.sp", nested);
  outer_writer.finish();
  spring::tar::Reader outer_reader{spring::tar::FromMemory{outer}};
  spring::tar::Entry outer_entry;
  REQUIRE(outer_reader.next(outer_entry));
  CHECK(outer_entry.payload_offset == nested_offset);
  spring::tar::Reader nested_reader{[&](char *dst, std::size_t count) {
    return outer_reader.read_payload_chunk(dst, count);
  }};
  spring::tar::Entry entry;
  REQUIRE(nested_reader.next(entry));
  CHECK(entry.payload_offset == empty_offset);
  CHECK(nested_reader.read_payload().empty());
  REQUIRE(nested_reader.next(entry));
  CHECK(entry.payload_offset == first_offset);
  nested_reader.skip_payload();
  REQUIRE(nested_reader.next(entry));
  CHECK(entry.path == long_name);
  CHECK(entry.payload_offset == long_offset);
  CHECK(nested_reader.read_payload() == "payload");
}

TEST_CASE("Nested tar readers skip within the enclosing member") {
  std::string inner;
  spring::tar::Writer inner_writer(&inner);
  const std::string large_payload(200001, 'x');
  inner_writer.add_file_bytes("large", large_payload);
  const auto wanted_offset = inner_writer.add_file_bytes("wanted", "result");
  inner_writer.finish();
  std::string outer_bytes;
  spring::tar::Writer outer_writer(&outer_bytes);
  outer_writer.add_file_bytes("inner", inner);
  outer_writer.add_file_bytes("after", "outside");
  outer_writer.finish();

  spring::tar::Reader outer{spring::tar::FromMemory{outer_bytes}};
  spring::tar::Entry entry;
  REQUIRE(outer.next(entry));
  uint64_t skipped = 0;
  spring::tar::Reader nested(
      [&](char *dst, size_t count) {
        return outer.read_payload_chunk(dst, count);
      },
      [&](uint64_t count) {
        skipped += count;
        outer.skip_payload_chunk(count);
      });
  REQUIRE(nested.next(entry));
  nested.skip_payload();
  CHECK(skipped == large_payload.size());
  REQUIRE(nested.next(entry));
  CHECK(entry.payload_offset == wanted_offset);
  CHECK(nested.read_payload() == "result");
  outer.skip_payload();
  REQUIRE(outer.next(entry));
  CHECK(entry.path == "after");
  CHECK(outer.read_payload() == "outside");

  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    ("spring2-nested-skip-" + std::to_string(tick));
  {
    std::ofstream output(path, std::ios::binary);
    REQUIRE(output.is_open());
    output.write(outer_bytes.data(),
                 static_cast<std::streamsize>(outer_bytes.size()));
    REQUIRE(output.good());
  }
  const auto selected = spring::read_files_from_nested_tars(
      path.string(), {"after"}, {{"inner", {"wanted"}}});
  CHECK(selected.at("inner/wanted") == "result");
  CHECK(selected.at("after") == "outside");
  std::filesystem::remove(path);

  std::string truncated_outer;
  spring::tar::Writer truncated_writer(&truncated_outer);
  constexpr std::size_t kTruncatedInnerSize = 515;
  truncated_writer.add_file_bytes("inner",
                                  inner.substr(0, kTruncatedInnerSize));
  truncated_writer.add_file_bytes("after", "outside");
  truncated_writer.finish();
  spring::tar::Reader truncated{spring::tar::FromMemory{truncated_outer}};
  REQUIRE(truncated.next(entry));
  spring::tar::Reader truncated_nested(
      [&](char *dst, size_t count) {
        return truncated.read_payload_chunk(dst, count);
      },
      [&](uint64_t count) { truncated.skip_payload_chunk(count); });
  REQUIRE(truncated_nested.next(entry));
  CHECK_THROWS_AS(truncated_nested.skip_payload(), std::runtime_error);
}

TEST_CASE(
    "Tar skips payloads without losing position or accepting truncation") {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    ("spring2-tar-skip-" + std::to_string(tick));
  std::string bytes;
  spring::tar::Writer writer(&bytes);
  const std::string payload(200001, 'x');
  writer.add_file_bytes("first", payload);
  const auto second_offset = writer.add_file_bytes("second", "next");
  writer.finish();

  const auto write_file = [&](std::string_view contents) {
    std::ofstream output(path, std::ios::binary);
    REQUIRE(output.is_open());
    output.write(contents.data(),
                 static_cast<std::streamsize>(contents.size()));
    REQUIRE(output.good());
  };
  const auto check_reader = [&](spring::tar::Reader &reader) {
    spring::tar::Entry entry;
    REQUIRE(reader.next(entry));
    std::array<char, 3> prefix{};
    CHECK(reader.read_payload_chunk(prefix.data(), prefix.size()) ==
          prefix.size());
    reader.skip_payload();
    REQUIRE(reader.next(entry));
    CHECK(entry.path == "second");
    CHECK(entry.payload_offset == second_offset);
    CHECK(reader.read_payload() == "next");
    CHECK_FALSE(reader.next(entry));
  };
  SUBCASE("File-backed and memory readers preserve offsets") {
    write_file(bytes);
    {
      spring::tar::Reader reader{spring::tar::FromFile{path.string()}};
      check_reader(reader);
    }
    spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
    check_reader(reader);
  }
  SUBCASE("Truncated payload and padding are rejected") {
    for (const auto size : {std::size_t{513}, 512 + payload.size()}) {
      const auto truncated = bytes.substr(0, size);
      write_file(truncated);
      {
        spring::tar::Reader reader{spring::tar::FromFile{path.string()}};
        spring::tar::Entry entry;
        REQUIRE(reader.next(entry));
        CHECK_THROWS_AS(reader.skip_payload(), std::runtime_error);
      }
      spring::tar::Reader reader{spring::tar::FromMemory{truncated}};
      spring::tar::Entry entry;
      REQUIRE(reader.next(entry));
      CHECK_THROWS_AS(reader.skip_payload(), std::runtime_error);
    }
  }
  std::filesystem::remove(path);
}

TEST_CASE("Indexed archives record and validate tar member positions") {
  constexpr uint64_t kTarBlockSize = 512;
  std::vector<tar_archive_source> sources{
      {
          .archive_path = "cp.bin",
          .disk_path = {},
          .contents = "params",
          .from_memory = true,
      },
      {
          .archive_path = "read_1.0.bsc",
          .disk_path = {},
          .contents = "data",
          .from_memory = true,
      },
  };
  spring::append_integrity_manifest_to_sources(sources);
  const auto archive =
      spring::create_tar_archive_from_sources_bytes(sources, true);
  const auto members = spring::read_all_files_from_tar_bytes(archive);
  REQUIRE(members.contains(std::string(spring::kArchiveIndexName)));
  const auto &index = members.at(std::string(spring::kArchiveIndexName));
  const auto entries = spring::parse_archive_index(index);
  REQUIRE(entries.size() == 2);
  CHECK(archive.substr(static_cast<size_t>(entries.at(0).payload_offset),
                       static_cast<size_t>(entries.at(0).size)) == "params");
  CHECK(archive.substr(static_cast<size_t>(entries.at(1).payload_offset),
                       static_cast<size_t>(entries.at(1).size)) == "data");
  CHECK(spring::verify_archive_integrity(members).status ==
        archive_integrity_status::verified);

  auto corrupt_archive = archive;
  const auto index_offset = corrupt_archive.find(index);
  REQUIRE(index_offset != std::string::npos);
  const auto number_offset = corrupt_archive.find("\t512\t", index_offset);
  REQUIRE(number_offset != std::string::npos);
  corrupt_archive.at(number_offset + 3) = '3';
  CHECK_THROWS_AS(spring::read_all_files_from_tar_bytes(corrupt_archive),
                  std::runtime_error);

  auto incorrect = entries;
  incorrect.at(0).payload_offset += kTarBlockSize;
  CHECK_THROWS_AS(spring::validate_archive_index(index, incorrect),
                  std::runtime_error);
  CHECK_THROWS_AS(
      spring::parse_archive_index(index.substr(0, index.size() - 1)),
      std::runtime_error);
  CHECK_THROWS_AS(spring::parse_archive_index(
                      "version=SPRING2_RANGE_INDEX_V1\ncp.bin\t-1\t0\n"),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::parse_archive_index(
                      "version=SPRING2_RANGE_INDEX_V1\ncp.bin\t0512\t0\n"),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::parse_archive_index(
                      "version=SPRING2_RANGE_INDEX_V1\ncp.bin\t512\t1024\n"
                      "read_1.0\t1024\t1\n"),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::parse_archive_index(
                      "version=SPRING2_RANGE_INDEX_V1\ncp.bin\t512\t0\n"
                      "cp.bin\t1024\t0\n"),
                  std::runtime_error);
}

TEST_CASE("Indexed selection checks only retained payloads") {
  constexpr std::size_t kPayloadSize = 200001;
  constexpr std::size_t kRootPrefixLength = 5;
  std::vector<tar_archive_source> sources{
      {
          .archive_path = "cp.bin",
          .disk_path = {},
          .contents = "params",
          .from_memory = true,
      },
      {
          .archive_path = "read_1.0.bsc",
          .disk_path = {},
          .contents = std::string(kPayloadSize, 'x'),
          .from_memory = true,
      },
  };
  spring::append_integrity_manifest_to_sources(sources);
  const auto original =
      spring::create_tar_archive_from_sources_bytes(sources, true);
  auto bytes = original;
  const auto files = spring::read_all_files_from_tar_bytes(original);
  const auto &index = files.at(std::string(spring::kArchiveIndexName));
  const auto entries = spring::parse_archive_index(index);
  const auto select_metadata = [](std::string_view name) {
    return name == "cp.bin";
  };
  SUBCASE("Skips unselected payloads and verifies selected members") {
    std::size_t offset = 0;
    uint64_t skipped = 0;
    spring::tar::Reader reader(
        [&](char *dst, std::size_t count) {
          const auto size = std::min(count, bytes.size() - offset);
          std::copy_n(
              std::next(bytes.begin(), static_cast<std::ptrdiff_t>(offset)),
              size, dst);
          offset += size;
          return size;
        },
        [&](uint64_t count) {
          REQUIRE(count <= bytes.size() - offset);
          offset += static_cast<std::size_t>(count);
          skipped += count;
        });
    const auto selected =
        spring::read_indexed_archive_selection(reader, select_metadata);
    CHECK(selected.members.size() == 1);
    CHECK(selected.members.at("cp.bin") == "params");
    CHECK(selected.selected_integrity_verified);
    CHECK(skipped == sources.at(1).contents.size());
  }
  SUBCASE("An unselected corrupt payload is not reported as verified") {
    bytes.at(static_cast<size_t>(entries.at(1).payload_offset)) = 'z';
    spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
    const auto selected =
        spring::read_indexed_archive_selection(reader, select_metadata);
    CHECK(selected.selected_integrity_verified);
    CHECK(selected.members.at("cp.bin") == "params");
    CHECK(spring::verify_archive_integrity(
              spring::read_all_files_from_tar_bytes(bytes))
              .status == archive_integrity_status::mismatch);
  }
  SUBCASE("A selected corrupt payload fails integrity") {
    bytes.at(static_cast<size_t>(entries.at(0).payload_offset)) = 'z';
    spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
    CHECK_THROWS_AS(
        spring::read_indexed_archive_selection(reader, select_metadata),
        std::runtime_error);
  }
  SUBCASE("An inconsistent index is rejected") {
    const auto position = bytes.find("\t512\t", bytes.find(index));
    REQUIRE(position != std::string::npos);
    bytes.at(position + 3) = '3';
    spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
    CHECK_THROWS_AS(
        spring::read_indexed_archive_selection(reader, select_metadata),
        std::runtime_error);
  }
  SUBCASE("A corrupt manifest root is rejected") {
    const auto position = bytes.find("root=");
    REQUIRE(position != std::string::npos);
    auto &digit = bytes.at(position + kRootPrefixLength);
    digit = digit == '0' ? '1' : '0';
    spring::tar::Reader reader{spring::tar::FromMemory{bytes}};
    CHECK_THROWS_AS(
        spring::read_indexed_archive_selection(reader, select_metadata),
        std::runtime_error);
  }
  SUBCASE("An incorrect index digest is rejected") {
    auto manifest = spring::parse_integrity_manifest(
        files.at(spring::kIntegrityManifestName));
    const auto index_digest =
        std::ranges::find(manifest.members, spring::kArchiveIndexName,
                          &spring::archive_member_digest::path);
    REQUIRE(index_digest != manifest.members.end());
    index_digest->digest.at(0) ^= 1U;
    manifest.root = spring::compute_integrity_root(manifest.members);
    std::string mismatched;
    spring::tar::Writer writer(&mismatched);
    writer.add_file_bytes("cp.bin", sources.at(0).contents);
    writer.add_file_bytes("read_1.0.bsc", sources.at(1).contents);
    writer.add_file_bytes(spring::kArchiveIndexName, index);
    writer.add_file_bytes(spring::kIntegrityManifestName,
                          spring::serialize_integrity_manifest(manifest));
    writer.finish();
    spring::tar::Reader reader{spring::tar::FromMemory{mismatched}};
    CHECK_THROWS_AS(
        spring::read_indexed_archive_selection(reader, select_metadata),
        std::runtime_error);
  }
  SUBCASE("Nested selections use offsets relative to the inner tar") {
    std::string outer_bytes;
    spring::tar::Writer writer(&outer_bytes);
    writer.add_file_bytes("nested.sp", bytes);
    writer.add_file_bytes("after", "outside");
    writer.finish();
    spring::tar::Reader outer{spring::tar::FromMemory{outer_bytes}};
    spring::tar::Entry entry;
    REQUIRE(outer.next(entry));
    spring::tar::Reader nested(
        [&](char *dst, size_t count) {
          return outer.read_payload_chunk(dst, count);
        },
        [&](uint64_t count) { outer.skip_payload_chunk(count); });
    const auto selected =
        spring::read_indexed_archive_selection(nested, select_metadata);
    CHECK(selected.members.at("cp.bin") == "params");
    CHECK(selected.selected_integrity_verified);
    outer.skip_payload();
    REQUIRE(outer.next(entry));
    CHECK(entry.path == "after");
    CHECK(outer.read_payload() == "outside");
  }
  SUBCASE("A missing manifest is reported as unverified") {
    std::string unverified;
    spring::tar::Writer writer(&unverified);
    writer.add_file_bytes("cp.bin", sources.at(0).contents);
    writer.add_file_bytes("read_1.0.bsc", sources.at(1).contents);
    writer.add_file_bytes(spring::kArchiveIndexName, index);
    writer.finish();
    spring::tar::Reader reader{spring::tar::FromMemory{unverified}};
    const auto selected =
        spring::read_indexed_archive_selection(reader, select_metadata);
    CHECK(selected.members.at("cp.bin") == "params");
    CHECK_FALSE(selected.selected_integrity_verified);
  }
  SUBCASE("An unindexed archive is rejected") {
    std::string unindexed;
    spring::tar::Writer writer(&unindexed);
    writer.add_file_bytes("cp.bin", "params");
    writer.finish();
    spring::tar::Reader reader{spring::tar::FromMemory{unindexed}};
    CHECK_THROWS_AS(
        spring::read_indexed_archive_selection(reader, select_metadata),
        std::runtime_error);
  }
}

TEST_CASE("Bisulfite pair detection ignores adapter read-through") {
  const std::string c_depleted = std::string(20, 'T') + std::string(20, 'G');
  const std::string g_depleted = std::string(20, 'C') + std::string(20, 'A');
  constexpr std::string_view kAdapter = "aGaTcGgAaGaGc";
  spring::AssayDetectionStats stats;

  SUBCASE("No adapter preserves both orientations") {
    spring::note_bisulfite_pair(stats, c_depleted, g_depleted);
    spring::note_bisulfite_pair(stats, g_depleted, c_depleted);
    CHECK(stats.bisulfite_cg_pairs == 1);
    CHECK(stats.bisulfite_gc_pairs == 1);
  }
  SUBCASE("Mixed-case adapter trims the first matching suffix") {
    const std::string first = c_depleted + std::string(kAdapter) +
                              std::string(60, 'C') + std::string(kAdapter);
    const std::string second =
        g_depleted + std::string(kAdapter) + std::string(60, 'G');
    const std::string padded = "xx" + first + "yy";
    spring::note_bisulfite_pair(
        stats, std::string_view(padded).substr(2, first.size()), second);
    CHECK(stats.bisulfite_cg_pairs == 1);
  }
  SUBCASE("Adapter at the end is excluded") {
    spring::note_bisulfite_pair(stats, c_depleted + std::string(kAdapter),
                                g_depleted + std::string(kAdapter));
    CHECK(stats.bisulfite_cg_pairs == 1);
  }
  SUBCASE("Adapter at the beginning leaves no composition") {
    spring::note_bisulfite_pair(stats, std::string(kAdapter) + c_depleted,
                                g_depleted);
    CHECK(stats.bisulfite_cg_pairs == 0);
  }
  SUBCASE("Partial adapter does not truncate the read") {
    const std::string first =
        c_depleted + "AGATCGGAAGAGT" + std::string(60, 'C');
    spring::note_bisulfite_pair(stats, first, g_depleted);
    CHECK(stats.bisulfite_cg_pairs == 0);
  }
}

#ifdef __linux__
namespace {
auto file_status_flags(int descriptor) -> int {
  // F_GETFL takes no variadic argument.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-vararg)
  return fcntl(descriptor, F_GETFL);
}

auto set_file_status_flags(int descriptor, int flags) -> int {
  // F_SETFL requires an int variadic argument.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-vararg)
  return fcntl(descriptor, F_SETFL, flags);
}

auto add_file_status_flag(int flags, int flag) -> int {
  return static_cast<int>(static_cast<unsigned int>(flags) |
                          static_cast<unsigned int>(flag));
}
} // namespace

TEST_CASE("HTTP interface address contains only the formatted address") {
  ifaddrs *interfaces = nullptr;
  REQUIRE(getifaddrs(&interfaces) == 0);
  const std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> guard(interfaces,
                                                               freeifaddrs);
  for (const auto *interface = interfaces; interface != nullptr;
       interface = interface->ifa_next) {
    if (interface->ifa_addr == nullptr ||
        interface->ifa_addr->sa_family != AF_INET) {
      continue;
    }
    sockaddr_in address{};
    std::memcpy(&address, interface->ifa_addr, sizeof(address));
    std::array<char, INET_ADDRSTRLEN> formatted{};
    REQUIRE(inet_ntop(AF_INET, &address.sin_addr, formatted.data(),
                      formatted.size()) != nullptr);
    CHECK(httplib::detail::if2ip(AF_INET, interface->ifa_name) ==
          formatted.data());
    return;
  }
  MESSAGE("No IPv4 interface is available for this test");
}

TEST_CASE("HTTP URL encoders preserve allowed characters and escape bytes") {
  const std::string input = "a !+$&'(),;=:@/?\x01\x80\xFF";
  CHECK(httplib::encode_query_component(input) ==
        "a+!%2B$%26'(),;%3D:@/?%01%80%FF");
  CHECK(httplib::encode_query_component(input, false) ==
        "a%20!+$%26'(),;%3D:@/?%01%80%FF");
  CHECK(httplib::detail::encode_path("a \x01\x80\xFF") == "a%20%01%80%FF");
  CHECK(httplib::detail::fields::is_token("Content-Type"));
  CHECK_FALSE(httplib::detail::fields::is_token(""));
  CHECK_FALSE(httplib::detail::fields::is_token("bad header"));
}

TEST_CASE("HTTP URL parser separates authority and request target") {
  httplib::detail::UrlComponents components;
  REQUIRE(httplib::detail::parse_url(
      "https://example.org:8443/path?key=value#fragment", components));
  CHECK(components.scheme == "https");
  CHECK(components.host == "example.org");
  CHECK(components.port == "8443");
  CHECK(components.path == "/path");
  CHECK(components.query == "?key=value");

  REQUIRE(httplib::detail::parse_url("//example.org/path", components));
  CHECK(components.scheme.empty());
  CHECK(components.host == "example.org");
  CHECK(components.path == "/path");

  CHECK_FALSE(
      httplib::detail::parse_url("https://user@example.org", components));
  CHECK_FALSE(httplib::detail::parse_url("https://[::1", components));
}

TEST_CASE("HTTP numeric parse results default to failure") {
  const httplib::detail::from_chars_result<double> result;
  CHECK(result.parsed_chars == 0);
  CHECK(result.ec == std::errc::invalid_argument);
}

TEST_CASE("HTTP encoding selection rejects unsupported compression") {
  httplib::Request request;
  request.set_header("Accept-Encoding", "gzip, br;q=0.8");
  CHECK(httplib::detail::encoding_type(request, "text/plain") ==
        httplib::detail::EncodingType::None);
}

TEST_CASE("HTTP TLS loads encrypted client keys without retaining passwords") {
  const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> key_ctx(
      EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr), EVP_PKEY_CTX_free);
  REQUIRE(key_ctx);
  REQUIRE(EVP_PKEY_keygen_init(key_ctx.get()) == 1);
  REQUIRE(EVP_PKEY_CTX_set_rsa_keygen_bits(key_ctx.get(), 2048) == 1);
  EVP_PKEY *raw_key = nullptr;
  REQUIRE(EVP_PKEY_keygen(key_ctx.get(), &raw_key) == 1);
  const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(raw_key,
                                                                EVP_PKEY_free);

  const std::unique_ptr<X509, decltype(&X509_free)> cert(X509_new(), X509_free);
  REQUIRE(cert);
  REQUIRE(X509_set_version(cert.get(), 2) == 1);
  REQUIRE(ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), 1) == 1);
  REQUIRE(X509_gmtime_adj(X509_getm_notBefore(cert.get()), 0));
  REQUIRE(X509_gmtime_adj(X509_getm_notAfter(cert.get()), 3600));
  REQUIRE(X509_set_pubkey(cert.get(), key.get()) == 1);
  auto *subject = X509_get_subject_name(cert.get());
  const std::array<unsigned char, 4> name{'t', 'e', 's', 't'};
  REQUIRE(X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC, name.data(),
                                     static_cast<int>(name.size()), -1,
                                     0) == 1);
  REQUIRE(X509_set_issuer_name(cert.get(), subject) == 1);
  REQUIRE(X509_sign(cert.get(), key.get(), EVP_sha256()) > 0);

  using file_closer = int (*)(std::FILE *);
  const std::unique_ptr<std::FILE, file_closer> cert_file(std::tmpfile(),
                                                          &std::fclose);
  const std::unique_ptr<std::FILE, file_closer> key_file(std::tmpfile(),
                                                         &std::fclose);
  REQUIRE(cert_file);
  REQUIRE(key_file);
  std::string password = "test-password";
  REQUIRE(PEM_write_X509(cert_file.get(), cert.get()) == 1);
  REQUIRE(PEM_write_PKCS8PrivateKey(
              key_file.get(), key.get(), EVP_aes_256_cbc(), password.data(),
              static_cast<int>(password.size()), nullptr, nullptr) == 1);
  REQUIRE(std::fflush(cert_file.get()) == 0);
  REQUIRE(std::fflush(key_file.get()) == 0);

  const auto cert_path =
      "/proc/self/fd/" +
      std::to_string(fileno(cert_file.get())); // NOLINT(misc-include-cleaner)
  const auto key_path =
      "/proc/self/fd/" + std::to_string(fileno(key_file.get()));
  const std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> ctx(
      SSL_CTX_new(TLS_client_method()), SSL_CTX_free);
  REQUIRE(ctx);
  std::array previous_userdata{'p', 'r', 'e', 'v', 'i', 'o', 'u', 's', '\0'};
  SSL_CTX_set_default_passwd_cb_userdata(ctx.get(), previous_userdata.data());
  CHECK(httplib::tls::set_client_cert_file(ctx.get(),
                                           {.cert = cert_path.c_str(),
                                            .key = key_path.c_str(),
                                            .password = password.c_str()}));
  CHECK(SSL_CTX_get_default_passwd_cb_userdata(ctx.get()) ==
        previous_userdata.data());
  CHECK_FALSE(
      httplib::tls::set_client_cert_file(ctx.get(), {.cert = cert_path.c_str(),
                                                     .key = key_path.c_str(),
                                                     .password = "incorrect"}));
  CHECK(SSL_CTX_get_default_passwd_cb_userdata(ctx.get()) ==
        previous_userdata.data());

  const auto read_file = [](std::FILE *file) {
    if (std::fseek(file, 0, SEEK_SET) != 0) {
      throw std::runtime_error("Cannot seek temporary PEM file");
    }
    std::string contents;
    constexpr std::size_t kBufferBytes = 4096;
    std::array<char, kBufferBytes> buffer{};
    while (true) {
      const auto count = std::fread(buffer.data(), 1, buffer.size(), file);
      if (std::ferror(file) != 0) {
        throw std::runtime_error("Cannot read temporary PEM file");
      }
      contents.append(buffer.data(), count);
      if (std::feof(file) != 0 || count < buffer.size()) {
        break;
      }
    }
    return contents;
  };
  const auto cert_pem = read_file(cert_file.get());
  const auto key_pem = read_file(key_file.get());
  CHECK(httplib::tls::set_client_cert_pem(ctx.get(),
                                          {.cert = cert_pem.c_str(),
                                           .key = key_pem.c_str(),
                                           .password = password.c_str()}));
  CHECK_FALSE(
      httplib::tls::set_client_cert_pem(ctx.get(), {.cert = cert_pem.c_str(),
                                                    .key = key_pem.c_str(),
                                                    .password = "incorrect"}));
  ERR_clear_error();

  const std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> server_ctx(
      SSL_CTX_new(TLS_server_method()), SSL_CTX_free);
  REQUIRE(server_ctx);
  REQUIRE(SSL_CTX_use_certificate(server_ctx.get(), cert.get()) == 1);
  REQUIRE(SSL_CTX_use_PrivateKey(server_ctx.get(), key.get()) == 1);
  std::array<int, 2> sockets{};
  REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets.data()) == 0);
  auto close_sockets = httplib::detail::scope_exit([&] {
    close(sockets[0]);
    close(sockets[1]);
  });
  // NOLINTNEXTLINE(misc-include-cleaner)
  const timeval timeout{.tv_sec = 5, .tv_usec = 0};
  // NOLINTNEXTLINE(misc-include-cleaner)
  REQUIRE(setsockopt(sockets[1], SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout)) == 0);
  // NOLINTNEXTLINE(misc-include-cleaner)
  REQUIRE(setsockopt(sockets[1], SOL_SOCKET, SO_SNDTIMEO, &timeout,
                     sizeof(timeout)) == 0);
  const std::unique_ptr<SSL, decltype(&SSL_free)> server(
      SSL_new(server_ctx.get()), SSL_free);
  const std::unique_ptr<SSL, decltype(&SSL_free)> client(
      static_cast<SSL *>(httplib::tls::create_session(ctx.get(), sockets[0])),
      SSL_free);
  REQUIRE(server);
  REQUIRE(client);
  REQUIRE(SSL_set_fd(server.get(), sockets[1]) == 1);
  const int initial_flags = file_status_flags(sockets[0]);
  REQUIRE(initial_flags >= 0);
  std::atomic<int> server_result{0};
  std::jthread server_thread([&] {
    sigset_t blocked{}; // NOLINT(misc-include-cleaner)
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGPIPE);
    if (pthread_sigmask(SIG_BLOCK, &blocked, nullptr) == 0) {
      server_result = SSL_accept(server.get());
    }
  });
  httplib::tls::TlsError handshake_error;
  const bool connected = httplib::tls::connect_nonblocking(
      client.get(), sockets[0], {.seconds = 5, .microseconds = 0},
      &handshake_error);
  if (!connected) {
    shutdown(sockets[0], SHUT_RDWR);
  }
  server_thread.join();
  CHECK(connected);
  CHECK(server_result == 1);
  CHECK(file_status_flags(sockets[0]) == initial_flags);
}

TEST_CASE("HTTP TLS retains the SNI hostname") {
  const std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> ctx(
      SSL_CTX_new(TLS_client_method()), SSL_CTX_free);
  REQUIRE(ctx);
  const std::unique_ptr<SSL, decltype(&SSL_free)> session(SSL_new(ctx.get()),
                                                          SSL_free);
  REQUIRE(session);
  REQUIRE(httplib::tls::set_sni(session.get(), "example.org", true));
  REQUIRE(SSL_get_servername(session.get(), TLSEXT_NAMETYPE_host_name));
  CHECK(std::string(SSL_get_servername(
            session.get(), TLSEXT_NAMETYPE_host_name)) == "example.org");
}

TEST_CASE("HTTP socket mode changes preserve flags and restore on TLS errors") {
  std::array<int, 2> sockets{};
  REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets.data()) == 0);
  auto close_sockets = httplib::detail::scope_exit([&] {
    close(sockets[0]);
    close(sockets[1]);
  });
  const auto original_flags = file_status_flags(sockets[0]);
  REQUIRE(original_flags >= 0);
  REQUIRE(set_file_status_flags(
              sockets[0], add_file_status_flag(original_flags, O_APPEND)) == 0);
  const auto base_flags = file_status_flags(sockets[0]);
  REQUIRE(base_flags >= 0);
  REQUIRE(httplib::detail::set_nonblocking(sockets[0], true));
  CHECK(file_status_flags(sockets[0]) ==
        add_file_status_flag(base_flags, O_NONBLOCK));
  REQUIRE(httplib::detail::set_nonblocking(sockets[0], false));
  CHECK(file_status_flags(sockets[0]) == base_flags);
  CHECK_FALSE(httplib::detail::set_nonblocking(-1, true));

  const std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> ctx(
      SSL_CTX_new(TLS_client_method()), SSL_CTX_free);
  REQUIRE(ctx);
  const std::unique_ptr<SSL, decltype(&SSL_free)> session(
      static_cast<SSL *>(httplib::tls::create_session(ctx.get(), sockets[0])),
      SSL_free);
  REQUIRE(session);
  httplib::tls::TlsError error;
  CHECK_FALSE(httplib::tls::connect_nonblocking(
      session.get(), -1, {.seconds = 1, .microseconds = 0}, &error));
  CHECK(error.code == httplib::tls::ErrorCode::SyscallError);
  CHECK(httplib::tls::is_peer_closed(session.get(), -1, error));
  CHECK(error.code == httplib::tls::ErrorCode::SyscallError);
  const httplib::detail::SocketTimeout timeout{.seconds = 1, .microseconds = 0};
  const httplib::detail::SSLSocketStream broken_stream(-1, session.get(),
                                                       timeout, timeout);
  CHECK_FALSE(broken_stream.is_peer_alive());
  CHECK(broken_stream.tls_error().code ==
        httplib::tls::ErrorCode::SyscallError);
  const auto interrupt = []() -> bool {
    throw std::runtime_error("interrupted");
  };
  CHECK_THROWS_AS(httplib::tls::connect_nonblocking(
                      session.get(), sockets[0],
                      {.seconds = 1, .microseconds = 0}, &error, interrupt),
                  std::runtime_error);
  CHECK(file_status_flags(sockets[0]) == base_flags);
}
#endif

TEST_CASE("unsupported outer compression signature is rejected") {
  const std::string compressed("\x28\xb5\x2f\xfd", 4);
  CHECK_THROWS_WITH_AS(
      spring::read_all_files_from_tar_bytes(compressed),
      "Compressed tar archives are not supported; expected plain ustar.",
      std::runtime_error);
}

TEST_CASE("SHA-256 matches NIST empty and abc digests") {
  CHECK(spring::sha256_to_hex(spring::sha256_bytes("")) ==
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(spring::sha256_to_hex(spring::sha256_bytes("abc")) ==
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE("SHA-256 accelerated and portable paths agree on split input") {
  constexpr size_t kPayloadBytes = 4099;
  constexpr uint32_t kXorshiftSeed = 2463534242U;
  constexpr unsigned int kXorshiftFirst = 13;
  constexpr unsigned int kXorshiftSecond = 17;
  constexpr unsigned int kXorshiftThird = 5;
  std::string payload(kPayloadBytes, '\0');
  uint32_t state = kXorshiftSeed;
  for (char &value : payload) {
    state ^= state << kXorshiftFirst;
    state ^= state >> kXorshiftSecond;
    state ^= state << kXorshiftThird;
    value = static_cast<char>(state);
  }
  // Lengths around the 55/56/64-byte padding and block boundaries.
  const std::vector<size_t> lengths = {
      0, 1, 55, 56, 63, 64, 65, 127, 128, 1000, payload.size(),
  };
  const std::vector<size_t> splits = {1, 7, 64, 100};
  for (const size_t length : lengths) {
    const std::string_view data(payload.data(), length);
    spring::Sha256 portable(false);
    portable.update(data);
    const sha256_digest expected = portable.final();
    CHECK(spring::sha256_bytes(data) == expected);
    for (const size_t split : splits) {
      spring::Sha256 chunked;
      for (size_t offset = 0; offset < length; offset += split) {
        chunked.update(data.substr(offset, split));
      }
      CHECK(chunked.final() == expected);
    }
  }
}

TEST_CASE("SHA-256 hex round-trip") {
  const sha256_digest digest = spring::sha256_bytes("spring2");
  const std::string hex = spring::sha256_to_hex(digest);
  sha256_digest parsed{};
  REQUIRE(spring::sha256_from_hex(hex, parsed));
  CHECK(parsed == digest);
  CHECK_FALSE(spring::sha256_from_hex("zz", parsed));
  CHECK_FALSE(spring::sha256_from_hex(hex.substr(0, 63), parsed));
}

TEST_CASE("integrity.meta sorts members and hashes the root") {
  const std::unordered_map<std::string, std::string> members = {
      {"z.bin", "zzz"},
      {"a.bin", "aaa"},
      {"m.bin", "mmm"},
  };
  const spring::archive_integrity_manifest built =
      spring::build_integrity_manifest_from_memory(members);
  REQUIRE(built.members.size() == 3);
  CHECK(built.members.at(0).path == "a.bin");
  CHECK(built.members.at(1).path == "m.bin");
  CHECK(built.members.at(2).path == "z.bin");
  CHECK(built.root == spring::compute_integrity_root(built.members));
}

TEST_CASE("integrity.meta serialize/parse round-trips sorted digests") {
  const std::unordered_map<std::string, std::string> members = {
      {"z.bin", "zzz"},
      {"a.bin", "aaa"},
      {"m.bin", "mmm"},
  };
  const spring::archive_integrity_manifest built =
      spring::build_integrity_manifest_from_memory(members);
  const std::string text = spring::serialize_integrity_manifest(built);
  const spring::archive_integrity_manifest parsed =
      spring::parse_integrity_manifest(text);
  CHECK(parsed.version == spring::kIntegrityManifestVersion);
  CHECK(parsed.root == built.root);
  REQUIRE(parsed.members.size() == built.members.size());
  for (size_t index = 0; index < parsed.members.size(); ++index) {
    CHECK(parsed.members.at(index).path == built.members.at(index).path);
    CHECK(parsed.members.at(index).digest == built.members.at(index).digest);
  }
}

TEST_CASE("append_integrity_manifest_to_sources then verify") {
  std::vector<tar_archive_source> sources = {
      {
          .archive_path = "cp.bin",
          .disk_path = std::string(),
          .contents = "params",
          .from_memory = true,
      },
      {
          .archive_path = "read_seq.bin",
          .disk_path = std::string(),
          .contents = "ACGT",
          .from_memory = true,
      },
  };
  spring::append_integrity_manifest_to_sources(sources);
  REQUIRE(sources.size() == 3);
  CHECK(sources.back().archive_path == spring::kIntegrityManifestName);
  CHECK(sources.back().from_memory);

  std::unordered_map<std::string, std::string> files;
  for (const tar_archive_source &source : sources) {
    files[source.archive_path] = source.contents;
  }

  const spring::archive_integrity_result ok =
      spring::verify_archive_integrity(files);
  CHECK(ok.status == archive_integrity_status::verified);
  CHECK(ok.detail.find("members=2") != std::string::npos);

  files["read_seq.bin"] = "ACGG";
  const spring::archive_integrity_result bad =
      spring::verify_archive_integrity(files);
  CHECK(bad.status == archive_integrity_status::mismatch);
  CHECK(bad.detail.find("read_seq.bin") != std::string::npos);
}

TEST_CASE("verify_archive_integrity skips legacy archives without manifest") {
  const std::unordered_map<std::string, std::string> files = {
      {"cp.bin", "x"},
  };
  const spring::archive_integrity_result result =
      spring::verify_archive_integrity(files);
  CHECK(result.status == archive_integrity_status::skipped_absent);
}

TEST_CASE("verify_archive_integrity rejects undeclared members") {
  const std::unordered_map<std::string, std::string> members = {
      {"a.bin", "a"},
  };
  const spring::archive_integrity_manifest manifest =
      spring::build_integrity_manifest_from_memory(members);
  std::unordered_map<std::string, std::string> files = members;
  files[spring::kIntegrityManifestName] =
      spring::serialize_integrity_manifest(manifest);
  files["extra.bin"] = "sneaky";

  const spring::archive_integrity_result result =
      spring::verify_archive_integrity(files);
  CHECK(result.status == archive_integrity_status::mismatch);
  CHECK(result.detail.find("extra.bin") != std::string::npos);
}

TEST_CASE("Parallel integrity verification preserves serial results") {
  constexpr std::size_t kMemberBytes = std::size_t{512} * 1024;
  std::unordered_map<std::string, std::string> files = {
      {"a.bin", std::string(kMemberBytes, 'a')},
      {"b.bin", std::string(kMemberBytes, 'b')},
      {"c.bin", std::string(kMemberBytes, 'c')},
  };
  files[spring::kIntegrityManifestName] = spring::serialize_integrity_manifest(
      spring::build_integrity_manifest_from_memory(files));

  const auto check_results = [&] {
    const auto serial = spring::verify_archive_integrity(files, 1);
    const auto parallel = spring::verify_archive_integrity(files, 4);
    CHECK(parallel.status == serial.status);
    CHECK(parallel.detail == serial.detail);
    return serial;
  };
  CHECK(check_results().status == archive_integrity_status::verified);

  files.at("a.bin").at(0) = 'x';
  files.erase("b.bin");
  const auto mismatch = check_results();
  CHECK(mismatch.status == archive_integrity_status::mismatch);
  CHECK(mismatch.detail.find("SHA-256 mismatch for member: a.bin") !=
        std::string::npos);

  files.at("a.bin").at(0) = 'a';
  const auto missing = check_results();
  CHECK(missing.status == archive_integrity_status::mismatch);
  CHECK(missing.detail.find("missing member listed in integrity.meta: b.bin") !=
        std::string::npos);
}

TEST_CASE("parse_integrity_manifest rejects bad root") {
  const std::string bad =
      "version=SPRING2_INTEGRITY_V1\n"
      "root=0000000000000000000000000000000000000000000000000000000000000000\n"
      "member=a.bin\t" +
      spring::sha256_to_hex(spring::sha256_bytes("a")) + "\n";
  CHECK_THROWS_AS(spring::parse_integrity_manifest(bad), std::runtime_error);
}

// --- from archive_metadata_version_unit_tests.cpp ---

namespace {

constexpr std::string_view kExpectedLegacyArchiveVersion = "1.0.0-rc.1";
constexpr int kSampleReadsPerBlock = 123;
constexpr int kSampleLongReadsPerBlock = 45;
constexpr uint32_t kSampleNumReads = 100;
constexpr uint32_t kSampleCleanReadsPerMate = 50;
constexpr uint32_t kSampleMaxReadLength = 151;
constexpr int kSampleCompressionLevel = 6;
constexpr int kSamplePairedIdCode = 7;
constexpr uint32_t kSampleSequenceCrc0 = 11;
constexpr uint32_t kSampleSequenceCrc1 = 22;
constexpr uint32_t kSampleQualityCrc0 = 33;
constexpr uint32_t kSampleQualityCrc1 = 44;
constexpr uint32_t kSampleIdCrc0 = 55;
constexpr uint32_t kSampleIdCrc1 = 66;
constexpr size_t kLegacyPairedIdCodeOffset = 44;
constexpr size_t kLegacyPairedIdMatchOffset = 45;
constexpr size_t kLegacyLongBlockOffset = 52;
constexpr size_t kVersionedMetadataHeaderBytes = 2 * sizeof(uint32_t);
constexpr size_t kTrailerLengthBytes = sizeof(uint32_t);

template <typename T>
auto write_object(std::ostream &output, const T &value) -> void {
  std::array<char, sizeof(T)> bytes{};
  std::memcpy(bytes.data(), &value, sizeof(T));
  output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

auto make_sample_params() -> spring::compression_params {
  spring::compression_params cp{};
  cp.encoding.paired_end = true;
  cp.encoding.preserve_order = true;
  cp.encoding.preserve_quality = true;
  cp.encoding.preserve_id = true;
  cp.encoding.long_flag = false;
  cp.encoding.num_thr = 4;
  cp.encoding.compression_level = kSampleCompressionLevel;
  cp.encoding.num_reads_per_block = kSampleReadsPerBlock;
  cp.encoding.num_reads_per_block_long = kSampleLongReadsPerBlock;
  cp.encoding.fasta_mode = false;
  cp.encoding.use_crlf = false;
  cp.encoding.use_crlf_by_stream.at(0) = false;
  cp.encoding.use_crlf_by_stream.at(1) = true;
  cp.read_info.num_reads = kSampleNumReads;
  cp.read_info.num_reads_clean.at(0) = kSampleCleanReadsPerMate;
  cp.read_info.num_reads_clean.at(1) = kSampleCleanReadsPerMate;
  cp.read_info.max_readlen = kSampleMaxReadLength;
  cp.read_info.paired_id_code = kSamplePairedIdCode;
  cp.read_info.paired_id_match = true;
  cp.read_info.input_filename_1 = "reads_1.fastq.gz";
  cp.read_info.input_filename_2 = "reads_2.fastq.gz";
  cp.read_info.note = "note";
  cp.read_info.assay = "rna";
  cp.read_info.assay_confidence = "high";
  cp.read_info.compressor_version = "1.0.0-rc.2";
  cp.read_info.sequence_crc.at(0) = kSampleSequenceCrc0;
  cp.read_info.sequence_crc.at(1) = kSampleSequenceCrc1;
  cp.read_info.quality_crc.at(0) = kSampleQualityCrc0;
  cp.read_info.quality_crc.at(1) = kSampleQualityCrc1;
  cp.read_info.id_crc.at(0) = kSampleIdCrc0;
  cp.read_info.id_crc.at(1) = kSampleIdCrc1;
  cp.read_info.quality_header_has_id_by_stream.at(0) = false;
  cp.read_info.quality_header_has_id_by_stream.at(1) = true;
  cp.read_info.digest_length_framed = true;
  cp.gzip.streams.at(0).was_gzipped = true;
  cp.gzip.streams.at(1).was_gzipped = true;
  cp.gzip.streams.at(0).name = "reads_1.fastq";
  cp.gzip.streams.at(1).name = "reads_2.fastq";
  return cp;
}

auto serialize_current_archive_metadata(const spring::compression_params &cp)
    -> std::string {
  std::ostringstream output(std::ios::binary);
  spring::write_compression_params(output, cp);
  return output.str();
}

auto serialize_legacy_archive_metadata(const spring::compression_params &cp)
    -> std::string {
  std::ostringstream output(std::ios::binary);

  spring::write_bool(output, cp.encoding.paired_end);
  spring::write_bool(output, cp.encoding.preserve_order);
  spring::write_bool(output, cp.encoding.preserve_quality);
  spring::write_bool(output, cp.encoding.preserve_id);
  spring::write_bool(output, cp.encoding.long_flag);
  const bool reserved_qvz_flag = false;
  spring::write_bool(output, reserved_qvz_flag); // reserved (was qvz_flag)
  spring::write_bool(output, cp.quality.ill_bin_flag);
  spring::write_bool(output, cp.quality.bin_thr_flag);
  const double reserved_qvz_ratio = 0.0;
  write_object(output, reserved_qvz_ratio); // reserved (was qvz_ratio)
  write_object(output, cp.quality.bin_thr_thr);
  write_object(output, cp.quality.bin_thr_high);
  write_object(output, cp.quality.bin_thr_low);
  write_object(output, cp.read_info.num_reads);
  write_object(output, cp.read_info.num_reads_clean.at(0));
  write_object(output, cp.read_info.num_reads_clean.at(1));
  write_object(output, cp.read_info.max_readlen);
  write_object(output, cp.read_info.paired_id_code);
  spring::write_bool(output, cp.read_info.paired_id_match);
  write_object(output, cp.encoding.num_reads_per_block);
  write_object(output, cp.encoding.num_reads_per_block_long);
  write_object(output, cp.encoding.num_thr);
  write_object(output, cp.encoding.compression_level);
  for (const uint64_t value : cp.read_info.file_len_seq_thr) {
    write_object(output, value);
  }
  for (const uint64_t value : cp.read_info.file_len_id_thr) {
    write_object(output, value);
  }
  spring::write_bool(output, cp.encoding.use_crlf);
  spring::write_string(output, cp.read_info.input_filename_1);
  spring::write_string(output, cp.read_info.input_filename_2);
  spring::write_string(output, cp.read_info.note);
  spring::write_bool(output, cp.encoding.fasta_mode);

  for (const auto &stream : cp.gzip.streams) {
    spring::write_bool(output, stream.was_gzipped);
  }
  for (const auto &stream : cp.gzip.streams) {
    write_object(output, stream.flg);
  }
  for (const auto &stream : cp.gzip.streams) {
    write_object(output, stream.mtime);
  }
  for (const auto &stream : cp.gzip.streams) {
    write_object(output, stream.xfl);
  }
  for (const auto &stream : cp.gzip.streams) {
    write_object(output, stream.os);
  }
  for (const auto &stream : cp.gzip.streams) {
    spring::write_string(output, stream.name);
  }
  for (const auto &stream : cp.gzip.streams) {
    spring::write_bool(output, stream.is_bgzf);
  }
  for (const auto &stream : cp.gzip.streams) {
    write_object(output, stream.bgzf_block_size);
  }
  for (const auto &stream : cp.gzip.streams) {
    write_object(output, stream.uncompressed_size);
  }
  for (const auto &stream : cp.gzip.streams) {
    write_object(output, stream.compressed_size);
  }
  for (const auto &stream : cp.gzip.streams) {
    write_object(output, stream.member_count);
  }

  return output.str();
}

struct v2_trailer_search {
  bool found = false;
  size_t length_position = 0;
  uint32_t length = 0;
};

auto find_v2_trailer(const std::string &v2_bytes) -> v2_trailer_search {
  constexpr uint32_t kMinCandidateBytes = 25;
  constexpr uint32_t kMaxCandidateBytes = 1024 * 1024;
  // Core is large (threshold tables); the extension trailer is small and starts
  // with digests_present=1. Prefer the smallest valid trailer length.
  v2_trailer_search best;
  for (size_t pos = kVersionedMetadataHeaderBytes;
       pos + kTrailerLengthBytes < v2_bytes.size(); ++pos) {
    uint32_t candidate = 0;
    std::memcpy(&candidate, spring::offset_data(v2_bytes, pos),
                sizeof(candidate));
    if (pos + kTrailerLengthBytes + candidate != v2_bytes.size()) {
      continue;
    }
    if (candidate < kMinCandidateBytes || candidate > kMaxCandidateBytes) {
      continue;
    }
    if (static_cast<unsigned char>(v2_bytes.at(pos + kTrailerLengthBytes)) !=
        1) {
      continue;
    }
    if (!best.found || candidate < best.length) {
      best.found = true;
      best.length = candidate;
      best.length_position = pos;
    }
  }
  return best;
}

auto is_valid_v1_metadata_prefix(const std::string &bytes, const size_t length)
    -> bool {
  std::istringstream input(bytes.substr(0, length), std::ios::binary);
  try {
    spring::compression_params parsed{};
    spring::read_compression_params(input, parsed);
  } catch (const std::runtime_error &) {
    return false;
  }
  return true;
}

struct metadata_prefix_expectation {
  size_t length;
  bool valid;
};

auto v1_metadata_prefixes_match(
    const std::string &bytes,
    const std::vector<metadata_prefix_expectation> &prefixes) -> bool {
  return std::ranges::all_of(prefixes, [&](const auto &prefix) {
    return is_valid_v1_metadata_prefix(bytes, prefix.length) == prefix.valid;
  });
}

auto serialize_v1_peek_archive_metadata(const spring::compression_params &cp)
    -> std::string {
  // Format v1 layout: core + digests + extensions without a length prefix or
  // digests_present flag (presence inferred via peek).
  std::ostringstream v2_stream(std::ios::binary);
  spring::write_compression_params(v2_stream, cp);
  const std::string v2_bytes = v2_stream.str();

  const v2_trailer_search trailer = find_v2_trailer(v2_bytes);
  REQUIRE(trailer.found);
  const std::string core =
      v2_bytes.substr(kVersionedMetadataHeaderBytes,
                      trailer.length_position - kVersionedMetadataHeaderBytes);
  const std::string trailer_bytes = v2_bytes.substr(
      trailer.length_position + kTrailerLengthBytes, trailer.length);
  REQUIRE(!trailer_bytes.empty());
  // Drop leading digests_present=true byte; v1 starts with the raw digest
  // block.
  REQUIRE(static_cast<unsigned char>(trailer_bytes.at(0)) == 1);
  const std::string v1_trailer = trailer_bytes.substr(1);

  std::ostringstream output(std::ios::binary);
  const uint32_t magic = spring::ARCHIVE_METADATA_MAGIC;
  const uint32_t version = spring::ARCHIVE_FORMAT_VERSION_V1;
  write_object(output, magic);
  write_object(output, version);
  output.write(core.data(), static_cast<std::streamsize>(core.size()));
  output.write(v1_trailer.data(),
               static_cast<std::streamsize>(v1_trailer.size()));
  return output.str();
}

auto serialize_legacy_spring_raw_cp() -> std::string {
  constexpr size_t kLegacyHeaderBytes = 64;
  constexpr size_t kReservedQvzRatioOffset = 8;
  constexpr size_t kBinThresholdOffset = 16;
  constexpr size_t kBinHighOffset = 20;
  constexpr size_t kBinLowOffset = 24;
  constexpr size_t kNumReadsOffset = 28;
  constexpr size_t kNumCleanReadsFirstOffset = 32;
  constexpr size_t kNumCleanReadsSecondOffset = 36;
  constexpr size_t kMaxReadLengthOffset = 40;
  constexpr size_t kNumReadsPerBlockOffset = 48;
  constexpr size_t kNumThreadsOffset = 56;
  std::string bytes(kLegacyHeaderBytes, '\0');

  const auto write_byte = [&](size_t offset, uint8_t value) {
    spring::at(bytes, offset) = static_cast<char>(value);
  };
  const auto write_trivial = [&](size_t offset, const auto &value) {
    std::memcpy(spring::offset_data(bytes, offset), &value, sizeof(value));
  };

  write_byte(0, 1);
  write_byte(1, 1);
  write_byte(2, 1);
  write_byte(3, 1);

  const double reserved_qvz_ratio = 1.0;
  write_trivial(kReservedQvzRatioOffset, reserved_qvz_ratio);

  const unsigned int bin_thr_thr = 0;
  const unsigned int bin_thr_high = 0;
  const unsigned int bin_thr_low = 0;
  write_trivial(kBinThresholdOffset, bin_thr_thr);
  write_trivial(kBinHighOffset, bin_thr_high);
  write_trivial(kBinLowOffset, bin_thr_low);

  const uint32_t num_reads = 12;
  const uint32_t num_reads_clean_0 = 12;
  const uint32_t num_reads_clean_1 = 0;
  const uint32_t max_readlen = 101;
  write_trivial(kNumReadsOffset, num_reads);
  write_trivial(kNumCleanReadsFirstOffset, num_reads_clean_0);
  write_trivial(kNumCleanReadsSecondOffset, num_reads_clean_1);
  write_trivial(kMaxReadLengthOffset, max_readlen);

  write_byte(kLegacyPairedIdCodeOffset, 0);
  write_byte(kLegacyPairedIdMatchOffset, 1);

  const int num_reads_per_block = 4;
  const int num_reads_per_block_long = 2;
  const int num_thr = 3;
  write_trivial(kNumReadsPerBlockOffset, num_reads_per_block);
  write_trivial(kLegacyLongBlockOffset, num_reads_per_block_long);
  write_trivial(kNumThreadsOffset, num_thr);

  return bytes;
}

} // namespace

TEST_CASE("Archive metadata preserves file length table bytes") {
  constexpr uint64_t kFirstSequenceLength = 0x0102030405060708ULL;
  constexpr uint64_t kLastSequenceLength = 0x1122334455667788ULL;
  constexpr uint64_t kFirstIdLength = 0x8877665544332211ULL;
  constexpr uint64_t kLastIdLength = 0x1020304050607080ULL;
  spring::compression_params cp = make_sample_params();
  cp.read_info.file_len_seq_thr.front() = kFirstSequenceLength;
  cp.read_info.file_len_seq_thr.back() = kLastSequenceLength;
  cp.read_info.file_len_id_thr.front() = kFirstIdLength;
  cp.read_info.file_len_id_thr.back() = kLastIdLength;

  const std::string expected = serialize_legacy_archive_metadata(cp);
  const std::string bytes = serialize_current_archive_metadata(cp);
  REQUIRE(bytes.size() >= kVersionedMetadataHeaderBytes + expected.size());
  CHECK(bytes.substr(kVersionedMetadataHeaderBytes, expected.size()) ==
        expected);

  std::istringstream input(bytes, std::ios::binary);
  spring::compression_params parsed{};
  spring::read_compression_params(input, parsed);
  CHECK(parsed.read_info.file_len_seq_thr == cp.read_info.file_len_seq_thr);
  CHECK(parsed.read_info.file_len_id_thr == cp.read_info.file_len_id_thr);
}

TEST_CASE("Current archive metadata stores format header") {
  const spring::compression_params cp = make_sample_params();
  const std::string bytes = serialize_current_archive_metadata(cp);
  std::istringstream input(bytes, std::ios::binary);

  spring::compression_params parsed{};
  spring::read_compression_params(input, parsed);

  CHECK(parsed.read_info.archive_format_version ==
        spring::CURRENT_ARCHIVE_FORMAT_VERSION);
  CHECK(parsed.read_info.compressor_version == cp.read_info.compressor_version);
  CHECK(parsed.read_info.digest_length_framed == true);
  CHECK(parsed.read_info.digests_present == true);
  CHECK(parsed.read_info.sequence_crc.at(0) == cp.read_info.sequence_crc.at(0));
  CHECK(parsed.read_info.quality_crc.at(1) == cp.read_info.quality_crc.at(1));

  const spring::archive_decompression_plan plan =
      spring::build_archive_decompression_plan(parsed);
  CHECK(plan.is_v1_0_0_rc1 == false);
  CHECK(plan.archive_version.valid);
  CHECK(plan.archive_version.major == 1);
  CHECK(plan.archive_version.minor == 0);
}

TEST_CASE("Format v1 peek-based digest trailer remains readable") {
  const spring::compression_params cp = make_sample_params();
  const std::string bytes = serialize_v1_peek_archive_metadata(cp);
  std::istringstream input(bytes, std::ios::binary);

  spring::compression_params parsed{};
  spring::read_compression_params(input, parsed);

  CHECK(parsed.read_info.archive_format_version ==
        spring::ARCHIVE_FORMAT_VERSION_V1);
  CHECK(parsed.read_info.digests_present == true);
  CHECK(parsed.read_info.sequence_crc.at(0) == cp.read_info.sequence_crc.at(0));
  CHECK(parsed.read_info.id_crc.at(1) == cp.read_info.id_crc.at(1));
  CHECK(parsed.read_info.digest_length_framed == true);
}

TEST_CASE("Replacing a note preserves archive metadata format and fields") {
  for (const int version : {1, 2, 3}) {
    spring::compression_params cp = make_sample_params();
    cp.read_info.archive_format_version = static_cast<std::uint32_t>(version);
    cp.encoding.has_text_format = version == 3;
    const std::string bytes = version == 1
                                  ? serialize_v1_peek_archive_metadata(cp)
                                  : serialize_current_archive_metadata(cp);
    const std::string updated =
        spring::replace_compression_params_note(bytes, "updated note");
    std::istringstream input(updated, std::ios::binary);
    spring::compression_params parsed{};
    spring::read_compression_params(input, parsed);
    CHECK(parsed.read_info.archive_format_version ==
          static_cast<std::uint32_t>(version));
    CHECK(parsed.read_info.note == "updated note");
    CHECK(spring::replace_compression_params_note(updated, cp.read_info.note) ==
          bytes);
  }
}

TEST_CASE("Format v2 rejects truncated extension trailer") {
  constexpr size_t kTruncatedBytes = 8;
  spring::compression_params cp = make_sample_params();
  cp.read_info.archive_format_version = spring::ARCHIVE_FORMAT_VERSION_V2;
  std::string bytes = serialize_current_archive_metadata(cp);
  REQUIRE(bytes.size() > 20);
  // Chop the last few trailer bytes while leaving a still-valid length prefix
  // that claims more data than remains.
  bytes.resize(bytes.size() - kTruncatedBytes);

  std::istringstream input(bytes, std::ios::binary);
  spring::compression_params parsed{};
  CHECK_THROWS_AS(spring::read_compression_params(input, parsed),
                  std::runtime_error);
}

TEST_CASE("Format v2 rejects truncated digest block inside trailer") {
  spring::compression_params cp = make_sample_params();
  cp.read_info.archive_format_version = spring::ARCHIVE_FORMAT_VERSION_V2;
  std::string bytes = serialize_current_archive_metadata(cp);

  const v2_trailer_search trailer = find_v2_trailer(bytes);
  REQUIRE(trailer.found);
  REQUIRE(trailer.length > 8);
  const uint32_t short_len = 5; // bool + 4 bytes != full digest block
  std::memcpy(spring::offset_data(bytes, trailer.length_position), &short_len,
              sizeof(short_len));
  bytes.resize(trailer.length_position + kTrailerLengthBytes + short_len);
  bytes.at(trailer.length_position + kTrailerLengthBytes) =
      1; // digests_present

  std::istringstream input(bytes, std::ios::binary);
  spring::compression_params parsed{};
  CHECK_THROWS_AS(spring::read_compression_params(input, parsed),
                  std::runtime_error);
}

TEST_CASE("Versioned metadata rejects bytes after the extension trailer") {
  for (const bool format_v3 : {false, true}) {
    spring::compression_params cp = make_sample_params();
    cp.read_info.archive_format_version =
        format_v3 ? spring::ARCHIVE_FORMAT_VERSION_V3
                  : spring::ARCHIVE_FORMAT_VERSION_V2;
    cp.encoding.has_text_format = format_v3;
    std::string bytes = serialize_current_archive_metadata(cp);
    bytes.push_back('\0');
    std::istringstream input(bytes, std::ios::binary);
    spring::compression_params parsed{};
    CHECK_THROWS_AS(spring::read_compression_params(input, parsed),
                    std::runtime_error);
  }
}

TEST_CASE("Format v1 rejects truncated metadata core and optional groups") {
  constexpr size_t kCoreFixedBytes = 24;
  constexpr size_t kOptionalGroupBytes = 5;
  const spring::compression_params cp = make_sample_params();
  const std::string v2 = serialize_current_archive_metadata(cp);
  const auto trailer = find_v2_trailer(v2);
  REQUIRE(trailer.found);
  const std::string v1 = serialize_v1_peek_archive_metadata(cp);

  std::vector<metadata_prefix_expectation> prefix_expectations = {
      {.length = trailer.length_position - 1, .valid = false},
      {.length = trailer.length_position, .valid = true},
  };

  std::istringstream fields(v1, std::ios::binary);
  fields.seekg(
      static_cast<std::streamoff>(trailer.length_position + kCoreFixedBytes));
  for (int i = 0; i < 3; ++i) {
    static_cast<void>(spring::read_string(fields));
  }
  REQUIRE(fields.good());
  const size_t group5 = static_cast<size_t>(fields.tellg());
  const size_t group9 = group5 + 8;
  const size_t group13 = group9 + 8;
  for (const size_t start : {group5, group9}) {
    prefix_expectations.push_back({.length = start, .valid = true});
    for (size_t length = 1; length < kOptionalGroupBytes; ++length) {
      prefix_expectations.push_back({.length = start + length, .valid = false});
    }
    prefix_expectations.push_back(
        {.length = start + kOptionalGroupBytes, .valid = true});
  }
  prefix_expectations.push_back({.length = group13, .valid = true});
  for (size_t length = 1; length < 4; ++length) {
    prefix_expectations.push_back({.length = group13 + length, .valid = false});
  }
  prefix_expectations.push_back({.length = group13 + 4, .valid = true});
  CHECK(v1_metadata_prefixes_match(v1, prefix_expectations));
}

TEST_CASE("Legacy archive metadata remains readable") {
  const spring::compression_params cp = make_sample_params();
  const std::string bytes = serialize_legacy_archive_metadata(cp);
  std::istringstream input(bytes, std::ios::binary);

  spring::compression_params parsed{};
  spring::read_compression_params(input, parsed);

  CHECK(parsed.read_info.archive_format_version ==
        spring::LEGACY_ARCHIVE_FORMAT_VERSION);
  CHECK(parsed.read_info.compressor_version == kExpectedLegacyArchiveVersion);
  CHECK(parsed.read_info.digest_length_framed == false);
  CHECK(parsed.read_info.input_filename_1 == cp.read_info.input_filename_1);
  CHECK(parsed.read_info.input_filename_2 == cp.read_info.input_filename_2);

  const spring::archive_decompression_plan plan =
      spring::build_archive_decompression_plan(parsed);
  CHECK(plan.is_v1_0_0_rc1);
  CHECK(plan.compressor_version == kExpectedLegacyArchiveVersion);
}

TEST_CASE("Archive decompression plan preserves exact current version") {
  spring::compression_params cp = make_sample_params();
  cp.read_info.compressor_version = "1.0.7";

  const spring::archive_decompression_plan plan =
      spring::build_archive_decompression_plan(cp);
  CHECK(plan.archive_version.valid);
  CHECK(plan.archive_version.major == 1);
  CHECK(plan.archive_version.minor == 0);
  CHECK(plan.archive_version.patch == 7);
  CHECK(spring::archive_decompression_route_name(plan) == "1.0.7");
}

TEST_CASE("Unsupported archive compressor versions fail explicitly") {
  spring::compression_params cp = make_sample_params();
  cp.read_info.assay = "dna";
  for (const char *version : {"1.6.0", "2.1.0", "3.0.0"}) {
    cp.read_info.compressor_version = version;
    CHECK_THROWS_AS(spring::build_archive_decompression_plan(cp),
                    std::runtime_error);
  }
}

TEST_CASE("Version 1.2.x archives are accepted for decompression") {
  spring::compression_params cp = make_sample_params();
  cp.read_info.compressor_version = "1.2.0";

  const spring::archive_decompression_plan plan =
      spring::build_archive_decompression_plan(cp);
  CHECK(plan.archive_version.valid);
  CHECK(plan.archive_version.major == 1);
  CHECK(plan.archive_version.minor == 2);
  CHECK(plan.archive_version.patch == 0);
  CHECK(spring::archive_decompression_route_name(plan) == "1.2.0");
}

TEST_CASE("Version 1.3.x archives are accepted for decompression") {
  spring::compression_params cp = make_sample_params();
  cp.read_info.compressor_version = "1.3.0";

  const spring::archive_decompression_plan plan =
      spring::build_archive_decompression_plan(cp);
  CHECK(plan.archive_version.valid);
  CHECK(plan.archive_version.major == 1);
  CHECK(plan.archive_version.minor == 3);
  CHECK(plan.archive_version.patch == 0);
  CHECK(spring::archive_decompression_route_name(plan) == "1.3.0");
}

TEST_CASE("Version 1.4.x archives are accepted for decompression") {
  spring::compression_params cp = make_sample_params();
  cp.read_info.compressor_version = "1.4.0";

  const spring::archive_decompression_plan plan =
      spring::build_archive_decompression_plan(cp);
  CHECK(plan.archive_version.valid);
  CHECK(plan.archive_version.major == 1);
  CHECK(plan.archive_version.minor == 4);
  CHECK(plan.archive_version.patch == 0);
  CHECK(spring::archive_decompression_route_name(plan) == "1.4.0");
}

TEST_CASE(
    "Version 1.5.x generic archives are accepted but assay archives fail") {
  spring::compression_params cp = make_sample_params();
  cp.read_info.compressor_version = "1.5.0";
  CHECK_THROWS_AS(spring::build_archive_decompression_plan(cp),
                  std::runtime_error);
  cp.read_info.assay = "dna";

  const spring::archive_decompression_plan plan =
      spring::build_archive_decompression_plan(cp);
  CHECK(plan.archive_version.valid);
  CHECK(plan.archive_version.major == 1);
  CHECK(plan.archive_version.minor == 5);
  CHECK(plan.archive_version.patch == 0);
  CHECK(spring::archive_decompression_route_name(plan) == "1.5.0");
}

TEST_CASE(
    "Version 2.0.x generic archives are accepted but assay archives fail") {
  spring::compression_params cp = make_sample_params();
  cp.read_info.compressor_version = "2.0.1";
  CHECK_THROWS_AS(spring::build_archive_decompression_plan(cp),
                  std::runtime_error);
  cp.read_info.assay.clear();

  const spring::archive_decompression_plan plan =
      spring::build_archive_decompression_plan(cp);
  CHECK(plan.archive_version.valid);
  CHECK(plan.archive_version.major == 2);
  CHECK(plan.archive_version.minor == 0);
  CHECK(plan.archive_version.patch == 1);
  CHECK(spring::archive_decompression_route_name(plan) == "2.0.1");
}

TEST_CASE("Legacy Spring raw metadata is detected") {
  spring::decompression_archive_artifact artifact;
  artifact.files["cp.bin"] = serialize_legacy_spring_raw_cp();
  artifact.files["read_1.0"] = "";

  spring::compression_params parsed{};
  spring::read_archive_compression_params(artifact, parsed);

  CHECK(parsed.read_info.legacy_spring);
  CHECK(parsed.read_info.compressor_version == "legacy spring");
  CHECK(parsed.read_info.num_reads == 12);
  CHECK(parsed.encoding.num_thr == 3);
  CHECK(parsed.encoding.long_flag == false);

  const spring::archive_decompression_plan plan =
      spring::build_archive_decompression_plan(parsed);
  CHECK(plan.is_legacy_spring);
  CHECK(plan.is_v1_0_0_rc1 == false);
  CHECK(spring::archive_decompression_route_name(plan) == "legacy spring");
}

// --- from bundle_manifest_unit_tests.cpp ---

using spring::bundle_manifest;

TEST_CASE("bundle_manifest serializes aliased R3 mate digests") {
  constexpr std::uint32_t kSequenceCrc = 11;
  constexpr std::uint32_t kQualityCrc = 22;
  constexpr std::uint32_t kIdCrc = 33;
  bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.has_r3 = true;
  manifest.read3_alias_source = "R1";
  manifest.read3_alias_digests_present = true;
  manifest.read3_alias_sequence_crc = kSequenceCrc;
  manifest.read3_alias_quality_crc = kQualityCrc;
  manifest.read3_alias_id_crc = kIdCrc;
  manifest.r1_name = "r1.fastq";
  manifest.r2_name = "r2.fastq";
  manifest.r3_name = "r3.fastq";

  const std::string text = spring::serialize_bundle_manifest(manifest);
  CHECK(text.find("read3_alias_digests=1") != std::string::npos);
  CHECK(text.find("read3_alias_sequence_crc=11") != std::string::npos);

  const bundle_manifest parsed = spring::read_bundle_manifest_from_string(text);
  CHECK(parsed.read3_alias_source == "R1");
  CHECK(parsed.read3_alias_digests_present);
  CHECK(parsed.read3_alias_sequence_crc == kSequenceCrc);
  CHECK(parsed.read3_alias_quality_crc == kQualityCrc);
  CHECK(parsed.read3_alias_id_crc == kIdCrc);
}

TEST_CASE("bundle_manifest rejects incomplete aliased R3 digests") {
  const std::string text = "version=SPRING2_BUNDLE_V1\n"
                           "read_archive=reads.sp\n"
                           "has_r3=1\n"
                           "read3_archive=\n"
                           "read3_alias_source=R1\n"
                           "read3_alias_digests=1\n"
                           "read3_alias_sequence_crc=1\n"
                           "has_index=0\n"
                           "index_archive=\n"
                           "has_i2=0\n"
                           "r1_name=r1.fastq\n"
                           "r2_name=r2.fastq\n"
                           "r3_name=r3.fastq\n"
                           "i1_name=\n"
                           "i2_name=\n";
  CHECK_THROWS_AS(spring::read_bundle_manifest_from_string(text),
                  std::runtime_error);
}

TEST_CASE("verify_read3_alias_binding fails audit when mate digests absent") {
  bundle_manifest manifest{};
  manifest.version = spring::kBundleVersion;
  manifest.read_archive_name = "reads.sp";
  manifest.has_r3 = true;
  manifest.read3_alias_source = "R1";
  manifest.read3_alias_digests_present = false;
  manifest.r1_name = "r1.fastq";
  manifest.r2_name = "r2.fastq";
  manifest.r3_name = "r3.fastq";

  CHECK_THROWS_AS(spring::verify_read3_alias_binding(manifest, "not-a-tar",
                                                     /*require_digests=*/true),
                  std::runtime_error);
}

TEST_CASE("bundle_manifest rejects trailing junk in alias CRC fields") {
  const std::string text = "version=SPRING2_BUNDLE_V1\n"
                           "read_archive=reads.sp\n"
                           "has_r3=1\n"
                           "read3_archive=\n"
                           "read3_alias_source=R1\n"
                           "read3_alias_digests=1\n"
                           "read3_alias_sequence_crc=12abc\n"
                           "read3_alias_quality_crc=22\n"
                           "read3_alias_id_crc=33\n"
                           "has_index=0\n"
                           "index_archive=\n"
                           "has_i2=0\n"
                           "r1_name=r1.fastq\n"
                           "r2_name=r2.fastq\n"
                           "r3_name=r3.fastq\n"
                           "i1_name=\n"
                           "i2_name=\n";
  CHECK_THROWS_AS(spring::read_bundle_manifest_from_string(text),
                  std::runtime_error);
}

TEST_CASE("read_fastq_block reports inputs the archive normalises") {
  const auto observe =
      [](const std::string &text,
         const bool plus_has_id) -> spring::fastq_format_notes {
    std::istringstream input(text);
    std::array<std::string, 3> ids;
    std::array<std::string, 3> reads;
    std::array<std::string, 3> qualities;
    spring::fastq_format_notes notes;
    notes.plus_repeats_id = plus_has_id;
    bool saw_crlf = false;
    (void)spring::read_fastq_block(
        &input, ids.data(), reads.data(), qualities.data(), 3, false, nullptr,
        nullptr, nullptr, nullptr, nullptr, false, &saw_crlf, nullptr, &notes);
    return notes;
  };
  const auto canonical = observe("@a\nAC\n+\nII\n@b\nGT\n+\nII\n", false);
  CHECK_FALSE(canonical.nonstandard_plus);
  CHECK_FALSE(canonical.missing_final_newline);
  CHECK_FALSE(canonical.saw_crlf_line);

  CHECK(observe("@a\nAC\n+\nII\n@b\nGT\n+b\nII\n", false).nonstandard_plus);
  CHECK(observe("@a\nAC\n+a\nII\n@b\nGT\n+\nII\n", true).nonstandard_plus);
  CHECK_FALSE(
      observe("@a\nAC\n+a\nII\n@b\nGT\n+b\nII\n", true).nonstandard_plus);
  CHECK(observe("@a\nAC\n+\nII", false).missing_final_newline);

  const auto mixed = observe("@a\r\nAC\r\n+\r\nII\r\n@b\nGT\n+\nII\n", false);
  CHECK(mixed.saw_crlf_line);
  CHECK(mixed.saw_lf_line);
}

TEST_CASE("bundle_manifest rejects file names that carry a path") {
  const auto manifest_with_name = [](const std::string &name) -> std::string {
    return "version=SPRING2_BUNDLE_V1\nread_archive=reads.sp\nhas_r3=0\n"
           "read3_archive=\nread3_alias_source=\nhas_index=0\nindex_archive=\n"
           "has_i2=0\nr1_name=" +
           name + "\nr2_name=r2.fastq\nr3_name=\ni1_name=\ni2_name=\n";
  };
  CHECK_NOTHROW(spring::read_bundle_manifest_from_string(
      manifest_with_name("sample:1.fastq")));
  for (const char *unsafe :
       {"../escape.fq", "dir/r1.fq", "dir\\r1.fq", "..", "."}) {
    CAPTURE(unsafe);
    CHECK_THROWS_AS(
        spring::read_bundle_manifest_from_string(manifest_with_name(unsafe)),
        std::runtime_error);
  }
}

namespace {

constexpr std::size_t kMetadataResponseLimit = std::size_t{1024} * 1024;
constexpr int kHttpOk = 200;
constexpr int kHttpFound = 302;
constexpr int kHttpNotFound = 404;
#ifdef __linux__
constexpr int kHttpExpectationFailed = 417;
constexpr std::string_view kHttpTestPayload = "payload";
#endif
constexpr int kMetadataListenBacklog = 8;
constexpr auto kMetadataSelectPollMicroseconds = 100000L;
constexpr std::size_t kMetadataRequestBufferBytes = 1024;
constexpr std::size_t kMetadataRequestLimitBytes = 8192;

#ifdef _WIN32
using socket_type = SOCKET;
constexpr socket_type invalid_socket = INVALID_SOCKET;
void close_socket(socket_type socket) { closesocket(socket); }
class socket_runtime {
public:
  socket_runtime() {
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
      throw std::runtime_error("WSAStartup failed");
    }
  }
  ~socket_runtime() { WSACleanup(); }
  socket_runtime(const socket_runtime &) = delete;
  auto operator=(const socket_runtime &) -> socket_runtime & = delete;
  socket_runtime(socket_runtime &&) = delete;
  auto operator=(socket_runtime &&) -> socket_runtime & = delete;
};
#else
using socket_type = int;
constexpr socket_type invalid_socket = -1;
void close_socket(socket_type socket) { close(socket); }
class socket_runtime {};
#endif

class socket_handle {
public:
  explicit socket_handle(socket_type value) : value_(value) {}
  ~socket_handle() {
    if (value_ != invalid_socket) {
      close_socket(value_);
    }
  }
  socket_handle(const socket_handle &) = delete;
  auto operator=(const socket_handle &) -> socket_handle & = delete;
  socket_handle(socket_handle &&) = delete;
  auto operator=(socket_handle &&) -> socket_handle & = delete;
  [[nodiscard]] auto get() const -> socket_type { return value_; }

private:
  socket_type value_;
};

class metadata_server {
public:
  metadata_server()
#ifdef _WIN32
      : listener_(WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0,
                             WSA_FLAG_OVERLAPPED)) {
#elif defined(SOCK_CLOEXEC)
      : listener_(socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)) {
#else
      // SOCK_CLOEXEC is unavailable on macOS.
      // NOLINTNEXTLINE(android-cloexec-socket)
      : listener_(socket(AF_INET, SOCK_STREAM, 0)) {
#endif
    if (listener_.get() == invalid_socket) {
      throw std::runtime_error("Cannot create metadata test listener");
    }
#ifndef _WIN32
    if (listener_.get() >= FD_SETSIZE) { // NOLINT(misc-include-cleaner)
      throw std::runtime_error("Test listener exceeds select descriptor limit");
    }
#endif
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
    addrinfo *resolved = nullptr;
    const int address_error = getaddrinfo("127.0.0.1", "0", &hints, &resolved);
    if (address_error != 0 || resolved == nullptr) {
      throw std::runtime_error(
          "Cannot resolve metadata test loopback address: " +
          std::to_string(address_error));
    }
    const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> address(
        resolved, &freeaddrinfo);
#ifdef _WIN32
    if (address->ai_addrlen >
        static_cast<std::size_t>(std::numeric_limits<int>::max())) {
      throw std::runtime_error("Metadata test address is too large");
    }
    int size = static_cast<int>(address->ai_addrlen);
#else
    socklen_t size = address->ai_addrlen; // NOLINT(misc-include-cleaner)
#endif
    if (bind(listener_.get(), address->ai_addr, size) != 0 ||
        listen(listener_.get(), kMetadataListenBacklog) != 0) {
      throw std::runtime_error("Cannot bind metadata test listener");
    }
    if (getsockname(listener_.get(), address->ai_addr, &size) != 0 ||
        std::cmp_less_equal(size, 0) ||
        std::cmp_greater(size, address->ai_addrlen)) {
      throw std::runtime_error("Cannot inspect metadata test listener");
    }
    constexpr unsigned int kPortTextBytes = 6;
    std::array<char, kPortTextBytes> port_text{};
    if (getnameinfo(address->ai_addr, size, nullptr, 0, port_text.data(),
                    kPortTextBytes, NI_NUMERICSERV) != 0) {
      throw std::runtime_error("Cannot inspect metadata test listener port");
    }
    const std::string_view port_string(port_text.data());
    unsigned int port = 0;
    const auto [end, parse_error] =
        std::from_chars(std::to_address(port_string.begin()),
                        std::to_address(port_string.end()), port);
    if (parse_error != std::errc{} ||
        end != std::to_address(port_string.end()) || port == 0 ||
        port > std::numeric_limits<std::uint16_t>::max()) {
      throw std::runtime_error("Invalid metadata test listener port");
    }
    port_ = static_cast<std::uint16_t>(port);
    thread_ = std::thread([this] { serve(); });
  }

  ~metadata_server() { stop(); }
  metadata_server(const metadata_server &) = delete;
  auto operator=(const metadata_server &) -> metadata_server & = delete;
  metadata_server(metadata_server &&) = delete;
  auto operator=(metadata_server &&) -> metadata_server & = delete;
  [[nodiscard]] auto port() const -> std::uint16_t { return port_; }
  [[nodiscard]] auto error() const -> const std::string & { return error_; }
  [[nodiscard]] auto waiting() const -> bool { return waiting_; }
  void stop() {
    stopping_ = true;
    if (thread_.joinable()) {
      thread_.join();
    }
  }

private:
  void serve() {
#ifndef _WIN32
    sigset_t blocked{}; // NOLINT(misc-include-cleaner)
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGPIPE); // NOLINT(misc-include-cleaner)
    // NOLINTNEXTLINE(misc-include-cleaner)
    if (pthread_sigmask(SIG_BLOCK, &blocked, nullptr) != 0) {
      error_ = "Cannot block SIGPIPE";
      return;
    }
#endif
    while (!stopping_) {
      fd_set readable;                    // NOLINT(misc-include-cleaner)
      FD_ZERO(&readable);                 // NOLINT(misc-include-cleaner)
      FD_SET(listener_.get(), &readable); // NOLINT(misc-include-cleaner)
#ifdef _WIN32
      const timeval timeout{
          .tv_sec = 0,
          .tv_usec = kMetadataSelectPollMicroseconds,
      };
      const auto ready = select(0, &readable, nullptr, nullptr, &timeout);
#else
      // NOLINTNEXTLINE(misc-include-cleaner)
      timeval timeout{
          .tv_sec = 0,
          .tv_usec = kMetadataSelectPollMicroseconds,
      };
      const auto ready =
          // NOLINTNEXTLINE(misc-include-cleaner)
          select(listener_.get() + 1, &readable, nullptr, nullptr, &timeout);
#endif
      if (ready < 0) {
        error_ = "Cannot wait for metadata test connection";
        return;
      }
      if (ready == 0) {
        continue;
      }
#ifdef __linux__
      const socket_handle peer(
          accept4(listener_.get(), nullptr, nullptr, SOCK_CLOEXEC));
#else
      // macOS does not provide accept4.
      // NOLINTNEXTLINE(android-cloexec-accept)
      const socket_handle peer(accept(listener_.get(), nullptr, nullptr));
#endif
      if (peer.get() == invalid_socket) {
        error_ = "Cannot accept metadata test connection";
        return;
      }
#if !defined(_WIN32) && !defined(__linux__)
      // POSIX fcntl requires a variadic argument for F_SETFD.
      // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-vararg)
      if (fcntl(peer.get(), F_SETFD, FD_CLOEXEC) == -1) {
        error_ = "Cannot set close-on-exec on metadata test connection";
        return;
      }
#endif
#ifdef _WIN32
      constexpr std::uint32_t milliseconds = 5000;
      const auto *timeout_value = spring::byte_ptr(&milliseconds);
      const auto timeout_size = sizeof(milliseconds);
#else
      const timeval io_timeout{.tv_sec = 5, .tv_usec = 0};
      const auto *timeout_value = &io_timeout;
      const auto timeout_size = sizeof(io_timeout);
#endif
      if (setsockopt(peer.get(), SOL_SOCKET, SO_RCVTIMEO, timeout_value,
                     timeout_size) != 0 ||
          setsockopt(peer.get(), SOL_SOCKET, SO_SNDTIMEO, timeout_value,
                     timeout_size) != 0) {
        error_ = "Cannot set metadata test timeouts";
        return;
      }
      respond(peer.get(), *this);
    }
  }

  static void respond(socket_type peer,
                      [[maybe_unused]] metadata_server &server) {
    std::string request;
    std::array<char, kMetadataRequestBufferBytes> buffer{};
    while (request.find("\r\n\r\n") == std::string::npos &&
           request.size() < kMetadataRequestLimitBytes) {
      const auto count =
          recv(peer, buffer.data(), static_cast<int>(buffer.size()), 0);
      if (count <= 0 ||
          (request.empty() && buffer.front() != 'G' && buffer.front() != 'P')) {
        return;
      }
      request.append(buffer.data(), static_cast<std::size_t>(count));
    }
#ifdef __linux__
    if (request.starts_with("GET /cross-redirect ")) {
      (void)send_all(peer, "HTTP/1.1 302 Found\r\nLocation: http://"
                           "redirect.test:" +
                               std::to_string(server.port_) +
                               "/cross-redirect-next\r\nContent-Length: 0\r\n"
                               "Connection: close\r\n\r\n");
      return;
    }
    if (request.starts_with("GET /cross-redirect-next ")) {
      (void)send_all(peer, "HTTP/1.1 302 Found\r\nLocation: http://"
                           "127.0.0.1:" +
                               std::to_string(server.port_) +
                               "/wait\r\nContent-Length: 0\r\n"
                               "Connection: close\r\n\r\n");
      return;
    }
    if (request.starts_with("GET /wait ")) {
      server.waiting_ = true;
      (void)recv(peer, buffer.data(), static_cast<int>(buffer.size()), 0);
      return;
    }
    if (request.starts_with("POST /continue ")) {
      if (!send_all(peer, "HTTP/1.1 100 Continue\r\n\r\n")) {
        return;
      }
      const auto body_start = request.find("\r\n\r\n") + 4;
      while (request.size() - body_start < kHttpTestPayload.size()) {
        const auto count =
            recv(peer, buffer.data(), static_cast<int>(buffer.size()), 0);
        if (count <= 0) {
          return;
        }
        request.append(buffer.data(), static_cast<std::size_t>(count));
      }
      if (request.substr(body_start) != kHttpTestPayload) {
        return;
      }
    } else if (request.starts_with("POST /reject ")) {
      (void)send_all(peer, "HTTP/1.1 417 Expectation Failed\r\n"
                           "Content-Length: 0\r\nConnection: close\r\n\r\n");
      return;
    }
#endif
    const bool redirect = request.starts_with("GET /redirect ");
    const bool missing = request.starts_with("GET /missing ");
    std::string body;
    if (request.starts_with("GET /limit ")) {
      body.assign(kMetadataResponseLimit, 'x');
    } else if (request.starts_with("GET /oversized ")) {
      body.assign(kMetadataResponseLimit + 1, 'x');
    } else {
      body = "metadata";
    }
    std::string response = "HTTP/1.1 200 OK\r\n";
    if (redirect) {
      response = "HTTP/1.1 302 Found\r\nLocation: /normal\r\n";
    } else if (missing) {
      response = "HTTP/1.1 404 Not Found\r\n";
    }
    if (request.starts_with("GET /compressed ")) {
      response += "Content-Encoding: gzip\r\n";
    } else if (request.starts_with("GET /identity ")) {
      response += "Content-Encoding: identity\r\n";
    }
    if (request.starts_with("GET /chunked ")) {
      response += "Transfer-Encoding: chunked\r\nConnection: close\r\n\r\n"
                  "4\r\nmeta\r\n4\r\ndata\r\n0\r\n\r\n";
    } else {
      response += "Content-Length: " + std::to_string(body.size()) +
                  "\r\nConnection: close\r\n\r\n" + body;
    }
    (void)send_all(peer, response);
  }

  static auto send_all(socket_type peer, std::string_view response) -> bool {
    std::size_t sent = 0;
    while (sent < response.size()) {
      const auto remaining = response.substr(sent);
      const auto count =
          send(peer, remaining.data(), static_cast<int>(remaining.size()), 0);
      if (count <= 0) {
        return false;
      }
      sent += static_cast<std::size_t>(count);
    }
    return true;
  }

  [[maybe_unused]] socket_runtime runtime_;
  socket_handle listener_;
  std::uint16_t port_ = 0;
  std::atomic<bool> stopping_{false};
  std::atomic<bool> waiting_{false};
  std::thread thread_;
  std::string error_;
};

} // namespace

TEST_CASE("Metadata HTTP backends enforce response and transport limits") {
  metadata_server server;
#ifdef __linux__
  constexpr std::array backends{false, true};
#else
  constexpr std::array backends{false};
#endif
  for (const bool openssl : backends) {
    const auto normal = spring::metadata_http_get_for_test(
        "/normal", server.port(), false, openssl);
    CHECK(normal.status == kHttpOk);
    CHECK(normal.body == "metadata");
    CHECK(spring::metadata_http_get_for_test("/identity", server.port(), false,
                                             openssl)
              .body == "metadata");
    CHECK(spring::metadata_http_get_for_test("/chunked", server.port(), false,
                                             openssl)
              .body == "metadata");
    CHECK(spring::metadata_http_get_for_test("/redirect", server.port(), false,
                                             openssl)
              .status == kHttpFound);
    CHECK(spring::metadata_http_get_for_test("/missing", server.port(), false,
                                             openssl)
              .status == kHttpNotFound);
    CHECK(spring::metadata_http_get_for_test("/limit", server.port(), false,
                                             openssl)
              .body.size() == kMetadataResponseLimit);
    CHECK_THROWS_AS(spring::metadata_http_get_for_test(
                        "/oversized", server.port(), false, openssl),
                    std::runtime_error);
    CHECK_THROWS_AS(spring::metadata_http_get_for_test(
                        "/compressed", server.port(), false, openssl),
                    std::runtime_error);
    CHECK_THROWS_AS(spring::metadata_http_get_for_test("/normal", server.port(),
                                                       true, openssl),
                    std::runtime_error);
  }
  server.stop();
  CHECK(server.error().empty());
}

TEST_CASE("Recount3 HTTP backend enforces response and transport limits") {
  metadata_server server;
  const auto normal =
      recount3_http::get_for_test("/normal", server.port(), false);
  CHECK(normal.status == kHttpOk);
  CHECK(normal.body == "metadata");
  CHECK(recount3_http::get_for_test("/chunked", server.port(), false).body ==
        "metadata");
  CHECK(recount3_http::get_for_test("/redirect", server.port(), false).status ==
        kHttpFound);
  CHECK(recount3_http::get_for_test("/missing", server.port(), false).status ==
        kHttpNotFound);
  CHECK(
      recount3_http::get_for_test("/limit", server.port(), false).body.size() ==
      kMetadataResponseLimit);
  CHECK_THROWS_AS(
      recount3_http::get_for_test("/oversized", server.port(), false),
      std::runtime_error);
  CHECK_THROWS_AS(
      recount3_http::get_for_test("/compressed", server.port(), false),
      std::runtime_error);
  CHECK_THROWS_AS(recount3_http::get_for_test("/normal", server.port(), true),
                  std::runtime_error);
  server.stop();
  CHECK(server.error().empty());
}

#ifdef __linux__
TEST_CASE("HTTP client reports unsupported Unix-domain sockets") {
  httplib::Client client("127.0.0.1", 1);
  client.set_address_family(AF_UNIX);
  const auto response =
      client.Get("/", {}, [](const char *, std::size_t) { return true; });
  CHECK_FALSE(response);
  CHECK(response.error() == httplib::Error::UnsupportedAddressFamily);
}

TEST_CASE("HTTP expect-continue handles acceptance and rejection") {
  metadata_server server;
  httplib::Client client("127.0.0.1", server.port());
  for (const auto *path : {"/continue", "/reject"}) {
    httplib::Request request;
    request.method = "POST";
    request.path = path;
    request.body = kHttpTestPayload;
    request.set_header("Expect", "100-continue");
    std::size_t uploaded = 0;
    request.progress_handler = [&](const httplib::Progress &progress) {
      uploaded = progress.uploaded;
      return true;
    };
    const auto response = client.send(request);
    REQUIRE(response);
    if (request.path == "/continue") {
      CHECK(response->status == kHttpOk);
      CHECK(response->body == "metadata");
      CHECK(uploaded == request.body.size());
    } else {
      CHECK(response->status == kHttpExpectationFailed);
      CHECK(uploaded == 0);
    }
  }
  server.stop();
  CHECK(server.error().empty());
}

TEST_CASE("HTTP content providers send fixed bodies") {
  metadata_server server;
  httplib::Client client("127.0.0.1", server.port());
  httplib::Request request;
  request.method = "POST";
  request.path = "/continue";
  request.set_header("Expect", "100-continue");
  request.content_length_ = kHttpTestPayload.size();
  request.content_provider_ = [](std::size_t offset, std::size_t length,
                                 const httplib::DataSink &sink) {
    if (offset > kHttpTestPayload.size() ||
        length > kHttpTestPayload.size() - offset) {
      return false;
    }
    const std::string chunk(kHttpTestPayload.substr(offset, length));
    return sink.write(chunk.data(), chunk.size());
  };
  httplib::DataSink unused_sink;
  CHECK_FALSE(
      request.content_provider_(kHttpTestPayload.size() + 1, 0, unused_sink));
  CHECK_FALSE(
      request.content_provider_(0, kHttpTestPayload.size() + 1, unused_sink));
  const auto response = client.send(request);
  REQUIRE(response);
  CHECK(response->status == kHttpOk);
  CHECK(response->body == "metadata");
  server.stop();
  CHECK(server.error().empty());
}

TEST_CASE("HTTP stop interrupts a cross-host redirect") {
  constexpr int kReadTimeoutSeconds = 5;
  constexpr int kRedirectPollAttempts = 300;
  constexpr auto kRedirectPollInterval = std::chrono::milliseconds(10);
  metadata_server server;
  httplib::Client client("127.0.0.1", server.port());
  client.set_follow_location(true);
  client.set_read_timeout(kReadTimeoutSeconds);
  client.set_direct_hostname_addr_map({{"redirect.test", "127.0.0.1"}});
  httplib::Result result;
  std::thread request_thread([&] {
    result = client.Get("/cross-redirect", {},
                        [](const char *, std::size_t) { return true; });
  });
  for (int attempt = 0; attempt < kRedirectPollAttempts && !server.waiting();
       ++attempt) {
    std::this_thread::sleep_for(kRedirectPollInterval);
  }
  const bool reached_redirect = server.waiting();
  client.stop();
  request_thread.join();
  CHECK(reached_redirect);
  CHECK_FALSE(result);
  server.stop();
  CHECK(server.error().empty());
}
#endif

TEST_CASE("ENA metadata parser validates fields and the requested run") {
  const std::string header =
      "run_accession\tlibrary_strategy\tlibrary_source\tlibrary_selection\t"
      "library_layout\texperiment_title\tscientific_name\tinstrument_platform\t"
      "instrument_model\tsample_alias\tsample_description\tsample_title\t"
      "study_title\tsubmission_accession\r\n";
  const std::string row =
      "SRR390728\tRNA-Seq\tTRANSCRIPTOMIC\tcDNA\tPAIRED\tA \"title\"\t"
      "Homo sapiens\tILLUMINA\tGA IIx\tHS0798\tDescription\t\tStudy\tSRA039051";
  const auto record =
      spring::parse_sra_metadata(header + row + "\r\n", "SRR390728");
  CHECK(record.at(0) == "SRR390728");
  CHECK(record.at(5) == "A \"title\"");
  CHECK(record.at(11).empty());
  CHECK(record.at(13) == "SRA039051");
  CHECK_THROWS_AS(spring::parse_sra_metadata(header, "SRR390728"),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::parse_sra_metadata(header + row, "SRR1"),
                  std::runtime_error);
  std::string repeated_row = header;
  repeated_row += row;
  repeated_row += '\n';
  repeated_row += row;
  CHECK_THROWS_AS(spring::parse_sra_metadata(repeated_row, "SRR390728"),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::parse_sra_metadata("wrong\n" + row, "SRR390728"),
                  std::runtime_error);
  CHECK_THROWS_AS(spring::fetch_sra_metadata({}), std::runtime_error);
}
