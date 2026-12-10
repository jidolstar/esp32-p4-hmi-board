#pragma once

#include "board.hpp"
#include "hmi/time/rtc_time_port.hpp"

namespace hmi::platform::hmi_host::time {

/** Board를 빌려 시간 서비스에 RTC 콜백을 제공한다. 실제 버스와 장치는 Board가 소유한다. */
inline hmi::time::RtcTimePort board_rtc_port(hmi::boards::jc8012p4a1::Board &board) noexcept {
  using hmi::boards::jc8012p4a1::Board;
  return {&board,
          [](void *context, hmi::time::DateTimeValue &value) {
            return static_cast<Board *>(context)->read_rtc(value);
          },
          [](void *context, const hmi::time::DateTimeValue &value) {
            return static_cast<Board *>(context)->write_rtc(value);
          }};
}

}  // namespace hmi::platform::hmi_host::time
