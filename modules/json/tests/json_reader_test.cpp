#include <cassert>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "hmi/json/json_reader.hpp"

namespace {

using hmi::json::Error;
using hmi::json::Reader;
using hmi::json::Token;

std::vector<Token> tokens(std::string_view text) {
  Reader reader(text);
  std::vector<Token> result;
  while (true) {
    const Token token = reader.next();
    result.push_back(token);
    if (token == Token::end || token == Token::error) {
      return result;
    }
  }
}

Error error_of(std::string_view text) {
  Reader reader(text);
  while (true) {
    const Token token = reader.next();
    if (token == Token::end) {
      return Error::none;
    }
    if (token == Token::error) {
      return reader.error();
    }
  }
}

std::string decoded(std::string_view json_string) {
  Reader reader(json_string);
  assert(reader.next() == Token::string);
  char buffer[64]{};
  std::size_t written = 0U;
  assert(reader.copy_string(buffer, sizeof(buffer), &written));
  assert(std::strlen(buffer) == written);
  assert(reader.string_equals(std::string_view(buffer, written)));
  return std::string(buffer, written);
}

void test_structure() {
  const std::vector<Token> expected = {
      Token::begin_object, Token::key,          Token::number,      Token::key,
      Token::begin_array,  Token::literal_true, Token::literal_false, Token::literal_null,
      Token::begin_object, Token::end_object,   Token::begin_array, Token::end_array,
      Token::end_array,    Token::key,          Token::string,      Token::end_object,
      Token::end};
  assert(tokens(R"( {"a": -1.5e2, "b": [true, false, null, {}, []], "c": "x"} )") ==
         expected);
  // 최상위 scalar와 빈 컨테이너
  assert((tokens("42") == std::vector<Token>{Token::number, Token::end}));
  assert((tokens(" [ ] ") ==
          std::vector<Token>{Token::begin_array, Token::end_array, Token::end}));

  Reader reader(R"({"a":{"b":[1,2]}})");
  assert(reader.next() == Token::begin_object && reader.depth() == 1U);
  assert(reader.next() == Token::key && reader.raw() == "a");
  assert(reader.next() == Token::begin_object && reader.depth() == 2U);
  assert(reader.next() == Token::key && reader.string_equals("b"));
  assert(reader.next() == Token::begin_array && reader.depth() == 3U);
  assert(reader.next() == Token::number && reader.raw() == "1");
  double value = 0.0;
  assert(reader.number(value) && value == 1.0);
  assert(reader.next() == Token::number);
  assert(reader.next() == Token::end_array && reader.depth() == 2U);
  assert(reader.next() == Token::end_object && reader.depth() == 1U);
  assert(reader.next() == Token::end_object && reader.depth() == 0U);
  assert(reader.next() == Token::end);
  assert(reader.next() == Token::end);
}

void test_skip() {
  Reader reader(R"({"skip":{"x":[1,{"y":"]}"}],"z":null},"keep":"v"})");
  assert(reader.next() == Token::begin_object);
  assert(reader.next() == Token::key && reader.string_equals("skip"));
  assert(reader.next() == Token::begin_object);
  assert(reader.skip() && reader.token() == Token::end_object && reader.depth() == 1U);
  assert(reader.next() == Token::key && reader.string_equals("keep"));
  assert(reader.next() == Token::string);
  // 값 token에서 skip은 이동하지 않는다.
  assert(reader.skip() && reader.token() == Token::string && reader.raw() == "v");
  assert(reader.next() == Token::end_object && reader.next() == Token::end);

  Reader broken(R"({"a":[1,2)");
  assert(broken.next() == Token::begin_object && broken.next() == Token::key);
  assert(broken.next() == Token::begin_array);
  assert(!broken.skip() && broken.error() == Error::unexpected_end);
}

