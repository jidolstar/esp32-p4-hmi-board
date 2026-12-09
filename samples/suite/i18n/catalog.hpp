#pragma once

#include "generated/fixed_fonts.hpp"
#include "generated/text_catalog.hpp"

namespace hmi::samples::suite::suite_text {

inline void label(lv_obj_t *object, hmi::i18n::Locale locale, generated::TextId id) {
  lv_obj_set_style_text_font(object, generated::fixed_font(generated::typography(id)), 0);
  lv_label_set_text_static(object, generated::text(locale, id).data());
}

}  // namespace hmi::samples::suite::suite_text
