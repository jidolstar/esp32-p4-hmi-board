#include "hmi/goapi/go_api_time.hpp"

#include <cstdio>

namespace hmi::goapi {
namespace {

constexpr std::int64_t kSecondsPerDay = 86400;

bool is_leap(std::int32_t year) noexcept {
  return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

std::uint8_t days_in_month(std::int32_t year, std::uint8_t month) noexcept {
  static constexpr std::uint8_t kDays[12] = {31, 28, 31, 30, 31, 30,
                                             31, 31, 30, 31, 30, 31};
  return month == 2U && is_leap(year) ? 29U : kDays[month - 1U];
}

// 그레고리력 날짜를 1970-01-01 기준 일 수로 바꾼다(H. Hinnant days_from_civil).
std::int64_t days_from_civil(std::int32_t year, std::uint32_t month, std::uint32_t day) noexcept {
  year -= month <= 2U ? 1 : 0;
  const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
  const std::uint32_t year_of_era = static_cast<std::uint32_t>(year - era * 400);
  const std::uint32_t day_of_year =
      (153U * (month > 2U ? month - 3U : month + 9U) + 2U) / 5U + day - 1U;
  const std::uint32_t day_of_era =
      year_of_era * 365U + year_of_era / 4U - year_of_era / 100U + day_of_year;
  return era * 146097 + static_cast<std::int64_t>(day_of_era) - 719468;
}

bool read_digits(std::string_view text, std::size_t offset, std::size_t count,
                 std::uint32_t& value) noexcept {
  value = 0U;
  for (std::size_t index = 0U; index < count; ++index) {
    const char digit = text[offset + index];
    if (digit < '0' || digit > '9') {
      return false;
    }
    value = value * 10U + static_cast<std::uint32_t>(digit - '0');
  }
  return true;
}

}  // namespace

bool seconds_from_civil(const CivilTime& civil, KstSeconds& seconds) noexcept {
  if (civil.year < 1 || civil.year > 9999 || civil.month < 1U || civil.month > 12U ||
      civil.day < 1U || civil.day > days_in_month(civil.year, civil.month) ||
      civil.hour > 23U || civil.minute > 59U || civil.second > 59U) {
    return false;
  }
  seconds = days_from_civil(civil.year, civil.month, civil.day) * kSecondsPerDay +
            civil.hour * 3600 + civil.minute * 60 + civil.second;
  return true;
}

CivilTime civil_from_seconds(KstSeconds seconds) noexcept {
  std::int64_t days = seconds / kSecondsPerDay;
  std::int64_t remainder = seconds % kSecondsPerDay;
  if (remainder < 0) {
    remainder += kSecondsPerDay;
    --days;
  }
  // H. Hinnant civil_from_days
  days += 719468;
  const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const std::uint32_t day_of_era = static_cast<std::uint32_t>(days - era * 146097);
  const std::uint32_t year_of_era =
      (day_of_era - day_of_era / 1460U + day_of_era / 36524U - day_of_era / 146096U) / 365U;
  const std::uint32_t day_of_year =
      day_of_era - (365U * year_of_era + year_of_era / 4U - year_of_era / 100U);
  const std::uint32_t month_index = (5U * day_of_year + 2U) / 153U;
  CivilTime civil;
  civil.day = static_cast<std::uint8_t>(day_of_year - (153U * month_index + 2U) / 5U + 1U);
  civil.month = static_cast<std::uint8_t>(month_index < 10U ? month_index + 3U : month_index - 9U);
  civil.year = static_cast<std::int32_t>(year_of_era + era * 400 + (civil.month <= 2U ? 1 : 0));
  civil.hour = static_cast<std::uint8_t>(remainder / 3600);
  civil.minute = static_cast<std::uint8_t>(remainder / 60 % 60);
  civil.second = static_cast<std::uint8_t>(remainder % 60);
  return civil;
}

bool parse_kst(std::string_view text, KstSeconds& seconds) noexcept {
  if (text.size() != 19U || text[4] != '-' || text[7] != '-' || text[10] != ' ' ||
      text[13] != ':' || text[16] != ':') {
    return false;
  }
  std::uint32_t year = 0U;
  std::uint32_t month = 0U;
  std::uint32_t day = 0U;
  std::uint32_t hour = 0U;
  std::uint32_t minute = 0U;
  std::uint32_t second = 0U;
  if (!read_digits(text, 0U, 4U, year) || !read_digits(text, 5U, 2U, month) ||
      !read_digits(text, 8U, 2U, day) || !read_digits(text, 11U, 2U, hour) ||
      !read_digits(text, 14U, 2U, minute) || !read_digits(text, 17U, 2U, second)) {
    return false;
  }
  CivilTime civil;
  civil.year = static_cast<std::int32_t>(year);
  civil.month = static_cast<std::uint8_t>(month > 255U ? 0U : month);
  civil.day = static_cast<std::uint8_t>(day > 255U ? 0U : day);
  civil.hour = static_cast<std::uint8_t>(hour > 255U ? 255U : hour);
  civil.minute = static_cast<std::uint8_t>(minute > 255U ? 255U : minute);
  civil.second = static_cast<std::uint8_t>(second > 255U ? 255U : second);
  return seconds_from_civil(civil, seconds);
}

std::size_t format_kst(KstSeconds seconds, char* output, std::size_t capacity) noexcept {
  if (output == nullptr || capacity == 0U) {
    return 0U;
  }
  output[0] = '\0';
  const CivilTime civil = civil_from_seconds(seconds);
  if (civil.year < 1 || civil.year > 9999) {
    return 0U;
  }
  const int written = std::snprintf(
      output, capacity, "%04d-%02u-%02u %02u:%02u:%02u", static_cast<int>(civil.year),
      static_cast<unsigned>(civil.month), static_cast<unsigned>(civil.day),
      static_cast<unsigned>(civil.hour), static_cast<unsigned>(civil.minute),
      static_cast<unsigned>(civil.second));
  if (written <= 0 || static_cast<std::size_t>(written) >= capacity) {
    output[0] = '\0';
    return 0U;
  }
  return static_cast<std::size_t>(written);
}

}  // namespace hmi::goapi