void test_strings() {
  // 표준 escape와 \u, surrogate pair를 UTF-8로 푼다.
  assert(decoded(R"("a\"b\\c\/d\b\f\n\r\t")") == "a\"b\\c/d\b\f\n\r\t");
  assert(decoded(R"("\uc720\uc804\uc790\uc6d0")") == "유전자원");
  assert(decoded(R"("t\/h")") == "t/h");
  assert(decoded(R"("\u0041\u00e9\u20ac")") == "Aé€");
  assert(decoded(R"("\ud83d\ude00")") == "\xF0\x9F\x98\x80");
  // escape 없는 원문 UTF-8은 그대로 넘긴다.
  assert(decoded("\"자돈사 5동\"") == "자돈사 5동");
  // escape와 원문 UTF-8이 섞여도 된다.
  assert(decoded("\"\\u0041가\"") == "A가");

  Reader reader(R"("\uc790\ub3c8\uc0ac")");
  assert(reader.next() == Token::string);
  assert(reader.raw() == R"(\uc790\ub3c8\uc0ac)");
  assert(reader.string_equals("자돈사"));
  assert(!reader.string_equals("자돈"));
  assert(!reader.string_equals("자돈사 "));
  // buffer가 모자라면 코드 포인트 경계에서 자르고 false다.
  char small[8]{};
  std::size_t written = 99U;
  assert(!reader.copy_string(small, sizeof(small), &written));
  assert(written == 6U && std::string(small) == "자돈");
  char tiny[1]{'x'};
  assert(!reader.copy_string(tiny, sizeof(tiny)) && tiny[0] == '\0');

  Reader raw_utf8("\"가나다\"");
  assert(raw_utf8.next() == Token::string);
  char four[5]{};
  assert(!raw_utf8.copy_string(four, sizeof(four), &written));
  assert(written == 3U && std::string(four) == "가");

  // string이 아닌 token은 복사하지 않는다.
  Reader number("12");
  assert(number.next() == Token::number);
  char buffer[4]{'x'};
  assert(!number.copy_string(buffer, sizeof(buffer)) && buffer[0] == '\0');
  assert(!number.string_equals("12"));
}

void test_numbers() {
  double value = 0.0;
  assert(hmi::json::parse_decimal("4.6", value) && value == 4.6);
  assert(hmi::json::parse_decimal("1244820", value) && value == 1244820.0);
  assert(hmi::json::parse_decimal("1.0000000000", value) && value == 1.0);
  assert(hmi::json::parse_decimal("-0.05", value) && value == -0.05);
  assert(hmi::json::parse_decimal("0", value) && value == 0.0);
  assert(hmi::json::parse_decimal("36.878094", value) && value == 36.878094);
  assert(hmi::json::parse_decimal("1e3", value) && value == 1000.0);
  assert(hmi::json::parse_decimal("2.5E-2", value) && value == 0.025);
  assert(hmi::json::parse_decimal("12345678901234567890123", value));
  assert(std::fabs(value - 1.2345678901234568e22) < 1e8);
  for (const char* invalid : {"", "-", "+1", ".5", "1.", "01", "1e", "1e+", "4.6 ", " 4.6",
                              "4,6", "abc", "1.2.3", "0x10"}) {
    value = 7.0;
    assert(!hmi::json::parse_decimal(invalid, value) && value == 7.0);
  }

  // 숫자만 담은 string token도 number로 읽는다. escape가 있으면 읽지 않는다.
  Reader text(R"(["4.6","x","\u0034"])");
  assert(text.next() == Token::begin_array);
  assert(text.next() == Token::string && text.number(value) && value == 4.6);
  assert(text.next() == Token::string && !text.number(value));
  assert(text.next() == Token::string && !text.number(value));
  Reader literal("true");
  assert(literal.next() == Token::literal_true && !literal.number(value));
}

