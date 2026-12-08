#include "touch_controller.hpp"

#include <cstdint>
#include <esp_check.h>

#include "vendor/touch/esp_lcd_gsl3680.h"

namespace hmi::boards::jc8012p4a1::internal {
namespace {

constexpr char kTag[] = "gsl3680-board";

}  // namespace

esp_err_t TouchController::begin() {
  i2c_master_bus_config_t bus{};
  bus.i2c_port = I2C_NUM_0;
  bus.sda_io_num = GPIO_NUM_7;
  bus.scl_io_num = GPIO_NUM_8;
  bus.clk_source = I2C_CLK_SRC_DEFAULT;
  bus.glitch_ignore_cnt = 7;
  bus.flags.enable_internal_pullup = true;
  ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus, &bus_), kTag, "touch I2C bus");

  esp_lcd_panel_io_i2c_config_t io = ESP_LCD_TOUCH_IO_I2C_GSL3680_CONFIG();
  io.scl_speed_hz = 400000;
  ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus_, &io, &io_), kTag, "touch IO");

  esp_lcd_touch_config_t config{};
  config.x_max = kPanelWidth;
  config.y_max = kPanelHeight;
  config.rst_gpio_num = GPIO_NUM_22;
  config.int_gpio_num = GPIO_NUM_21;
  esp_lcd_touch_handle_t touch = nullptr;
  const esp_err_t result = esp_lcd_touch_new_i2c_gsl3680(io_, &config, &touch);
  // 제조사 드라이버는 일부 실패 경로에서 이미 해제한 out 포인터를 돌려준다.
  if (result == ESP_OK) {
    touch_ = touch;
  }
  return result;
}

TouchController::~TouchController() {
  if (touch_ != nullptr) {
    esp_lcd_touch_del(touch_);
  }
  if (io_ != nullptr) {
    esp_lcd_panel_io_del(io_);
  }
  if (bus_ != nullptr) {
    i2c_del_master_bus(bus_);
  }
}

bool TouchController::read(Point &position) {
  if (esp_lcd_touch_read_data(touch_) != ESP_OK) {
    return false;
  }
  std::uint16_t x = 0;
  std::uint16_t y = 0;
  std::uint16_t strength = 0;
  std::uint8_t points = 0;
  if (!esp_lcd_touch_get_coordinates(touch_, &x, &y, &strength, &points, 1)) {
    return false;
  }
  position = panel_touch(x, y);
  return true;
}

}  // namespace hmi::boards::jc8012p4a1::internal
