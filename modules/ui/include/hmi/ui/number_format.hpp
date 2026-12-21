#pragma once

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace hmi::ui {

/** 고정 소수점으로 반올림하고 천 단위 쉼표를 넣는다. 숫자가 버퍼에 들어가지 않으면 false를 반환한다. */
inline bool format_grouped_decimal(double value, int decimals, char *out, std::size_t size) noexcept {
  if (!size) return false;
  out[0] = '\0';
  if (!std::isfinite(value)) return false;
  char raw[40];
  const int length = std::snprintf(raw, sizeof(raw), "%.*f", decimals, value);
  if (length <= 0 || length >= static_cast<int>(sizeof(raw))) return false;

  const auto *dot = std::strchr(raw, '.');
  const auto *end = raw + length;
  if (dot) {
    while (end > dot + 1 && end[-1] == '0') --end;
    if (end == dot + 1) end = dot;
  }
  const auto *first = raw + (raw[0] == '-');
  const auto *integer_end = dot ? dot : end;
  const auto separators = (integer_end - first - 1) / 3;
  // 반올림으로 생긴 음의 0은 양의 0과 같은 문구로 표시한다.
  const auto *p = raw[0] == '-' && end == first + 1 && *first == '0' ? first : raw;
  if (static_cast<std::size_t>(end - p + separators) >= size) return false;
  for (; p < end; ++p) {
    if (p > first && p < integer_end && (integer_end - p) % 3 == 0) *out++ = ',';
    *out++ = *p;
  }
  *out = '\0';
  return true;
}

}  // namespace hmi::ui
