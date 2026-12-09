#pragma once

#include <cstdint>
#include <lvgl.h>

#include "geometry.hpp"

namespace hmi::boards::jc8012p4a1::internal {

class MipiDsiDisplay;
class TouchController;

/** LCD와 터치를 빌려 LVGL 드라이버에 연결하고 draw buffer와 tick을 관리한다. */
class LvglPort {
 public:
  LvglPort(MipiDsiDisplay &display, TouchController &touch);
  LvglPort(const LvglPort &) = delete;
  LvglPort &operator=(const LvglPort &) = delete;
  ~LvglPort();

  bool begin();
  void tick();

 private:
  static void flush(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *pixels);
  static void read_pointer(lv_indev_drv_t *driver, lv_indev_data_t *data);

  MipiDsiDisplay &display_;
  TouchController &touch_;
  lv_color_t *pixels_ = nullptr;
  lv_disp_draw_buf_t buffer_{};
  lv_disp_drv_t display_driver_{};
  lv_indev_drv_t pointer_driver_{};
  lv_disp_t *lv_display_ = nullptr;
  lv_indev_t *lv_pointer_ = nullptr;
  std::uint32_t previous_ms_ = 0;
  Point last_point_{};
  bool frame_failed_ = false;
};

}  // namespace hmi::boards::jc8012p4a1::internal
