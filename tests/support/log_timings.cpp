#include "log_timings.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <regex>
#include <sstream>

namespace test_support {
namespace {

auto trim(const std::string &text) -> std::string {
  const auto is_space = [](char current) {
    return std::isspace(static_cast<unsigned char>(current)) != 0;
  };
  const auto begin = std::find_if_not(text.begin(), text.end(), is_space);
  const auto end =
      std::find_if_not(text.rbegin(), text.rend(), is_space).base();
  return begin < end ? std::string(begin, end) : std::string();
}

} // namespace

auto parse_step_timings(const std::string &output) -> StepTimings {
  constexpr auto kFlags = std::regex::ECMAScript | std::regex::icase;
  static const std::regex step(
      R"(^(Time for this step|Total time for compression|)"
      R"(Total time for decompression|Staging done\. Time):\s*)"
      R"((\d+(\.\d+)?)\s*s$)",
      kFlags);
  static const std::regex substage(
      R"(^(Reorder dictionary stage time|Dictionary stage time|)"
      R"(Reorder pass time|Reorder write time|MPHF build time|)"
      R"(Hash pass time):\s*(\d+(\.\d+)?)\s*s$)",
      kFlags);
  static const std::regex done(R"(^(.+?) done!$)");

  StepTimings steps;
  std::optional<std::string> pending;
  std::istringstream lines(output);
  std::string raw;
  while (std::getline(lines, raw)) {
    const std::string line = trim(raw);
    std::smatch match;
    // "Compression done!" is the overall banner, not a timed step.
    if (std::regex_match(line, match, done) &&
        line.rfind("Compression done", 0) != 0) {
      pending = trim(match[1].str());
    } else if (std::regex_match(line, match, substage)) {
      steps.emplace_back(match[1].str(), std::stod(match[2].str()));
    } else if (std::regex_match(line, match, step)) {
      std::string lower = match[1].str();
      std::transform(lower.begin(), lower.end(), lower.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      });
      std::optional<std::string> name = pending;
      if (lower == "total time for compression") {
        name = "TOTAL compression";
      } else if (lower == "total time for decompression") {
        name = "TOTAL decompression";
      } else if (lower.rfind("staging done", 0) == 0) {
        name = "Staging preprocess members";
      }
      if (name) {
        steps.emplace_back(*name, std::stod(match[2].str()));
        pending.reset();
      }
    }
  }
  return steps;
}

} // namespace test_support
