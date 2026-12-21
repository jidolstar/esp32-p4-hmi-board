#include "hmi/json/json_reader.hpp"

#include <cstring>

namespace hmi::json {
namespace {

bool is_space(char value) noexcept {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r';
}

bool is_digit(char value) noexcept { return value >= '0' && value <= '9'; }

int hex_value(char value) noexcept {
  if (value >= '0' && value <= '9') {
    return value - '0';
  }
  if (value >= 'a' && value <= 'f') {
    return value - 'a' + 10;
  }
  if (value >= 'A' && value <= 'F') {
    return value - 'A' + 10;
  }
  return -1;
}

// `text[offset]`부터 4자리 16진수를 읽는다.
bool read_hex4(std::string_view text, std::size_t offset, std::uint32_t& value) noexcept {
  if (offset + 4U > text.size()) {
    return false;
  }
  value = 0U;
  for (std::size_t index = 0U; index < 4U; ++index) {
    const int digit = hex_value(text[offset + index]);
    if (digit < 0) {
      return false;
    }
    value = (value << 4U) | static_cast<std::uint32_t>(digit);
  }
  return true;
}

bool is_high_surrogate(std::uint32_t value) noexcept {
  return value >= 0xD800U && value <= 0xDBFFU;
}

bool is_low_surrogate(std::uint32_t value) noexcept {
  return value >= 0xDC00U && value <= 0xDFFFU;
}

/**
 * 문자열 원문을 앞에서부터 UTF-8 byte 묶음(코드 포인트 하나 또는 원문 byte 하나)으로 푼다.
 * `scan_string`이 문법을 검사한 원문만 받으므로 실패는 내부 오류일 때뿐이다.
 */
class StringDecoder {
 public:
  explicit StringDecoder(std::string_view raw) noexcept : raw_(raw) {}

  [[nodiscard]] bool done() const noexcept { return offset_ >= raw_.size(); }

  // 다음 묶음을 `bytes`에 쓰고 길이를 돌려준다. 실패하면 0이다.
  std::size_t next(char (&bytes)[4]) noexcept {
    const char value = raw_[offset_];
    if (value != '\\') {
      bytes[0] = value;
      ++offset_;
      return 1U;
    }
    if (offset_ + 1U >= raw_.size()) {
      return 0U;
    }
    const char kind = raw_[offset_ + 1U];
    offset_ += 2U;
    switch (kind) {
      case '"':
      case '\\':
      case '/':
        bytes[0] = kind;
        return 1U;
      case 'b':
        bytes[0] = '\b';
        return 1U;
      case 'f':
        bytes[0] = '\f';
        return 1U;
      case 'n':
        bytes[0] = '\n';
        return 1U;
      case 'r':
        bytes[0] = '\r';
        return 1U;
      case 't':
        bytes[0] = '\t';
        return 1U;
      case 'u':
        return unicode(bytes);
      default:
        return 0U;
    }
  }

 private:
  std::size_t unicode(char (&bytes)[4]) noexcept {
    std::uint32_t code = 0U;
    if (!read_hex4(raw_, offset_, code)) {
      return 0U;
    }
    offset_ += 4U;
    if (is_high_surrogate(code)) {
      std::uint32_t low = 0U;
      if (offset_ + 6U > raw_.size() || raw_[offset_] != '\\' ||
          raw_[offset_ + 1U] != 'u' || !read_hex4(raw_, offset_ + 2U, low) ||
          !is_low_surrogate(low)) {
        return 0U;
      }
      offset_ += 6U;
      code = 0x10000U + ((code - 0xD800U) << 10U) + (low - 0xDC00U);
    } else if (is_low_surrogate(code)) {
      return 0U;
    }
    if (code < 0x80U) {
      bytes[0] = static_cast<char>(code);
      return 1U;
    }
    if (code < 0x800U) {
      bytes[0] = static_cast<char>(0xC0U | (code >> 6U));
      bytes[1] = static_cast<char>(0x80U | (code & 0x3FU));
      return 2U;
    }
    if (code < 0x10000U) {
      bytes[0] = static_cast<char>(0xE0U | (code >> 12U));
      bytes[1] = static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
      bytes[2] = static_cast<char>(0x80U | (code & 0x3FU));
      return 3U;
    }
    bytes[0] = static_cast<char>(0xF0U | (code >> 18U));
    bytes[1] = static_cast<char>(0x80U | ((code >> 12U) & 0x3FU));
    bytes[2] = static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
    bytes[3] = static_cast<char>(0x80U | (code & 0x3FU));
    return 4U;
  }

