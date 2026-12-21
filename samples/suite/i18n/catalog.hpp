#pragma once

#include "generated/fixed_fonts.hpp"
#include "generated/text_catalog.hpp"
#include "hmi/i18n/format.hpp"
#include "hmi/ui/fixed_text.hpp"

namespace hmi::samples::suite::suite_text {

inline hmi::ui::OverlayText resolve(hmi::i18n::Locale locale, generated::TextId id) {
  return {generated::text(locale, id).data(), generated::fixed_font(generated::typography(id))};
}

inline void label(lv_obj_t *object, hmi::i18n::Locale locale, generated::TextId id) {
  hmi::ui::set_fixed_label(object, resolve(locale, id));
}

template <std::size_t Capacity>
using Bindings = hmi::ui::FixedTextBindings<generated::TextId, resolve, Capacity>;

/** 포맷 결과는 LVGL에 복사한다. 생성된 카탈로그가 문구와 글꼴 역할을 제공한다. */
template <std::size_t BufferSize = 96>
bool format_label(lv_obj_t *object, hmi::i18n::Locale locale, generated::TextId id,
                  const hmi::i18n::FormatArgument *arguments, std::size_t count) {
  char buffer[BufferSize]{};
  const auto result = hmi::i18n::format_to(generated::text(locale, id), arguments, count,
                                          buffer, sizeof(buffer));
  if (result.status != hmi::i18n::FormatStatus::ok) return false;
  const auto *font = generated::fixed_font(generated::typography(id));
  if (lv_obj_get_style_text_font(object, LV_PART_MAIN) != font) lv_obj_set_style_text_font(object, font, 0);
  lv_label_set_text(object, buffer);
  return true;
}

template <std::size_t BufferSize = 96>
bool format_label(lv_obj_t *object, hmi::i18n::Locale locale, generated::TextId id,
                  const hmi::i18n::FormatArgument &argument) {
  return format_label<BufferSize>(object, locale, id, &argument, 1);
}

}  // namespace hmi::samples::suite::suite_text
