#include "compile_database.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// shellapi.h uses types declared by windows.h.
#include <shellapi.h>
#endif

namespace spring::dev::tidy {
namespace {
namespace fs = std::filesystem;
using test_support::Json;

auto lowercase(std::string text) -> std::string {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return text;
}

auto is_pch_path(const std::string &argument) -> bool {
  const auto lower = lowercase(argument);
  return lower.find("cmake_pch.h") != std::string::npos;
}

auto argument_array(const std::vector<std::string> &arguments) -> Json {
  Json::Array result;
  result.reserve(arguments.size());
  for (const auto &argument : arguments) {
    result.emplace_back(argument);
  }
  return Json(std::move(result));
}

auto string_arguments(const Json &arguments) -> std::vector<std::string> {
  std::vector<std::string> result;
  for (const auto &item : arguments.items()) {
    if (!item.is_string()) {
      throw std::runtime_error("Compile command arguments must be strings.");
    }
    result.push_back(item.string());
  }
  return result;
}

auto text_field(const Json &object, const std::string &key) -> std::string {
  const auto *value = object.find(key);
  if (value == nullptr) {
    return {};
  }
  if (!value->is_string()) {
    throw std::runtime_error("Compile database field '" + key +
                             "' must be a string.");
  }
  return value->string();
}

#ifdef _WIN32
auto widen(const std::string &input) -> std::wstring {
  if (input.empty()) {
    return {};
  }
  const int count =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                          static_cast<int>(input.size()), nullptr, 0);
  if (count <= 0) {
    throw std::runtime_error("Compile command is not valid UTF-8.");
  }
  std::wstring result(static_cast<std::size_t>(count), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                          static_cast<int>(input.size()), result.data(),
                          count) != count) {
    throw std::runtime_error("Cannot decode compile command.");
  }
  return result;
}

auto narrow(const std::wstring &input) -> std::string {
  if (input.empty()) {
    return {};
  }
  const int count = WideCharToMultiByte(
      CP_UTF8, WC_ERR_INVALID_CHARS, input.data(),
      static_cast<int>(input.size()), nullptr, 0, nullptr, nullptr);
  if (count <= 0) {
    throw std::runtime_error("Cannot encode compile argument.");
  }
  std::string result(static_cast<std::size_t>(count), '\0');
  if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(),
                          static_cast<int>(input.size()), result.data(), count,
                          nullptr, nullptr) != count) {
    throw std::runtime_error("Cannot encode compile argument.");
  }
  return result;
}
#endif
} // namespace

auto split_command(const std::string &command) -> std::vector<std::string> {
#ifdef _WIN32
  const auto wide = widen(command);
  int count = 0;
  auto **arguments = CommandLineToArgvW(wide.c_str(), &count);
  if (arguments == nullptr) {
    throw std::runtime_error("Cannot split Windows compile command.");
  }
  const auto release = [](LPWSTR *value) { LocalFree(value); };
  std::unique_ptr<LPWSTR, decltype(release)> guard(arguments, release);
  std::vector<std::string> result;
  for (int index = 0; index < count; ++index) {
    result.push_back(narrow(arguments[index]));
  }
  return result;
#else
  std::vector<std::string> result;
  std::string current;
  char quote = '\0';
  bool started = false;
  for (std::size_t index = 0; index < command.size(); ++index) {
    const char ch = command[index];
    if (quote == '\0' && std::isspace(static_cast<unsigned char>(ch)) != 0) {
      if (started) {
        result.push_back(std::move(current));
        current.clear();
        started = false;
      }
    } else if (ch == quote && quote != '\0') {
      quote = '\0';
    } else if (quote == '\0' && (ch == '\'' || ch == '"')) {
      quote = ch;
      started = true;
    } else if (ch == '\\' && quote != '\'') {
      if (++index >= command.size()) {
        throw std::runtime_error("No escaped character");
      }
      const char next = command[index];
      if (quote == '"' && next != '"' && next != '\\') {
        current += '\\';
      }
      current += next;
      started = true;
    } else {
      current += ch;
      started = true;
    }
  }
  if (quote != '\0') {
    throw std::runtime_error("No closing quotation");
  }
  if (started) {
    result.push_back(std::move(current));
  }
  return result;
#endif
}

