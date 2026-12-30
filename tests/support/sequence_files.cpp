#include "sequence_files.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#include <zlib.h>

namespace test_support {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t kIoChunk = std::size_t{1024} * 1024;

// Reads plain or gzip-compressed files; zlib passes plain data through.
class InputFile {
public:
  explicit InputFile(const fs::path &path)
      : file_(gzopen(path.string().c_str(), "rb")), name_(path.string()) {
    if (file_ == nullptr) {
      throw std::runtime_error("Cannot open " + name_);
    }
  }
  InputFile(const InputFile &) = delete;
  auto operator=(const InputFile &) -> InputFile & = delete;
  InputFile(InputFile &&) = delete;
  auto operator=(InputFile &&) -> InputFile & = delete;
  ~InputFile() { gzclose(file_); }

  auto read(char *data, std::size_t size) -> std::size_t {
    const int count = gzread(file_, data, static_cast<unsigned>(size));
    if (count < 0) {
      throw std::runtime_error("Cannot read " + name_);
    }
    return static_cast<std::size_t>(count);
  }

  // Reads one line without its terminator; false at end of file.
  auto line(std::string &out) -> bool {
    out.clear();
    bool any = false;
    while (true) {
      if (position_ == length_) {
        length_ = read(buffer_.data(), buffer_.size());
        position_ = 0;
        if (length_ == 0) {
          break;
        }
      }
      any = true;
      const char current = buffer_.at(position_++);
      if (current == '\n') {
        break;
      }
      out += current;
    }
    while (!out.empty() && out.back() == '\r') {
      out.pop_back();
    }
    return any;
  }

private:
  gzFile file_;
  std::string name_;
  std::vector<char> buffer_ = std::vector<char>(kIoChunk);
  std::size_t position_ = 0;
  std::size_t length_ = 0;
};

} // namespace

auto max_read_length(const fs::path &fastq) -> std::size_t {
  InputFile input(fastq);
  std::string line;
  std::size_t longest = 0;
  for (std::size_t index = 0; input.line(line); ++index) {
    if (index % 4 == 1) {
      longest = std::max(longest, line.size());
    }
  }
  return longest;
}

auto decompressed_size(const fs::path &path) -> std::int64_t {
  if (path.extension() != ".gz") {
    return static_cast<std::int64_t>(fs::file_size(path));
  }
  InputFile input(path);
  std::vector<char> buffer(kIoChunk);
  std::int64_t total = 0;
  while (const std::size_t count = input.read(buffer.data(), buffer.size())) {
    total += static_cast<std::int64_t>(count);
  }
  return total;
}

auto fastq_match(const std::vector<fs::path> &inputs,
                 const std::vector<fs::path> &outputs) -> bool {
  if (inputs.size() != outputs.size()) {
    return false;
  }
  for (std::size_t file = 0; file < inputs.size(); ++file) {
    if (!fs::exists(outputs.at(file))) {
      return false;
    }
    InputFile expected(inputs.at(file));
    InputFile actual(outputs.at(file));
    std::string left;
    std::string right;
    for (std::size_t index = 0;; ++index) {
      const bool has_left = expected.line(left);
      if (has_left != actual.line(right)) {
        return false;
      }
      if (!has_left) {
        break;
      }
      const bool separators = index % 4 == 2 && !left.empty() &&
                              !right.empty() && left.front() == '+' &&
                              right.front() == '+';
      if (!separators && left != right) {
        return false;
      }
    }
  }
  return true;
}

} // namespace test_support
