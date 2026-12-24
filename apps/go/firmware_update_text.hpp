#pragma once

#include "hmi/i18n/format.hpp"
#include "i18n/catalog.hpp"

namespace hmi::apps::go {

/** 홈과 설정에서 같은 제품 버전 안내 문구를 사용한다. */
inline ui::OverlayText firmware_version_text(i18n::Locale locale, const char *version,
                                              char *buffer, std::size_t capacity) noexcept {
  auto text = go_text::resolve(locale, generated::TextId::updates_available);
  const auto arg = i18n::FormatArgument::text("version", version);
  i18n::format_to(text.text, &arg, 1, buffer, capacity);
  text.text = buffer;
  return text;
}

}  // namespace hmi::apps::go
