#pragma once

#include <lvgl.h>

namespace hmi::ui {

/**
 * 화면이 어둡거나 꺼진 동안 깨우는 첫 터치가 아래 widget에 전달되지 않게 막는 투명 guard다.
 *
 * LVGL top layer에 화면 전체를 덮는 투명 clickable object 하나를 만들고 표시 여부만 바꾼다.
 * 눌리면 그 터치를 손을 뗄 때까지 무시하도록 입력 장치에 요청하므로, 터치 도중 guard가
 * 숨겨져도 아래 버튼이 눌리지 않는다. 화면 그림은 바꾸지 않으며 절전 정책은 알지 않는다.
 * object는 top layer가 소유하고 `destroy`나 소멸자에서 지운다. LVGL thread에서만 호출한다.
 */
class ScreenWakeGuard {
 public:
  ScreenWakeGuard() = default;
  ScreenWakeGuard(const ScreenWakeGuard&) = delete;
  ScreenWakeGuard& operator=(const ScreenWakeGuard&) = delete;
  ~ScreenWakeGuard();

  // `layer`가 nullptr이면 기본 display의 top layer를 사용한다.
  bool create(lv_obj_t* layer = nullptr) noexcept;
  void destroy() noexcept;
  // true이면 화면 전체 입력을 받아 버린다.
  void set_active(bool active) noexcept;
  [[nodiscard]] bool active() const noexcept { return active_; }
  [[nodiscard]] lv_obj_t* object() const noexcept { return root_; }

 private:
  static void handle_press(lv_event_t* event) noexcept;

  lv_obj_t* root_ = nullptr;
  bool active_ = false;
};

static_assert(sizeof(ScreenWakeGuard) <= 16U,
              "ScreenWakeGuard는 widget handle과 표시 상태만 보관해야 한다");

}  // namespace hmi::ui
