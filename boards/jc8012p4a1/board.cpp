#include "board.hpp"

#include <Arduino.h>
#include <new>
#include <utility>

#include "internal/lvgl_port.hpp"
#include "internal/mipi_dsi_display.hpp"
#include "internal/touch_controller.hpp"

namespace hmi::boards::jc8012p4a1 {

struct Board::Runtime {
  internal::MipiDsiDisplay display;
  internal::TouchController touch;
  internal::LvglPort ui{display, touch};
};

Board::Board() = default;
Board::~Board() = default;

bool Board::begin() {
  if (runtime_) {
    return true;
  }
  std::unique_ptr<Runtime> candidate(new (std::nothrow) Runtime);
  if (!candidate) {
    Serial.println("[board] runtime allocation failed");
    return false;
  }
  const esp_err_t lcd = candidate->display.begin();
  if (lcd != ESP_OK) {
    Serial.printf("[board] JD9365 failed: %s\n", esp_err_to_name(lcd));
    return false;
  }
  Serial.println("[board] JD9365 ready");

  const esp_err_t touch = candidate->touch.begin();
  if (touch != ESP_OK) {
    Serial.printf("[board] GSL3680 failed: %s\n", esp_err_to_name(touch));
    return false;
  }
  Serial.println("[board] GSL3680 ready");
  if (!candidate->ui.begin()) {
    Serial.println("[board] LVGL registration failed");
    return false;
  }
  const esp_err_t light = candidate->display.backlight_on();
  if (light != ESP_OK) {
    Serial.printf("[board] backlight failed: %s\n", esp_err_to_name(light));
    return false;
  }
  runtime_ = std::move(candidate);
  return true;
}

void Board::tick() {
  if (runtime_) {
    runtime_->ui.tick();
  }
}

}  // namespace hmi::boards::jc8012p4a1
