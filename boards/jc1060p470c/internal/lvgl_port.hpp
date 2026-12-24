#pragma once

#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <lvgl.h>

#include "internal/mipi_dsi_display.hpp"
#include "internal/lvgl_pointer_timing.hpp"
#include "internal/touch_controller.hpp"

namespace hmi::boards::jc1060p470c::internal {

/**
 * Board의 display와 touch를 LVGL 8.4 driver API에 연결한다.
 *
 * ESP LCD가 소유한 두 framebuffer를 빌려 full-refresh draw buffer로 사용한다.
 * 앱 화면은 만들지 않으며 Board가 이 객체의 lifetime과 tick 호출을 소유한다.
 */
class LvglPort {
 public:
  bool attach_display(MipiDsiDisplay &display);
  bool attach_touch(TouchController &touch);
  /**
   * display 출력이 다시 만들어진 뒤 새 framebuffer와 refresh callback을 연결하고 화면 전체를
   * 다시 그리게 한다. 출력이 없는 동안에는 `tick`을 호출하면 안 된다.
   */
  bool reattach_display();
  /** 복귀한 현재 화면을 그린다. 깨운 터치는 다음 해제까지 LVGL 버튼으로 전달하지 않는다. */
  void resume_after_sleep(bool touch_wake);
  void tick(std::uint32_t now_ms);
  [[nodiscard]] std::uint32_t display_frame_sequence() const noexcept { return display_frame_sequence_; }

 private:
  bool bind_framebuffers();
  bool register_refresh_callback();
  static void display_flush(lv_disp_drv_t *driver, const lv_area_t *area,
                            lv_color_t *colors);
  static void touch_read(lv_indev_drv_t *driver, lv_indev_data_t *data);

  MipiDsiDisplay *display_ = nullptr;
  TouchController *touch_ = nullptr;
  lv_disp_draw_buf_t draw_buffer_{};
  lv_disp_drv_t display_driver_{};
  lv_indev_drv_t touch_driver_{};
  lv_disp_t *display_handle_ = nullptr;
  lv_indev_t *touch_handle_ = nullptr;
  lv_timer_t *refresh_timer_ = nullptr;
  LvglPointerTiming pointer_timing_{};
  SemaphoreHandle_t refresh_semaphore_ = nullptr;
  std::uint32_t last_tick_ms_ = 0;
  std::uint32_t display_frame_sequence_ = 0;
#if HMI_7IN_TOUCH_PROBE
  struct TouchProbe {
    std::int64_t last_read_us = 0;
    std::int64_t pending_input_us = 0;
    std::uint32_t frames = 0;
    std::uint32_t submit_sum_us = 0;
    std::uint32_t max_gap_us = 0;
    std::uint32_t max_submit_us = 0;
    bool ended = false;
  } touch_probe_;
#endif
};

}  // namespace hmi::boards::jc1060p470c::internal
