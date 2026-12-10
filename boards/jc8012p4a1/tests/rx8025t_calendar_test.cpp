#include <cassert>

#include "boards/jc8012p4a1/internal/rx8025t_calendar.hpp"

int main() {
  namespace rtc = hmi::boards::jc8012p4a1::internal::rx8025t;
  using hmi::time::DateTimeValue;

  const DateTimeValue leap_day{2028, 2, 29, 23, 58, 59};
  const rtc::Calendar calendar{0x59, 0x58, 0x23, 0x04, 0x29, 0x02, 0x28};
  assert(rtc::encode(leap_day) == calendar);

  DateTimeValue value{};
  assert(!rtc::decode(calendar, rtc::kVoltageLow, value));
  assert(value == DateTimeValue{});
  // 전압 저하로 온도 보정만 중단된 경우에는 저장 시각을 복원한다.
  assert(rtc::decode(calendar, 0x01, value) && value == leap_day);

  auto corrupt = calendar;
  corrupt[0] = 0x1A;
  assert(!rtc::decode(corrupt, 0, value) && value == leap_day);
  corrupt = calendar;
  corrupt[3] = 0x06;
  assert(!rtc::decode(corrupt, 0, value));
  corrupt = calendar;
  corrupt[6] = 0x27;
  assert(!rtc::decode(corrupt, 0, value));
}
