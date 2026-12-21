#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace hmi::json {

/** `Reader::next`가 돌려주는 token 종류다. */
enum class Token : std::uint8_t {
  none,
  begin_object,
  end_object,
  begin_array,
  end_array,
  key,
  string,
  number,
  literal_true,
  literal_false,
  literal_null,
  // 최상위 값을 끝까지 읽었고 뒤에 공백만 남았다.
  end,
  error,
};

enum class Error : std::uint8_t {
  none,
  unexpected_end,
  unexpected_character,
  invalid_string,
  invalid_escape,
  invalid_number,
  invalid_literal,
  too_deep,
  trailing_data,
};

// 객체·배열 중첩 상한이다. 넘으면 `too_deep` 오류다.
inline constexpr std::size_t kMaxDepth = 32U;

/**
 * 메모리에 있는 완성된 JSON 문서를 앞에서부터 token 단위로 읽는 pull reader다.
 *
 * 문서를 복사하지 않고 heap을 쓰지 않는다. 문서 buffer는 reader와 token 원문을 쓰는 동안
 * 살아 있어야 한다. 문법은 RFC 8259를 따르며, 문자열 안의 UTF-8 byte는 검사하지 않고
 * 그대로 넘긴다. 오류를 만나면 `Token::error`를 돌려주고 이후 `next`도 계속 오류다.
 * 한 thread에서만 사용한다.
 */
class Reader {
 public:
  Reader() = default;
  Reader(const char* data, std::size_t length) noexcept;
  explicit Reader(std::string_view text) noexcept
      : Reader(text.data(), text.size()) {}

  // 다음 token으로 이동한다. 객체 key 다음의 `:`는 다음 호출이 값과 함께 처리한다.
  Token next() noexcept;
  [[nodiscard]] Token token() const noexcept { return token_; }
  [[nodiscard]] Error error() const noexcept { return error_; }
  // 오류가 난 byte 위치다. 오류가 없으면 문서 길이다.
  [[nodiscard]] std::size_t error_offset() const noexcept { return error_offset_; }
  // 현재 열려 있는 객체·배열 수다. `{`를 읽은 직후는 1, 짝 `}`를 읽은 직후는 0이다.
  [[nodiscard]] std::size_t depth() const noexcept { return depth_; }

  /**
   * 현재 token이 `begin_object`·`begin_array`면 짝이 맞는 끝 token까지 건너뛴다. 그 밖의 값
   * token이면 이동하지 않는다. 오류나 문서 끝을 만나면 false다.
   */
  bool skip() noexcept;

  // `key`·`string`은 따옴표 안 원문(escape를 풀지 않음), `number`는 숫자 원문이다.
  [[nodiscard]] std::string_view raw() const noexcept;

  /**
   * `key`·`string` token을 UTF-8로 풀어 NUL로 끝나게 쓴다. 다 담지 못하면 코드 포인트 경계에서
   * 자르고 false다. `written`에는 NUL을 뺀 byte 수를 쓴다. 다른 token이면 빈 문자열과 false다.
   */
  bool copy_string(char* output, std::size_t capacity,
                   std::size_t* written = nullptr) const noexcept;
  // `key`·`string` token을 UTF-8로 푼 값이 `text`와 같은지 비교한다. 복사하지 않는다.
  [[nodiscard]] bool string_equals(std::string_view text) const noexcept;
  /**
   * `number` token, 또는 escape 없이 숫자만 담은 `string` token(`"4.6"`)을 double로 읽는다.
   * 그 밖이면 false이고 `value`는 바꾸지 않는다.
   */
  bool number(double& value) const noexcept;

 private:
  enum class Expect : std::uint8_t {
    value,
    value_or_end,
    key_or_end,
    key,
    colon_then_value,
    comma_or_end,
    done,
  };

  Token fail(Error error, std::size_t offset) noexcept;
  Token read_value() noexcept;
  Token read_key() noexcept;
  Token close(char container) noexcept;
  bool scan_string() noexcept;
  bool scan_number() noexcept;
  bool scan_literal(std::string_view text) noexcept;
  void skip_space() noexcept;
  void after_value() noexcept;

  const char* data_ = nullptr;
  std::size_t length_ = 0U;
  std::size_t position_ = 0U;
  std::size_t token_begin_ = 0U;
  std::size_t token_end_ = 0U;
  std::size_t error_offset_ = 0U;
  std::size_t depth_ = 0U;
  // 열린 컨테이너 종류다. `{` 또는 `[`.
  char stack_[kMaxDepth]{};
  Token token_ = Token::none;
  Error error_ = Error::none;
  Expect expect_ = Expect::value;
  bool escaped_ = false;
};

/**
 * `4.6`, `-12`, `1.0000000000`, `1e3` 같은 JSON 숫자 문법의 문자열 전체를 double로 읽는다.
 * 앞뒤 공백, `+` 부호, 빈 문자열, `.5`처럼 문법에 맞지 않으면 false다. 정수부·소수부 합이
 * 19자리 안이고 지수가 ±22 안이면 가장 가까운 double로 정확히 반올림한다.
 */
bool parse_decimal(std::string_view text, double& value) noexcept;

}  // namespace hmi::json
