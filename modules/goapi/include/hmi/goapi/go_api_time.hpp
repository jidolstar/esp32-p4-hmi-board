#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "hmi/goapi/go_api_types.hpp"

namespace hmi::goapi {

/** 달력 시각이다. 범위 검사는 `parse_kst`와 `seconds_from_civil`이 한다. */
struct CivilTime {
  std::int32_t year = 1970;
  std::uint8_t month = 1U;
  std::uint8_t day = 1U;
  std::uint8_t hour = 0U;
  std::uint8_t minute = 0U;
  std::uint8_t second = 0U;
};

// 1년 1월 1일 ~ 9999년 12월 31일만 받는다. 날짜·시각 범위를 넘으면 false다.
bool seconds_from_civil(const CivilTime& civil, KstSeconds& seconds) noexcept;
[[nodiscard]] CivilTime civil_from_seconds(KstSeconds seconds) noexcept;

// API 형식 `YYYY-MM-DD HH:mm:ss` 정확히 19자만 받는다.
bool parse_kst(std::string_view text, KstSeconds& seconds) noexcept;
// `YYYY-MM-DD HH:mm:ss`를 쓴다. NUL 포함 20 byte가 필요하다. 쓴 길이, 실패하면 0이다.
std::size_t format_kst(KstSeconds seconds, char* output, std::size_t capacity) noexcept;

}  // namespace hmi::goapi
