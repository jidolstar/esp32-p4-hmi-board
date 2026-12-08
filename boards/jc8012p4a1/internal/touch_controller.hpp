#pragma once

#include <driver/i2c_master.h>

#include "geometry.hpp"
#include "vendor/touch/esp_lcd_touch.h"

namespace hmi::boards::jc8012p4a1::internal {

/** GSL3680과 초기 I²C 버스를 소유하고 LVGL 포트에 패널 기준 단일 포인터를 전달한다. */
class TouchController {
 public:
  TouchController() = default;
  TouchController(const TouchController &) = delete;
  TouchController &operator=(const TouchController &) = delete;
  ~TouchController();

  esp_err_t begin();
  bool read(Point &position);

 private:
  i2c_master_bus_handle_t bus_ = nullptr;
  esp_lcd_panel_io_handle_t io_ = nullptr;
  esp_lcd_touch_handle_t touch_ = nullptr;
};

}  // namespace hmi::boards::jc8012p4a1::internal
