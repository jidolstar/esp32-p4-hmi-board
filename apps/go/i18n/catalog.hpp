#pragma once

#include "generated/fixed_fonts.hpp"
#include "generated/text_catalog.hpp"
#include "hmi/ui/fixed_text.hpp"

namespace hmi::apps::go::go_text {

inline ui::OverlayText resolve(i18n::Locale locale, generated::TextId id) {
  return {generated::text(locale, id).data(), generated::fixed_font(generated::typography(id))};
}

template <std::size_t Capacity>
using Bindings = ui::FixedTextBindings<generated::TextId, resolve, Capacity>;

}  // namespace hmi::apps::go::go_text
