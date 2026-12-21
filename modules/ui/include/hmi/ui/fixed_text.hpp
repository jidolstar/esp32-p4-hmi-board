#pragma once

#include <array>

#include "hmi/i18n/locale.hpp"
#include "hmi/ui/components.hpp"

namespace hmi::ui {

/** 정적 카탈로그 문자열과 글꼴을 연결한다. DOT 모드가 수정하는 텍스트만 복사한다. */
inline void set_fixed_label(lv_obj_t *object, OverlayText text) noexcept {
  lv_obj_set_style_text_font(object, text.font, 0);
  if (lv_label_get_long_mode(object) == LV_LABEL_LONG_DOT) lv_label_set_text(object, text.text);
  else lv_label_set_text_static(object, text.text);
}

/** 화면 수명의 레이블을 보관하고, 카탈로그의 정적 문구를 로케일에 맞춰 갱신한다. */
template <typename TextId, OverlayText (*Resolve)(i18n::Locale, TextId), std::size_t Capacity>
class FixedTextBindings {
 public:
  bool add(lv_obj_t *object, TextId id) noexcept {
    if (!object || count_ == objects_.size()) return false;
    objects_[count_] = object;
    ids_[count_++] = id;
    return true;
  }

  void refresh(i18n::Locale locale) const noexcept {
    for (std::size_t index = 0; index < count_; ++index) {
      set_fixed_label(objects_[index], Resolve(locale, ids_[index]));
    }
  }

  void clear() noexcept { count_ = 0; }

 private:
  // 포인터와 ID를 따로 보관해 항목별 정렬 패딩을 줄인다.
  std::array<lv_obj_t *, Capacity> objects_{};
  std::array<TextId, Capacity> ids_{};
  std::size_t count_ = 0;
};

}  // namespace hmi::ui
