#include "lvgl_port.hpp"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_log.h>

#include "mipi_dsi_display.hpp"
#include "touch_controller.hpp"

namespace hmi::boards::jc8012p4a1::internal {
namespace {

constexpr char kTag[] = "hmi-lvgl";
constexpr std::uint32_t kBufferPixels = display::kWidth * 20;
static_assert(sizeof(lv_color_t) == 2);

}  // namespace

LvglPort::LvglPort(MipiDsiDisplay &display, TouchController &touch)
    : display_(display), touch_(touch) {}

bool LvglPort::begin() {
  pixels_ = static_cast<lv_color_t *>(heap_caps_malloc(
      kBufferPixels * sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (pixels_ == nullptr) {
    ESP_LOGE(kTag, "PSRAM draw buffer allocation failed");
    return false;
  }
  if (!lv_is_initialized()) {
    lv_init();
  }
  lv_disp_draw_buf_init(&buffer_, pixels_, nullptr, kBufferPixels);

  lv_disp_drv_init(&display_driver_);
  display_driver_.hor_res = kPanelWidth;
  display_driver_.ver_res = kPanelHeight;
  display_driver_.sw_rotate = 1;
  display_driver_.rotated = LV_DISP_ROT_270;
  display_driver_.draw_buf = &buffer_;
  display_driver_.flush_cb = flush;
  display_driver_.user_data = this;
  lv_display_ = lv_disp_drv_register(&display_driver_);
  if (lv_display_ == nullptr) {
    return false;
  }

  lv_indev_drv_init(&pointer_driver_);
  pointer_driver_.type = LV_INDEV_TYPE_POINTER;
  pointer_driver_.disp = lv_display_;
  pointer_driver_.read_cb = read_pointer;
  pointer_driver_.user_data = this;
  lv_pointer_ = lv_indev_drv_register(&pointer_driver_);
  previous_ms_ = millis();
  return lv_pointer_ != nullptr;
}

LvglPort::~LvglPort() {
  if (lv_pointer_ != nullptr) {
    lv_indev_delete(lv_pointer_);
  }
  if (lv_display_ != nullptr) {
    lv_disp_remove(lv_display_);
  }
  heap_caps_free(pixels_);
}

void LvglPort::tick() {
  const std::uint32_t now = millis();
  lv_tick_inc(now - previous_ms_);
  previous_ms_ = now;
  lv_timer_handler();
  if (frame_failed_) {
    // 실패한 조각이 빠진 프레임을 제출하지 않고 다음 갱신에서 화면 전체를 복원한다.
    lv_obj_invalidate(lv_disp_get_scr_act(lv_display_));
    frame_failed_ = false;
  }
}

void LvglPort::flush(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *pixels) {
  auto &port = *static_cast<LvglPort *>(driver->user_data);
  if (!port.frame_failed_) {
    // LVGL이 회전한 마지막 조각이 도착할 때만 패널에 프레임을 제출한다.
    // LVGL v8.4.0 draw_buf_rotate()는 회전 중 재분할된 조각에도 마지막 flush 표시를 전달한다.
    // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L1144-L1158
    esp_err_t result = port.display_.stage(area->x1, area->y1, area->x2 + 1,
                                           area->y2 + 1, pixels);
    if (result == ESP_OK && lv_disp_flush_is_last(driver)) {
      result = port.display_.present();
    }
    if (result != ESP_OK) {
      port.frame_failed_ = true;
      ESP_LOGE(kTag, "LCD frame update failed: %s", esp_err_to_name(result));
    }
  }
  lv_disp_flush_ready(driver);
}

void LvglPort::read_pointer(lv_indev_drv_t *driver, lv_indev_data_t *data) {
  auto &port = *static_cast<LvglPort *>(driver->user_data);
  const bool pressed = port.touch_.read(port.last_point_);
  // LVGL은 이 네이티브 좌표에 display의 rotated 설정을 한 번 적용한다.
  data->point.x = port.last_point_.x;
  data->point.y = port.last_point_.y;
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

}  // namespace hmi::boards::jc8012p4a1::internal
