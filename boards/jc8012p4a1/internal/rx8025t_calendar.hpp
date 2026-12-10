#pragma once

#include <array>

#include "hmi/time/date_time.hpp"

namespace hmi::boards::jc8012p4a1::internal::rx8025t {

using Calendar = std::array<std::uint8_t, 7>;

// Epson ETM25E-01 §§8.2.3, 8.2.6–8.2.8. VLF는 데이터 손실, VDET는 온도 보정 정지를 뜻한다.
// https://device.report/m/9762b149ae9f4cda76ef4b56c6d84e77e31052d1c51ce1f043cee062e1c306a5
inline constexpr std::uint8_t kVoltageLow = 0x02;

constexpr std::uint8_t to_bcd(unsigned value) noexcept {
  return static_cast<std::uint8_t>(((value / 10U) << 4U) | (value % 10U));
}

constexpr std::uint8_t from_bcd(std::uint8_t value) noexcept {
  return static_cast<std::uint8_t>((value >> 4U) * 10U + (value & 0x0FU));
}

inline Calendar encode(const hmi::time::DateTimeValue &value) noexcept {
  return {to_bcd(value.second), to_bcd(value.minute), to_bcd(value.hour),
          static_cast<std::uint8_t>(1U << hmi::time::weekday_index(value)),
          to_bcd(value.day), to_bcd(value.month), to_bcd(value.year - 2000U)};
}

inline bool decode(const Calendar &calendar, std::uint8_t flags,
                   hmi::time::DateTimeValue &value) noexcept {
  if ((flags & kVoltageLow) != 0) {
    return false;
  }
  // 요일은 one-hot이므로 BCD 검사를 건너뛴다. 예약 비트와 잘못된 BCD도 거부한다.
  constexpr Calendar masks{0x7F, 0x7F, 0x3F, 0x7F, 0x3F, 0x1F, 0xFF};
  for (std::size_t i = 0; i < calendar.size(); ++i) {
    const auto byte = calendar[i];
    if ((byte & ~masks[i]) != 0 ||
        (i != 3 && ((byte & 0x0F) > 9 || (byte >> 4) > 9))) {
      return false;
    }
  }
  const hmi::time::DateTimeValue candidate{
      static_cast<std::uint16_t>(2000U + from_bcd(calendar[6])),
      from_bcd(calendar[5]), from_bcd(calendar[4]), from_bcd(calendar[2]),
      from_bcd(calendar[1]), from_bcd(calendar[0])};
  if (!hmi::time::is_valid(candidate) ||
      calendar[3] != (1U << hmi::time::weekday_index(candidate))) {
    return false;
  }
  value = candidate;
  return true;
}

}  // namespace hmi::boards::jc8012p4a1::internal::rx8025t