void test_errors() {
  assert(error_of("") == Error::unexpected_end);
  assert(error_of("{") == Error::unexpected_end);
  assert(error_of(R"({"a")") == Error::unexpected_end);
  assert(error_of(R"({"a":)") == Error::unexpected_end);
  assert(error_of(R"({"a":1)") == Error::unexpected_end);
  assert(error_of(R"("abc)") == Error::unexpected_end);
  assert(error_of(R"({"a" 1})") == Error::unexpected_character);
  assert(error_of(R"({"a":1,})") == Error::unexpected_character);
  assert(error_of("[1,]") == Error::unexpected_character);
  assert(error_of("[1 2]") == Error::unexpected_character);
  assert(error_of("{1:2}") == Error::unexpected_character);
  assert(error_of(R"({"a":1])") == Error::unexpected_character);
  assert(error_of("[}") == Error::unexpected_character);
  assert(error_of("'a'") == Error::unexpected_character);
  assert(error_of("[01]") == Error::invalid_number);
  assert(error_of("[1.]") == Error::invalid_number);
  assert(error_of("[-]") == Error::invalid_number);
  assert(error_of("[12a]") == Error::invalid_number);
  assert(error_of("[tru]") == Error::invalid_literal);
  assert(error_of("[nul") == Error::invalid_literal);
  assert(error_of("\"a\nb\"") == Error::invalid_string);
  assert(error_of(R"("\x")") == Error::invalid_escape);
  assert(error_of(R"("\u12")") == Error::invalid_escape);
  assert(error_of(R"("\u12G4")") == Error::invalid_escape);
  // 짝 없는 surrogate는 거부한다.
  assert(error_of(R"("\ud83d")") == Error::invalid_escape);
  assert(error_of(R"("\ud83dx")") == Error::invalid_escape);
  assert(error_of(R"("\ud83d\u0041")") == Error::invalid_escape);
  assert(error_of(R"("\ude00")") == Error::invalid_escape);
  assert(error_of("1 2") == Error::trailing_data);
  assert(error_of("{} x") == Error::trailing_data);

  std::string deep(hmi::json::kMaxDepth, '[');
  deep += std::string(hmi::json::kMaxDepth, ']');
  assert(error_of(deep) == Error::none);
  std::string too_deep(hmi::json::kMaxDepth + 1U, '[');
  too_deep += std::string(hmi::json::kMaxDepth + 1U, ']');
  assert(error_of(too_deep) == Error::too_deep);

  // 오류 위치를 알려 주고 이후 호출도 계속 오류다.
  Reader reader("[1,x]");
  assert(reader.next() == Token::begin_array && reader.next() == Token::number);
  assert(reader.next() == Token::error && reader.error_offset() == 3U);
  assert(reader.next() == Token::error);
  Reader empty(nullptr, 10U);
  assert(empty.next() == Token::error && empty.error() == Error::unexpected_end);
}

// eWave GO API 응답과 같은 구조(가상 값)를 key로 골라 읽는다.
void test_api_shape() {
  const std::string_view body =
      R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],)"
      R"("point_list":[{"point_id":"dp_a","data_list":[["11","2026-11-12 10:55:19","4.6","available"],)"
      R"(["10","2026-11-12 10:54:19","4.5","available"]]}]},)"
      R"("meta":{"mode":"history","next_cursor":"abc_DEF-1"}})";
  Reader reader(body);
  assert(reader.next() == Token::begin_object);
  std::size_t rows = 0U;
  double sum = 0.0;
  char cursor[16]{};
  while (reader.next() == Token::key) {
    if (reader.string_equals("data")) {
      assert(reader.next() == Token::begin_object);
      while (reader.next() == Token::key) {
        if (!reader.string_equals("point_list")) {
          reader.next();
          assert(reader.skip());
          continue;
        }
        assert(reader.next() == Token::begin_array);
        while (reader.next() == Token::begin_object) {
          while (reader.next() == Token::key) {
            if (!reader.string_equals("data_list")) {
              reader.next();
              assert(reader.skip());
              continue;
            }
            assert(reader.next() == Token::begin_array);
            while (reader.next() == Token::begin_array) {
              assert(reader.next() == Token::string);
              assert(reader.next() == Token::string && reader.raw().size() == 19U);
              assert(reader.next() == Token::string);
              double value = 0.0;
              assert(reader.number(value));
              sum += value;
              assert(reader.next() == Token::string && reader.string_equals("available"));
              assert(reader.next() == Token::end_array);
              ++rows;
            }
          }
        }
      }
    } else if (reader.string_equals("meta")) {
      assert(reader.next() == Token::begin_object);
      while (reader.next() == Token::key) {
        const bool is_cursor = reader.string_equals("next_cursor");
        reader.next();
        if (is_cursor) {
          assert(reader.copy_string(cursor, sizeof(cursor)));
        }
      }
    } else {
      reader.next();
      assert(reader.skip());
    }
  }
  assert(reader.token() == Token::end_object && reader.next() == Token::end);
  assert(rows == 2U && std::fabs(sum - 9.1) < 1e-9);
  assert(std::string(cursor) == "abc_DEF-1");
}

}  // namespace

int main() {
  test_structure();
  test_skip();
  test_strings();
  test_numbers();
  test_errors();
  test_api_shape();
  return 0;
}
