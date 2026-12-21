#pragma once

#include <cstddef>

#include "generated/text_catalog.hpp"
#include "hmi/goapi/go_api_types.hpp"
#include "hmi/i18n/locale.hpp"

namespace hmi::apps::go::monitor {

/**
 * 단위·종류에 맞는 항목 이름 문구다(예: % → 습도, °C → 온도, L → 유량, 상태형 → 스위치).
 * 알려지지 않은 단위면 `TextId::count`이며 호출자는 단위 문자열을 그대로 쓴다. 문구는 모두
 * control 역할 글꼴에 있다(`kCategoryFontText`).
 */
[[nodiscard]] generated::TextId unit_category(const char *unit,
                                              hmi::goapi::PointKind kind) noexcept;

/** 항목 이름(없으면 단위)을 `output`에 쓰고 그 문자열을 돌려준다. */
const char *category_label(hmi::i18n::Locale locale, const char *unit,
                           hmi::goapi::PointKind kind, char *output,
                           std::size_t capacity) noexcept;

// 항목 이름 label에 줄 고정 글꼴을 고를 때 쓰는 문구다(모든 항목 이름과 같은 역할).
inline constexpr generated::TextId kCategoryFontText = generated::TextId::monitor_category_flow;

}  // namespace hmi::apps::go::monitor
