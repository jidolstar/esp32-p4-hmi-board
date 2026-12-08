#pragma once

#include <driver/gpio.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_io.h>
#include <esp_ldo_regulator.h>

namespace hmi::boards::jc8012p4a1::internal {

/** JD9365 전원과 DSI/DBI 핸들을 유지하고 네이티브 픽셀 범위의 전송을 담당한다. */
class MipiDsiDisplay {
 public:
  MipiDsiDisplay() = default;
  MipiDsiDisplay(const MipiDsiDisplay &) = delete;
  MipiDsiDisplay &operator=(const MipiDsiDisplay &) = delete;
  ~MipiDsiDisplay();

  esp_err_t begin();
  esp_err_t backlight_on();
  esp_err_t draw(int x1, int y1, int x_end, int y_end, const void *pixels);

 private:
  esp_ldo_channel_handle_t ldo_ = nullptr;
  esp_lcd_dsi_bus_handle_t bus_ = nullptr;
  esp_lcd_panel_io_handle_t io_ = nullptr;
  esp_lcd_panel_handle_t panel_ = nullptr;
};

}  // namespace hmi::boards::jc8012p4a1::internal
