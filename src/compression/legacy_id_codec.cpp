#include "legacy_id_codec.h"

#include "bounded_access.h"

#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace spring {
namespace {

constexpr uint8_t kLegacyIdAlpha = 0;
constexpr uint8_t kLegacyIdDigit = 1;
constexpr uint8_t kLegacyIdChar = 2;
constexpr uint8_t kLegacyIdMatch = 3;
constexpr uint8_t kLegacyIdZeros = 4;
constexpr uint8_t kLegacyIdDelta = 5;
constexpr uint8_t kLegacyIdEnd = 6;

constexpr uint32_t kLegacyArithmeticWordLength = 26;
constexpr size_t kMaxLegacyIdTokens = 1024;
constexpr uint32_t kLegacyByteAlphabet = 256;
constexpr uint32_t kLegacyTokenAlphabet = 10;
constexpr uint32_t kLegacyModelStep = 10;
constexpr uint32_t kLegacyIntegerBytes = 4;
constexpr uint32_t kShiftBit = 1U;
constexpr uint32_t kLegacyByteBits = std::numeric_limits<uint8_t>::digits;
constexpr uint32_t kDecimalBase = 10;
constexpr uint32_t kLegacyModelRescaleLimit = 1U << 20U;
constexpr uint8_t kUnderflowLowerPrefix = 0x01;
constexpr uint8_t kUnderflowUpperPrefix = 0x02;

struct model_settings {
  uint32_t alphabet_card;
  uint32_t rescale_limit;
  uint32_t step_size;
};

struct arithmetic_window {
  uint32_t lower;
  uint32_t upper;
  uint32_t total;
};

class bit_reader {
public:
  explicit bit_reader(std::string_view bytes) : bytes_(bytes) {}

  auto read_bit() -> uint8_t {
    if (byte_offset_ >= bytes_.size()) {
      throw std::runtime_error("Truncated legacy Spring ID stream.");
    }
    const auto byte =
        static_cast<uint32_t>(static_cast<uint8_t>(bytes_.at(byte_offset_)));
    const auto shift =
        kLegacyByteBits - 1U - static_cast<uint32_t>(bit_offset_);
    const auto bit = static_cast<uint8_t>((byte >> shift) & kShiftBit);
    ++bit_offset_;
    if (bit_offset_ == kLegacyByteBits) {
      bit_offset_ = 0;
      ++byte_offset_;
    }
    return bit;
  }

  auto read_bits(const uint8_t bit_count) -> uint32_t {
    uint32_t value = 0;
    for (int bit = static_cast<int>(bit_count) - 1; bit >= 0; --bit) {
      value |= static_cast<uint32_t>(read_bit()) << static_cast<uint32_t>(bit);
    }
    return value;
  }

private:
  std::string_view bytes_;
  size_t byte_offset_ = 0;
  uint8_t bit_offset_ = 0;
};

class arithmetic_decoder {
public:
  explicit arithmetic_decoder(std::string_view bytes)
      : reader_(bytes), t_(reader_.read_bits(kLegacyArithmeticWordLength)) {}

  [[nodiscard]] auto symbol_range(const uint32_t symbol_count) const
      -> uint32_t {
    const uint64_t range = static_cast<uint64_t>(u_) - l_ + 1;
    const uint64_t tag_gap = static_cast<uint64_t>(t_) - l_ + 1;
    return static_cast<uint32_t>(((tag_gap * symbol_count) - 1) / range);
  }