auto sanitize_arguments(const std::vector<std::string> &arguments)
    -> std::vector<std::string> {
  std::vector<std::string> result;
  for (std::size_t index = 0; index < arguments.size();) {
    const auto &argument = arguments[index];
    if (argument == "-fmodules-ts" ||
        argument == "-fno-keep-inline-dllexport" ||
        argument.starts_with("-fmodule-mapper=") ||
        argument.starts_with("-fdeps-format=")) {
      ++index;
      continue;
    }
    if ((argument == "-include" || argument == "-include-pch") &&
        index + 1 < arguments.size() && is_pch_path(arguments[index + 1])) {
      index += 2;
      continue;
    }
    if (argument == "-Xclang" && index + 1 < arguments.size()) {
      const auto &next = arguments[index + 1];
      if (next == "-include" || next == "-include-pch") {
        if (index + 3 < arguments.size() && arguments[index + 2] == "-Xclang" &&
            is_pch_path(arguments[index + 3])) {
          index += 4;
        } else {
          index += 2;
        }
        continue;
      }
      if (is_pch_path(next)) {
        index += 2;
        continue;
      }
    }
    if (is_pch_path(argument)) {
      ++index;
      continue;
    }
    result.push_back(argument);
    ++index;
  }
  return result;
}

auto normalize_path(const fs::path &path) -> std::string {
  const auto normalized =
      fs::weakly_canonical(fs::absolute(path)).generic_string();
#ifdef _WIN32
  return lowercase(normalized);
#else
  return normalized;
#endif
}

auto read_compile_database(const fs::path &source) -> Json {
  std::ifstream input(source, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Cannot open compile database: " +
                             source.string());
  }
  const std::string text{std::istreambuf_iterator<char>(input),
                         std::istreambuf_iterator<char>()};
  if (input.bad()) {
    throw std::runtime_error("Cannot read compile database: " +
                             source.string());
  }
  auto entries = Json::parse(text);
  if (!entries.is_array()) {
    throw std::runtime_error("Compile database is not an array: " +
                             source.string());
  }
  if (std::any_of(entries.items().begin(), entries.items().end(),
                  [](const auto &entry) { return !entry.is_object(); })) {
    throw std::runtime_error("Compile database entry is not an object.");
  }
  return entries;
}

auto compile_database_uses_clang_cl(const Json &entries) -> bool {
  if (!entries.is_array()) {
    throw std::runtime_error("Compile database is not an array.");
  }
  if (entries.items().empty()) {
    return false;
  }
  const auto &first = entries.items().front();
  if (!first.is_object()) {
    throw std::runtime_error("Compile database entry is not an object.");
  }
  std::vector<std::string> arguments;
  const auto *value = first.find("arguments");
  if (value != nullptr && (!value->is_array() || !value->items().empty())) {
    if (!value->is_array()) {
      throw std::runtime_error("Compiler arguments must be an array.");
    }
    arguments = string_arguments(*value);
  } else {
    const auto command = text_field(first, "command");
    if (command.empty()) {
      throw std::runtime_error("Missing compiler command in compile database.");
    }
    arguments = split_command(command);
  }
  if (arguments.empty()) {
    throw std::runtime_error("Missing compiler command in compile database.");
  }
  return lowercase(fs::path(arguments.front()).filename().string())
             .find("clang-cl") != std::string::npos;
}

auto sanitize_compile_database(Json entries) -> CompileDatabase {
  if (!entries.is_array()) {
    throw std::runtime_error("Compile database is not an array.");
  }
  for (auto &entry : entries.items()) {
    if (!entry.is_object()) {
      throw std::runtime_error("Compile database entry is not an object.");
    }
    if (const auto *args = entry.find("arguments");
        args != nullptr && args->is_array()) {
      entry.set("arguments",
                argument_array(sanitize_arguments(string_arguments(*args))));
      continue;
    }
    const auto *command = entry.find("command");
    if (command != nullptr && command->is_string() &&
        !command->string().empty()) {
      try {
        auto arguments = sanitize_arguments(split_command(command->string()));
        entry.erase("command");
        entry.set("arguments", argument_array(arguments));
      } catch (const std::runtime_error &error) {
        const auto file = text_field(entry, "file");
        std::cerr << "Warning: leaving unsanitized compile command for "
                  << (file.empty() ? "<unknown>" : file) << ": " << error.what()
                  << '\n';
      }
    }
  }
  std::map<std::string, std::string> fingerprints;
  for (const auto &entry : entries.items()) {
    const auto file = text_field(entry, "file");
    if (file.empty()) {
      continue;
    }
    const auto directory = text_field(entry, "directory");
    fs::path path(file);
    if (!path.is_absolute() && !directory.empty()) {
      path = fs::path(directory) / path;
    }
    auto &fingerprint = fingerprints[normalize_path(path)];
    if (!fingerprint.empty()) {
      fingerprint += '\n';
    }
    fingerprint += entry.dump();
  }
  return {std::move(entries), std::move(fingerprints)};
}

} // namespace spring::dev::tidy
