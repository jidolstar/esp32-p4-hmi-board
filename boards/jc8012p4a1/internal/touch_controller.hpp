#pragma once

#include <driver/i2c_master.h>
#include <driver/gpio.h>

#include "geometry.hpp"
#include "vendor/touch/esp_lcd_touch.h"

namespace hmi::boards::jc8012p4a1::internal {

/** 보드 I²C 버스에 연결된 GSL3680을 소유하고 패널 기준 단일 포인터를 전달한다. */
class TouchController {
 public:
  TouchController() = default;
  TouchController(const TouchController &) = delete;
  TouchController &operator=(const TouchController &) = delete;
  ~TouchController();

  esp_err_t begin(i2c_master_bus_handle_t bus);
  bool read(Point &position);
  static constexpr gpio_num_t kInterrupt = GPIO_NUM_21;

 private:
  esp_lcd_panel_io_handle_t io_ = nullptr;
  esp_lcd_touch_handle_t touch_ = nullptr;
};

}  // namespace hmi::boards::jc8012p4a1::internal
