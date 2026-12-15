#pragma once

#include <lvgl.h>

namespace hmi::boards::jc1060p470c::internal {

/** 마지막 입력을 보관하고 유효한 변화가 생긴 순회에서 LVGL 화면 갱신을 준비한다. */
class LvglPointerTiming {
 public:
  bool submit(const lv_indev_data_t& sample, lv_timer_t* refresh) noexcept {
    const bool moved = sample.state == LV_INDEV_STATE_PRESSED &&
        (sample.point.x != last_point_.x || sample.point.y != last_point_.y);
    const bool changed = sample.state != last_state_ || moved;
    if (refresh && changed) lv_timer_ready(refresh);
    last_state_ = sample.state;
    last_point_ = sample.point;
    return changed;
  }

  void resume(lv_indev_t* pointer, bool touch_wake) noexcept {
    last_state_ = LV_INDEV_STATE_RELEASED;
    if (pointer && touch_wake) {
      lv_indev_reset(pointer, nullptr);
      lv_indev_wait_release(pointer);
    }
  }

 private:
  lv_point_t last_point_{};
  lv_indev_state_t last_state_ = LV_INDEV_STATE_RELEASED;
};

}  // namespace hmi::boards::jc1060p470c::internal
