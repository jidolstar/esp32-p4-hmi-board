#pragma once

#include <cstdint>

#include <driver/gpio.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_io.h>
#include <esp_ldo_regulator.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "geometry.hpp"

namespace hmi::boards::jc8012p4a1::internal {

/** JD9365 전원과 DSI 핸들을 소유하고, 완성된 네이티브 프레임만 화면에 제출한다. */
class MipiDsiDisplay {
 public:
  MipiDsiDisplay() = default;
  MipiDsiDisplay(const MipiDsiDisplay &) = delete;
  MipiDsiDisplay &operator=(const MipiDsiDisplay &) = delete;
  ~MipiDsiDisplay();

  esp_err_t begin();
  esp_err_t backlight_on();
  esp_err_t set_backlight_level(std::uint8_t level);
  // 끝 좌표를 제외한 네이티브 영역을 쓰며, 반환 시 호출자가 픽셀을 재사용할 수 있다.
  esp_err_t stage(int x1, int y1, int x_end, int y_end, const void *pixels);
  esp_err_t present();

 private:
  bool pwm_ready_ = false;
  struct Region {
    int x1 = kPanelWidth;
    int y1 = kPanelHeight;
    int x_end = 0;
    int y_end = 0;

    void include(const Region &other);
  };

  esp_err_t reclaim_back_buffer();

  esp_ldo_channel_handle_t ldo_ = nullptr;
  esp_lcd_dsi_bus_handle_t bus_ = nullptr;
  esp_lcd_panel_io_handle_t io_ = nullptr;
  esp_lcd_panel_handle_t panel_ = nullptr;
  SemaphoreHandle_t refresh_events_ = nullptr;
  void *frames_[2]{};
  Region staged_{};
  Region last_presented_{};
  unsigned back_ = 1;
  unsigned refreshes_to_wait_ = 0;
};

}  // namespace hmi::boards::jc8012p4a1::internal
