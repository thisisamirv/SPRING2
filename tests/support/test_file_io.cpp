#include "test_file_io.h"

#include "bounded_access.h"
#include "core_utils.h"
#include "doctest/doctest.h"
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>
#include <zlib.h>

namespace test_support {

auto read_file_binary(const std::filesystem::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  INFO("Unable to read file: " << path.string());
  REQUIRE(input.is_open());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

auto read_gzip_file_binary(const std::filesystem::path &path) -> std::string {
  const std::string compressed = read_file_binary(path);
  std::vector<Bytef> input(compressed.begin(), compressed.end());

  constexpr unsigned kGzipChunkBytes = 1U << 15U;
  constexpr int kGzipWindowBits = 16 + MAX_WBITS;
  std::array<Bytef, kGzipChunkBytes> buffer{};

  z_stream stream{};
  stream.next_in = input.data();
  stream.avail_in = static_cast<uInt>(input.size());

  if (inflateInit2(&stream, kGzipWindowBits) != Z_OK) {
    throw std::runtime_error("Failed to initialize gzip inflater.");
  }

  std::string output;
  while (true) {
    stream.next_out = buffer.data();
    stream.avail_out = static_cast<uInt>(buffer.size());

    const int status = inflate(&stream, Z_NO_FLUSH);
    const std::size_t produced = buffer.size() - stream.avail_out;
    if (produced != 0) {
      output.append(spring::byte_ptr(buffer.data()), produced);
    }

    if (status == Z_STREAM_END) {
      std::size_t offset =
          input.size() - static_cast<std::size_t>(stream.avail_in);
      inflateEnd(&stream);

      while (offset < input.size() && spring::at(input, offset) == 0) {
        ++offset;
      }

      if (offset == input.size()) {
        break;
      }

      stream = {};
      stream.next_in = spring::offset_data(input, offset);
      stream.avail_in = static_cast<uInt>(input.size() - offset);
      if (inflateInit2(&stream, kGzipWindowBits) != Z_OK) {
        throw std::runtime_error("Failed to initialize gzip inflater.");
      }
      continue;
    }

    if (status != Z_OK) {
      inflateEnd(&stream);
      throw std::runtime_error("Failed to inflate gzip data.");
    }
  }

  return output;
}

} // namespace test_support
