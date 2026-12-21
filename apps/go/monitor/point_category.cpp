#include "monitor/point_category.hpp"

#include <cstdio>
#include <cstring>

namespace hmi::apps::go::monitor {

generated::TextId unit_category(const char *unit, hmi::goapi::PointKind kind) noexcept {
  using generated::TextId;
  if (kind == hmi::goapi::PointKind::state) {
    return TextId::monitor_category_switch;
  }
  if (unit == nullptr) {
    return TextId::count;
  }
  struct Entry {
    const char *unit;
    TextId id;
  };
  // 2026-11-18 API의 단위다. 온도는 °C(U+00B0), ℃(U+2103), 'C 표기를 함께 받는다.
  static constexpr Entry kEntries[] = {
      {"%", TextId::monitor_category_humidity},
      {"\xC2\xB0" "C", TextId::monitor_category_temperature},
      {"\xE2\x84\x83", TextId::monitor_category_temperature},
      {"'C", TextId::monitor_category_temperature},
      {"L", TextId::monitor_category_flow},
      {"t", TextId::monitor_category_flow_ton},
      {"t/h", TextId::monitor_category_flow_rate},
      {"A", TextId::monitor_category_current},
      {"ppm", TextId::monitor_category_ammonia},
      {"mm", TextId::monitor_category_level},
      // 단위가 없는 값은 상태형처럼 스위치로 본다.
      {"", TextId::monitor_category_switch},
  };
  for (const Entry &entry : kEntries) {
    if (std::strcmp(unit, entry.unit) == 0) {
      return entry.id;
    }
  }
  return TextId::count;
}

const char *category_label(hmi::i18n::Locale locale, const char *unit,
                           hmi::goapi::PointKind kind, char *output,
                           std::size_t capacity) noexcept {
  if (output == nullptr || capacity == 0U) {
    return "";
  }
  const generated::TextId id = unit_category(unit, kind);
  if (id == generated::TextId::count) {
    std::snprintf(output, capacity, "%s", unit == nullptr ? "" : unit);
  } else {
    const auto text = generated::text(locale, id);
    std::snprintf(output, capacity, "%.*s", static_cast<int>(text.size()), text.data());
  }
  return output;
}

}  // namespace hmi::apps::go::monitor
