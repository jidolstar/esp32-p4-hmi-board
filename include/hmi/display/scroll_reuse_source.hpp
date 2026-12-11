#pragma once

#include <cstdint>
#include <lvgl.h>

namespace hmi::display {

/** 불투명한 단색 뷰포트에서 모든 자식이 함께 움직일 때 세로 스크롤을 기록한다.
 *  부착한 객체는 user_data와 USER_1을 이 계약에 사용하며, 소스보다 먼저 삭제한다.
 */
class ScrollReuseSource {
 public:
  void attach(lv_obj_t *view) {
    lv_obj_set_user_data(view, this);
    lv_obj_add_flag(view, LV_OBJ_FLAG_USER_1);
    // LVGL은 자식을 이동한 뒤 이벤트를 보내고 뷰포트 전체를 무효화한다.
    // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_obj_scroll.c#L411-L424
    lv_obj_add_event_cb(view, [](lv_event_t *event) {
      auto &source = *static_cast<ScrollReuseSource *>(lv_event_get_user_data(event));
      ++source.sequence_;
    }, LV_EVENT_SCROLL, this);
  }

  static const ScrollReuseSource *get(lv_obj_t *view) {
    return view != nullptr && lv_obj_has_flag(view, LV_OBJ_FLAG_USER_1) ?
        static_cast<const ScrollReuseSource *>(lv_obj_get_user_data(view)) : nullptr;
  }

  [[nodiscard]] std::uint32_t sequence() const noexcept { return sequence_; }

 private:
  std::uint32_t sequence_ = 0;
};

}  // namespace hmi::display