  void advance(const arithmetic_window window) {
    const uint64_t range = static_cast<uint64_t>(u_) - l_ + 1;
    const uint32_t msb_shift = kLegacyArithmeticWordLength - 1;
    const uint32_t smsb_shift = kLegacyArithmeticWordLength - 2;
    const uint32_t msb_clear_mask = (kShiftBit << msb_shift) - 1;

    u_ = l_ + static_cast<uint32_t>((range * window.upper) / window.total) - 1;
    l_ = l_ + static_cast<uint32_t>((range * window.lower) / window.total);

    auto msb_l = static_cast<uint8_t>(l_ >> msb_shift);
    auto msb_u = static_cast<uint8_t>(u_ >> msb_shift);
    bool e1_e2 = msb_l == msb_u;
    bool e3 = false;
    if (!e1_e2) {
      const auto smsb_l = static_cast<uint8_t>(l_ >> smsb_shift);
      const auto smsb_u = static_cast<uint8_t>(u_ >> smsb_shift);
      e3 = smsb_l == kUnderflowLowerPrefix && smsb_u == kUnderflowUpperPrefix;
    }

    while (e1_e2 || e3) {
      if (e1_e2) {
        l_ = (l_ & msb_clear_mask) << kShiftBit;
        u_ = ((u_ & msb_clear_mask) << kShiftBit) + 1;
        t_ = ((t_ & msb_clear_mask) << kShiftBit) + reader_.read_bit();
      } else {
        l_ = (l_ << kShiftBit) & msb_clear_mask;
        u_ = (((u_ << kShiftBit) & msb_clear_mask) | (kShiftBit << msb_shift)) +
             1;
        t_ = (((t_ & msb_clear_mask) << kShiftBit) ^ (kShiftBit << msb_shift)) +
             reader_.read_bit();
      }

      msb_l = static_cast<uint8_t>(l_ >> msb_shift);
      msb_u = static_cast<uint8_t>(u_ >> msb_shift);
      e1_e2 = msb_l == msb_u;
      e3 = false;
      if (!e1_e2) {
        const auto smsb_l = static_cast<uint8_t>(l_ >> smsb_shift);
        const auto smsb_u = static_cast<uint8_t>(u_ >> smsb_shift);
        e3 = smsb_l == kUnderflowLowerPrefix && smsb_u == kUnderflowUpperPrefix;
      }
    }
  }

private:
  bit_reader reader_;
  uint32_t l_ = 0;
  uint32_t u_ = (kShiftBit << kLegacyArithmeticWordLength) - 1;
  uint32_t t_ = 0;
};

struct stream_model {
  std::vector<uint32_t> counts;
  uint32_t alphabet_card = 0;
  uint32_t step = 0;
  uint32_t total = 0;
  uint32_t rescale = 0;
};

using model_array = std::vector<stream_model>;

auto make_stream_model(const model_settings &settings) -> stream_model {
  return {
      .counts = std::vector<uint32_t>(settings.alphabet_card, 1),
      .alphabet_card = settings.alphabet_card,
      .step = settings.step_size,
      .total = settings.alphabet_card,
      .rescale = settings.rescale_limit,
  };
}

auto make_model_array(const uint32_t context_size,
                      const model_settings &settings) -> model_array {
  model_array models;
  models.reserve(context_size);
  for (uint32_t i = 0; i < context_size; ++i) {
    models.push_back(make_stream_model(settings));
  }
  return models;
}

void update_model(stream_model &model, const uint32_t symbol) {
  model.counts.at(symbol) += model.step;
  model.total += model.step;
  if (model.total < model.rescale) {
    return;
  }

  model.total = 0;
  for (uint32_t &count : model.counts) {
    count = (count >> kShiftBit) + kShiftBit;
    model.total += count;
  }
}

auto read_value(arithmetic_decoder &decoder, stream_model &model) -> uint32_t {
  const uint32_t target = decoder.symbol_range(model.total);
  uint32_t cumulative = 0;
  uint32_t symbol = 0;
  for (; symbol < model.alphabet_card; ++symbol) {
    cumulative += model.counts.at(symbol);
    if (target < cumulative) {
      break;
    }
  }
  if (symbol >= model.alphabet_card) {
    throw std::runtime_error("Corrupt legacy Spring ID stream.");
  }

  uint32_t lower = 0;
  for (uint32_t i = 0; i < symbol; ++i) {
    lower += model.counts.at(i);
  }
  decoder.advance({.lower = lower, .upper = cumulative, .total = model.total});
  update_model(model, symbol);
  return symbol;
}

struct legacy_id_models {
  model_array alpha_len;
  model_array alpha_value;
  model_array chars;
  model_array integer;
  model_array delta;
  model_array zero_run;
  model_array token_type;
};

auto make_legacy_id_models(const uint32_t rescale_limit) -> legacy_id_models {
  const model_settings byte_model{
      .alphabet_card = kLegacyByteAlphabet,
      .rescale_limit = rescale_limit,
      .step_size = kLegacyModelStep,
  };
  const model_settings token_model{
      .alphabet_card = kLegacyTokenAlphabet,
      .rescale_limit = rescale_limit,
      .step_size = kLegacyModelStep,
  };
  return {
      .alpha_len = make_model_array(kMaxLegacyIdTokens, byte_model),
      .alpha_value = make_model_array(kMaxLegacyIdTokens, byte_model),
      .chars = make_model_array(kMaxLegacyIdTokens, byte_model),
      .integer = make_model_array(kMaxLegacyIdTokens * kLegacyIntegerBytes,
                                  byte_model),
      .delta = make_model_array(kMaxLegacyIdTokens, byte_model),
      .zero_run = make_model_array(kMaxLegacyIdTokens, byte_model),
      .token_type = make_model_array(kMaxLegacyIdTokens, token_model),
  };
}

auto parse_decimal_token(const std::string &read_id, const uint32_t offset,
                         const uint32_t length) -> uint32_t {
  if (static_cast<size_t>(offset) + length > read_id.size()) {
    throw std::runtime_error("Corrupt legacy Spring ID token reference.");
  }
  uint32_t value = 0;
  for (uint32_t i = 0; i < length; ++i) {
    const char ch = read_id.at(static_cast<size_t>(offset) + i);
    if (std::isdigit(static_cast<unsigned char>(ch)) == 0) {
      throw std::runtime_error("Corrupt legacy Spring digit token.");
    }
    value = (value * kDecimalBase) + static_cast<uint32_t>(ch - '0');
  }
  return value;
}

void decompress_one_legacy_id(
    arithmetic_decoder &decoder, legacy_id_models &models, std::string &read_id,
    std::string &prev_id,
    std::array<uint32_t, kMaxLegacyIdTokens> &prev_token_offsets,
    std::array<uint32_t, kMaxLegacyIdTokens> &prev_token_lengths) {
  read_id.clear();

  uint32_t token_index = 0;
  for (;;) {
    if (token_index >= kMaxLegacyIdTokens) {
      throw std::runtime_error("Legacy Spring ID exceeds token limit.");
    }

    const uint32_t token =
        read_value(decoder, models.token_type.at(token_index));
    if (token == kLegacyIdEnd) {
      break;
    }

    const auto token_offset = static_cast<uint32_t>(read_id.size());
    uint32_t token_length = 0;
    switch (token) {
    case kLegacyIdMatch: {
      token_length = prev_token_lengths.at(token_index);
      const uint32_t prev_offset = prev_token_offsets.at(token_index);
      if (static_cast<size_t>(prev_offset) + token_length > prev_id.size()) {
        throw std::runtime_error("Corrupt legacy Spring match token.");
      }
      read_id.append(prev_id, prev_offset, token_length);
      break;
    }
    case kLegacyIdAlpha: {
      token_length = read_value(decoder, models.alpha_len.at(token_index));
      read_id.reserve(read_id.size() + token_length);
      for (uint32_t i = 0; i < token_length; ++i) {
        read_id.push_back(static_cast<char>(
            read_value(decoder, models.alpha_value.at(token_index))));
      }
      break;
    }
    case kLegacyIdDigit: {
      uint32_t value = 0;
      const uint32_t base_index = token_index * kLegacyIntegerBytes;
      value |= read_value(decoder, models.integer.at(base_index));
      value |= read_value(decoder, models.integer.at(base_index + 1))
               << kLegacyByteBits;
      value |= read_value(decoder, models.integer.at(base_index + 2))
               << (2U * kLegacyByteBits);
      value |= read_value(decoder, models.integer.at(base_index + 3))
               << (3U * kLegacyByteBits);
      const std::string digits = std::to_string(value);
      token_length = static_cast<uint32_t>(digits.size());
      read_id.append(digits);
      break;
    }
    case kLegacyIdDelta: {
      const uint32_t prev_offset = prev_token_offsets.at(token_index);
      const uint32_t prev_length = prev_token_lengths.at(token_index);
      const uint32_t delta = read_value(decoder, models.delta.at(token_index));
      const uint32_t value =
          parse_decimal_token(prev_id, prev_offset, prev_length) + delta;
      const std::string digits = std::to_string(value);
      token_length = static_cast<uint32_t>(digits.size());
      read_id.append(digits);
      break;
    }
    case kLegacyIdZeros: {
      token_length = read_value(decoder, models.zero_run.at(token_index));
      read_id.append(token_length, '0');
      break;
    }
    case kLegacyIdChar: {
      read_id.push_back(
          static_cast<char>(read_value(decoder, models.chars.at(token_index))));
      token_length = 1;
      break;
    }
    default:
      throw std::runtime_error("Corrupt legacy Spring token type.");
    }

    prev_token_offsets.at(token_index) = token_offset;
    prev_token_lengths.at(token_index) = token_length;
    ++token_index;
  }

  if (token_index == 0) {
    prev_token_offsets.fill(0);
    prev_token_lengths.fill(0);
  }
  prev_id = read_id;
}

} // namespace

void decompress_legacy_id_block_bytes(std::string_view input_bytes,
                                      std::string *id_array,
                                      const uint32_t num_ids) {
  if (num_ids == 0) {
    return;
  }

  arithmetic_decoder decoder(input_bytes);
  legacy_id_models models = make_legacy_id_models(kLegacyModelRescaleLimit);
  std::string prev_id;
  std::array<uint32_t, kMaxLegacyIdTokens> prev_token_offsets{};
  std::array<uint32_t, kMaxLegacyIdTokens> prev_token_lengths{};
  const std::span<std::string> ids(id_array, num_ids);

  for (uint32_t i = 0; i < num_ids; ++i) {
    decompress_one_legacy_id(decoder, models, spring::at(ids, i), prev_id,
                             prev_token_offsets, prev_token_lengths);
  }
}

} // namespace spring
