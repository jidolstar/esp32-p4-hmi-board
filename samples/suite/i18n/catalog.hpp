#pragma once

#include <array>

#include "generated/fixed_fonts.hpp"
#include "generated/text_catalog.hpp"
#include "hmi/i18n/format.hpp"
#include "hmi/ui/components.hpp"

namespace hmi::samples::suite::suite_text {

inline hmi::ui::OverlayText resolve(hmi::i18n::Locale locale, generated::TextId id) {
  return {generated::text(locale, id).data(), generated::fixed_font(generated::typography(id))};
}

inline void label(lv_obj_t *object, hmi::i18n::Locale locale, generated::TextId id) {
  lv_obj_set_style_text_font(object, generated::fixed_font(generated::typography(id)), 0);
  const char *caption = generated::text(locale, id).data();
  // LVGL의 DOT 모드는 말줄임표를 버퍼에 쓰므로 읽기 전용 카탈로그 값을 복사한다.
  if (lv_label_get_long_mode(object) == LV_LABEL_LONG_DOT) lv_label_set_text(object, caption);
  else lv_label_set_text_static(object, caption);
}

/** 화면과 같은 수명인 고정 레이블만 보관하고 로케일 변경 시 제자리에서 갱신한다. */
template <std::size_t Capacity>
class Bindings {
 public:
  bool add(lv_obj_t *object, generated::TextId id) noexcept {
    if (!object || count_ == objects_.size()) return false;
    objects_[count_] = object;
    ids_[count_++] = id;
    return true;
  }

  void refresh(hmi::i18n::Locale locale) const noexcept {
    for (std::size_t index = 0; index < count_; ++index) {
      label(objects_[index], locale, ids_[index]);
    }
  }

  void clear() noexcept { count_ = 0; }

 private:
  // 포인터와 16비트 ID를 별도로 두어 항목마다 정렬 padding이 생기지 않게 한다.
  std::array<lv_obj_t *, Capacity> objects_{};
  std::array<generated::TextId, Capacity> ids_{};
  std::size_t count_ = 0;
};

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
