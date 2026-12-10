#pragma once

#include <cstdint>

#include "hmi/time/date_time.hpp"

namespace hmi::time {

enum class RtcStatus : std::uint8_t {
  ready,
  invalid,
  not_detected,
  read_error,
  write_error,
};

/** RTC 구현이 제공하는 로컬 시각 입출력이다. context는 사용처보다 오래 유지한다. */
struct RtcTimePort {
  void *context = nullptr;
  RtcStatus (*read)(void *, DateTimeValue &) = nullptr;
  RtcStatus (*write)(void *, const DateTimeValue &) = nullptr;
};

}  // namespace hmi::time
