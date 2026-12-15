#include "hmi/ui/screen_wake_guard.hpp"

namespace hmi::ui {

ScreenWakeGuard::~ScreenWakeGuard() { destroy(); }

bool ScreenWakeGuard::create(lv_obj_t* layer) noexcept {
  if (root_ != nullptr) {
    return true;
  }
  lv_obj_t* parent = layer != nullptr ? layer : lv_layer_top();
  if (parent == nullptr) {
    return false;
  }
  root_ = lv_obj_create(parent);
  if (root_ == nullptr) {
    return false;
  }
  // 그림 없이 입력만 받도록 theme style을 모두 지우고 화면 전체를 덮는다.
  lv_obj_remove_style_all(root_);
  lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
  lv_obj_set_pos(root_, 0, 0);
  lv_obj_set_style_bg_opa(root_, LV_OPA_TRANSP, 0);
  lv_obj_add_flag(root_, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(root_, &ScreenWakeGuard::handle_press, LV_EVENT_PRESSED,
                      nullptr);
  active_ = true;
  set_active(false);
  return true;
}

void ScreenWakeGuard::destroy() noexcept {
  if (root_ != nullptr) {
    lv_obj_del(root_);
    root_ = nullptr;
  }
  active_ = false;
}

void ScreenWakeGuard::set_active(bool active) noexcept {
  if (root_ == nullptr || active == active_) {
    return;
  }
  active_ = active;
  if (active) {
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(root_);
  } else {
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
  }
}

void ScreenWakeGuard::handle_press(lv_event_t* event) noexcept {
  (void)event;
  // 깨운 뒤 guard가 곧 숨겨져도 이 터치가 아래 widget의 click이 되지 않게 끝까지 무시한다.
  if (lv_indev_t* indev = lv_indev_get_act()) {
    lv_indev_wait_release(indev);
  }
}

}  // namespace hmi::ui