  std::string_view raw_{};
  std::size_t offset_ = 0U;
};

// 원문 byte(escape 아님)가 UTF-8 다중 byte 문자의 첫 byte면 그 문자의 전체 길이를 돌려준다.
std::size_t utf8_sequence_length(unsigned char lead) noexcept {
  if (lead >= 0xF0U) {
    return 4U;
  }
  if (lead >= 0xE0U) {
    return 3U;
  }
  if (lead >= 0xC0U) {
    return 2U;
  }
  return 1U;
}

}  // namespace

Reader::Reader(const char* data, std::size_t length) noexcept
    : data_(data), length_(data == nullptr ? 0U : length), error_offset_(length_) {}

Token Reader::fail(Error error, std::size_t offset) noexcept {
  token_ = Token::error;
  error_ = error;
  error_offset_ = offset;
  return token_;
}

void Reader::skip_space() noexcept {
  while (position_ < length_ && is_space(data_[position_])) {
    ++position_;
  }
}

void Reader::after_value() noexcept {
  expect_ = depth_ == 0U ? Expect::done : Expect::comma_or_end;
}

Token Reader::next() noexcept {
  if (token_ == Token::error) {
    return token_;
  }
  if (token_ == Token::end) {
    return token_;
  }
  skip_space();
  switch (expect_) {
    case Expect::done:
      if (position_ < length_) {
        return fail(Error::trailing_data, position_);
      }
      token_ = Token::end;
      return token_;
    case Expect::colon_then_value:
      if (position_ >= length_) {
        return fail(Error::unexpected_end, position_);
      }
      if (data_[position_] != ':') {
        return fail(Error::unexpected_character, position_);
      }
      ++position_;
      skip_space();
      return read_value();
    case Expect::value:
      return read_value();
    case Expect::value_or_end:
      if (position_ < length_ && data_[position_] == ']') {
        return close('[');
      }
      return read_value();
    case Expect::key_or_end:
      if (position_ < length_ && data_[position_] == '}') {
        return close('{');
      }
      return read_key();
    case Expect::key:
      return read_key();
    case Expect::comma_or_end: {
      if (position_ >= length_) {
        return fail(Error::unexpected_end, position_);
      }
      const char container = stack_[depth_ - 1U];
      const char value = data_[position_];
      if (value == ',') {
        ++position_;
        skip_space();
        return container == '{' ? read_key() : read_value();
      }
      if ((container == '{' && value == '}') || (container == '[' && value == ']')) {
        return close(container);
      }
      return fail(Error::unexpected_character, position_);
    }
  }
  return fail(Error::unexpected_character, position_);
}

Token Reader::close(char container) noexcept {
  ++position_;
  --depth_;
  token_ = container == '{' ? Token::end_object : Token::end_array;
  after_value();
  return token_;
}

Token Reader::read_key() noexcept {
  if (position_ >= length_) {
    return fail(Error::unexpected_end, position_);
  }
  if (data_[position_] != '"') {
    return fail(Error::unexpected_character, position_);
  }
  if (!scan_string()) {
    return token_;
  }
  token_ = Token::key;
  expect_ = Expect::colon_then_value;
  return token_;
}

Token Reader::read_value() noexcept {
  if (position_ >= length_) {
    return fail(Error::unexpected_end, position_);
  }
  const char value = data_[position_];
  if (value == '{' || value == '[') {
    if (depth_ >= kMaxDepth) {
      return fail(Error::too_deep, position_);
    }
    stack_[depth_++] = value;
    ++position_;
    token_ = value == '{' ? Token::begin_object : Token::begin_array;
    expect_ = value == '{' ? Expect::key_or_end : Expect::value_or_end;
    return token_;
  }
  if (value == '"') {
    if (!scan_string()) {
      return token_;
    }
    token_ = Token::string;
  } else if (value == '-' || is_digit(value)) {
    if (!scan_number()) {
      return token_;
    }
    token_ = Token::number;
  } else if (value == 't') {
    if (!scan_literal("true")) {
      return token_;
    }
    token_ = Token::literal_true;
  } else if (value == 'f') {
    if (!scan_literal("false")) {
      return token_;
    }
    token_ = Token::literal_false;
  } else if (value == 'n') {
    if (!scan_literal("null")) {
      return token_;
    }
    token_ = Token::literal_null;
  } else {
    return fail(Error::unexpected_character, position_);
  }
  after_value();
  return token_;
}

bool Reader::scan_string() noexcept {
  // 여는 따옴표 다음부터 닫는 따옴표 전까지가 원문이다.
  const std::size_t begin = position_ + 1U;
  std::size_t index = begin;
  bool escaped = false;
  while (true) {
    if (index >= length_) {
      fail(Error::unexpected_end, index);
      return false;
    }
    const char value = data_[index];
    if (value == '"') {
      break;
    }
    if (static_cast<unsigned char>(value) < 0x20U) {
      fail(Error::invalid_string, index);
      return false;
    }
    if (value != '\\') {
      ++index;
      continue;
    }
    escaped = true;
    if (index + 1U >= length_) {
      fail(Error::unexpected_end, index);
      return false;
    }
    const char kind = data_[index + 1U];
    if (kind == 'u') {
      const std::string_view text(data_, length_);
      std::uint32_t code = 0U;
      if (!read_hex4(text, index + 2U, code)) {
        fail(Error::invalid_escape, index);
        return false;
      }
      index += 6U;
      if (is_low_surrogate(code)) {
        fail(Error::invalid_escape, index - 6U);
        return false;
      }
      if (is_high_surrogate(code)) {
        std::uint32_t low = 0U;
        if (index + 6U > length_ || data_[index] != '\\' || data_[index + 1U] != 'u' ||
            !read_hex4(text, index + 2U, low) || !is_low_surrogate(low)) {
          fail(Error::invalid_escape, index - 6U);
          return false;
        }
        index += 6U;
      }
      continue;
    }
    if (std::strchr("\"\\/bfnrt", kind) == nullptr || kind == '\0') {
      fail(Error::invalid_escape, index);
      return false;
    }
    index += 2U;
  }
  token_begin_ = begin;
  token_end_ = index;
  escaped_ = escaped;
  position_ = index + 1U;
  return true;
}

bool Reader::scan_number() noexcept {
  const std::size_t begin = position_;
  std::size_t index = position_;
  if (data_[index] == '-') {
    ++index;
  }
  if (index >= length_ || !is_digit(data_[index])) {
    fail(Error::invalid_number, index);
    return false;
  }
  if (data_[index] == '0') {
    ++index;
  } else {
    while (index < length_ && is_digit(data_[index])) {
      ++index;
    }
  }
  if (index < length_ && data_[index] == '.') {
    ++index;
    if (index >= length_ || !is_digit(data_[index])) {
      fail(Error::invalid_number, index);
      return false;
    }
    while (index < length_ && is_digit(data_[index])) {
      ++index;
    }
  }
  if (index < length_ && (data_[index] == 'e' || data_[index] == 'E')) {
    ++index;
    if (index < length_ && (data_[index] == '+' || data_[index] == '-')) {
      ++index;
    }
    if (index >= length_ || !is_digit(data_[index])) {
      fail(Error::invalid_number, index);
      return false;
    }
    while (index < length_ && is_digit(data_[index])) {
      ++index;
    }
  }
  // `012`, `1.2.3`, `12a`처럼 숫자 바로 뒤에 숫자 문자가 이어지면 문법 오류다.
  if (index < length_ && (is_digit(data_[index]) || data_[index] == '.' ||
                          data_[index] == 'e' || data_[index] == 'E' ||
                          (data_[index] >= 'a' && data_[index] <= 'z'))) {
    fail(Error::invalid_number, index);
    return false;
  }
  token_begin_ = begin;
  token_end_ = index;
  escaped_ = false;
  position_ = index;
  return true;
}

bool Reader::scan_literal(std::string_view text) noexcept {
  if (length_ - position_ < text.size() ||
      std::memcmp(data_ + position_, text.data(), text.size()) != 0) {
    fail(Error::invalid_literal, position_);
    return false;
  }
  token_begin_ = position_;
  token_end_ = position_ + text.size();
  escaped_ = false;
  position_ += text.size();
  return true;
}

bool Reader::skip() noexcept {
  if (token_ != Token::begin_object && token_ != Token::begin_array) {
    return token_ != Token::error && token_ != Token::end && token_ != Token::none;
  }
  const std::size_t target = depth_ - 1U;
  while (true) {
    const Token value = next();
    if (value == Token::error || value == Token::end) {
      return false;
    }
    if ((value == Token::end_object || value == Token::end_array) && depth_ == target) {
      return true;
    }
  }
}

std::string_view Reader::raw() const noexcept {
  switch (token_) {
    case Token::key:
    case Token::string:
    case Token::number:
    case Token::literal_true:
    case Token::literal_false:
    case Token::literal_null:
      return std::string_view(data_ + token_begin_, token_end_ - token_begin_);
    default:
      return {};
  }
}

bool Reader::copy_string(char* output, std::size_t capacity,
                         std::size_t* written) const noexcept {
  if (written != nullptr) {
    *written = 0U;
  }
  if (output == nullptr || capacity == 0U) {
    return false;
  }
  output[0] = '\0';
  if (token_ != Token::key && token_ != Token::string) {
    return false;
  }
  const std::string_view text = raw();
  std::size_t used = 0U;
  if (!escaped_) {
    // escape가 없으면 원문 그대로다. 잘라야 하면 UTF-8 문자 경계에서 자른다.
    std::size_t offset = 0U;
    while (offset < text.size()) {
      std::size_t length = utf8_sequence_length(static_cast<unsigned char>(text[offset]));
      if (offset + length > text.size()) {
        length = text.size() - offset;
      }
      if (used + length + 1U > capacity) {
        output[used] = '\0';
        if (written != nullptr) {
          *written = used;
        }
        return false;
      }
      std::memcpy(output + used, text.data() + offset, length);
      used += length;
      offset += length;
    }
  } else {
    StringDecoder decoder(text);
    while (!decoder.done()) {
      char bytes[4]{};
      std::size_t length = decoder.next(bytes);
      if (length == 0U) {
        output[used] = '\0';
        if (written != nullptr) {
          *written = used;
        }
        return false;
      }
      if (length == 1U && static_cast<unsigned char>(bytes[0]) >= 0xC0U) {
        // escape 없는 원문 UTF-8 다중 byte 문자는 byte 하나씩 나오므로 이어지는 byte를 붙인다.
        const std::size_t expected = utf8_sequence_length(static_cast<unsigned char>(bytes[0]));
        for (std::size_t extra = 1U; extra < expected && !decoder.done(); ++extra) {
          char tail[4]{};
          if (decoder.next(tail) != 1U) {
            break;
          }
          bytes[length++] = tail[0];
        }
      }
      if (used + length + 1U > capacity) {
        output[used] = '\0';
        if (written != nullptr) {
          *written = used;
        }
        return false;
      }
      std::memcpy(output + used, bytes, length);
      used += length;
    }
  }
  output[used] = '\0';
  if (written != nullptr) {
    *written = used;
  }
  return true;
}

bool Reader::string_equals(std::string_view text) const noexcept {
  if (token_ != Token::key && token_ != Token::string) {
    return false;
  }
  const std::string_view source = raw();
  if (!escaped_) {
    return source == text;
  }
  StringDecoder decoder(source);
  std::size_t offset = 0U;
  while (!decoder.done()) {
    char bytes[4]{};
    const std::size_t length = decoder.next(bytes);
    if (length == 0U || offset + length > text.size() ||
        std::memcmp(text.data() + offset, bytes, length) != 0) {
      return false;
    }
    offset += length;
  }
  return offset == text.size();
}

bool Reader::number(double& value) const noexcept {
  if (token_ == Token::number || (token_ == Token::string && !escaped_)) {
    return parse_decimal(raw(), value);
  }
  return false;
}

bool parse_decimal(std::string_view text, double& value) noexcept {
  std::size_t index = 0U;
  const bool negative = !text.empty() && text[0] == '-';
  if (negative) {
    ++index;
  }
  if (index >= text.size() || !is_digit(text[index])) {
    return false;
  }
  // 앞 19자리만 정수 mantissa로 모으고 나머지 자리는 지수로 센다.
  std::uint64_t mantissa = 0U;
  std::size_t digits = 0U;
  std::int32_t exponent = 0;
  const auto add_digit = [&](char digit, bool fraction) noexcept {
    if (digits < 19U) {
      mantissa = mantissa * 10U + static_cast<std::uint64_t>(digit - '0');
      if (mantissa != 0U || fraction) {
        ++digits;
      }
      if (fraction) {
        --exponent;
      }
    } else if (!fraction) {
      ++exponent;
    }
  };
  if (text[index] == '0') {
    ++index;
  } else {
    while (index < text.size() && is_digit(text[index])) {
      add_digit(text[index++], false);
    }
  }
  if (index < text.size() && text[index] == '.') {
    ++index;
    if (index >= text.size() || !is_digit(text[index])) {
      return false;
    }
    while (index < text.size() && is_digit(text[index])) {
      add_digit(text[index++], true);
    }
  }
  if (index < text.size() && (text[index] == 'e' || text[index] == 'E')) {
    ++index;
    bool exponent_negative = false;
    if (index < text.size() && (text[index] == '+' || text[index] == '-')) {
      exponent_negative = text[index] == '-';
      ++index;
    }
    if (index >= text.size() || !is_digit(text[index])) {
      return false;
    }
    std::int32_t written = 0;
    while (index < text.size() && is_digit(text[index])) {
      if (written < 10000) {
        written = written * 10 + (text[index] - '0');
      }
      ++index;
    }
    exponent += exponent_negative ? -written : written;
  }
  if (index != text.size()) {
    return false;
  }
  // 10^22까지는 double로 정확하므로 한 번의 곱셈·나눗셈으로 가장 가까운 값이 된다.
  double result = static_cast<double>(mantissa);
  if (mantissa != 0U) {
    std::int32_t remaining = exponent < 0 ? -exponent : exponent;
    while (remaining > 0) {
      const std::int32_t step = remaining > 22 ? 22 : remaining;
      double scale = 1.0;
      for (std::int32_t count = 0; count < step; ++count) {
        scale *= 10.0;
      }
      result = exponent < 0 ? result / scale : result * scale;
      remaining -= step;
    }
  }
  value = negative ? -result : result;
  return true;
}

}  // namespace hmi::json
