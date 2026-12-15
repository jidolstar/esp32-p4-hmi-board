#pragma once

#include <cstddef>

namespace hmi::connectivity::web_json {

// 크기가 제한된 웹 메시지의 JSON 토큰만 읽는다. 커서는 수신 버퍼를 빌린다.
struct JsonCursor {
  const char* current = nullptr;
  const char* end = nullptr;
};

inline void skip_space(JsonCursor& cursor) noexcept {
  while (cursor.current < cursor.end &&
         (*cursor.current == ' ' || *cursor.current == '\t' ||
          *cursor.current == '\r' || *cursor.current == '\n')) {
    ++cursor.current;
  }
}

inline bool consume(JsonCursor& cursor, const char expected) noexcept {
  skip_space(cursor);
  if (cursor.current >= cursor.end || *cursor.current != expected) {
    return false;
  }
  ++cursor.current;
  return true;
}

inline bool parse_string(JsonCursor& cursor, char* output,
                  const std::size_t capacity) noexcept {
  if (!consume(cursor, '"') || output == nullptr || capacity == 0U) {
    return false;
  }
  std::size_t size = 0U;
  while (cursor.current < cursor.end && *cursor.current != '"') {
    const unsigned char value = static_cast<unsigned char>(*cursor.current);
    // Protocol key와 token은 escape나 제어문자가 필요 없는 ASCII만 허용한다.
    if (value < 0x20U || value > 0x7EU || value == '\\' ||
        size + 1U >= capacity) {
      return false;
    }
    output[size++] = *cursor.current++;
  }
  if (cursor.current >= cursor.end || *cursor.current != '"') {
    return false;
  }
  ++cursor.current;
  output[size] = '\0';
  return true;
}

inline bool finish_object(JsonCursor& cursor) noexcept {
  if (!consume(cursor, '}')) {
    return false;
  }
  skip_space(cursor);
  return cursor.current == cursor.end;
}

}  // namespace hmi::connectivity::web_json
