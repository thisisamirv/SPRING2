#ifndef SPRING_DEV_GZIP_INPUT_H_
#define SPRING_DEV_GZIP_INPUT_H_

#include <zlib.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace spring::dev {

class GzipInput {
public:
  explicit GzipInput(const std::filesystem::path &path)
      : file_(gzopen(path.string().c_str(), "rb")), path_(path.string()) {
    if (file_ == nullptr) {
      throw std::runtime_error("Cannot open " + path_);
    }
    if (gzbuffer(file_, 1024U * 1024U) != 0) {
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
      std::array<char, 65536> bytes{};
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

} // namespace spring::dev

#endif
