#include "internal/lvgl_port.hpp"

#include <Arduino.h>
#include <esp_attr.h>
#include <esp_lcd_panel_ops.h>
#if HMI_7IN_TOUCH_PROBE
#include <algorithm>
#include <esp_timer.h>
#endif

#include "config.hpp"
#include "log.hpp"

namespace hmi::boards::jc1060p470c::internal {
namespace {

static_assert(sizeof(lv_color_t) == 2,
              "JC1060P470C LVGL port requires RGB565 colors");
constexpr std::uint32_t kTouchReadPeriodMs = 10U;

// 현재 firmware는 display 한 개만 지원하며 callback은 Board lifetime과 함께 유지된다.
LvglPort *active_port = nullptr;

// Flash cache가 꺼진 ISR에서도 semaphore storage가 internal RAM에 남아 있어야 한다.
DRAM_ATTR StaticSemaphore_t refresh_semaphore_buffer;

bool IRAM_ATTR refresh_done(esp_lcd_panel_handle_t,
                            esp_lcd_dpi_panel_event_data_t *, void *context) {
  BaseType_t awakened = pdFALSE;
  xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(context), &awakened);
  return awakened == pdTRUE;
}

}  // namespace

bool LvglPort::bind_framebuffers() {
  auto *buffer_a = static_cast<lv_color_t *>(display_->framebuffer_a());
  auto *buffer_b = static_cast<lv_color_t *>(display_->framebuffer_b());
  if (buffer_a == nullptr || buffer_b == nullptr) {
    HMI_LOG_ERROR("[lvgl] framebuffer is not ready\r\n");
    return false;
  }
  constexpr std::size_t kBufferPixels =
      static_cast<std::size_t>(config::kScreenWidth) * config::kScreenHeight;
  lv_disp_draw_buf_init(&draw_buffer_, buffer_a, buffer_b, kBufferPixels);
  return true;
}

bool LvglPort::register_refresh_callback() {
  const esp_lcd_dpi_panel_event_callbacks_t callbacks = {
      .on_color_trans_done = nullptr,
      .on_refresh_done = refresh_done,
  };
  // 이전 panel의 refresh 신호가 남아 있으면 첫 flush가 너무 일찍 끝나므로 지운다.
  xSemaphoreTake(refresh_semaphore_, 0);
  if (esp_lcd_dpi_panel_register_event_callbacks(
          display_->panel_handle(), &callbacks, refresh_semaphore_) != ESP_OK) {
    HMI_LOG_ERROR("[lvgl] refresh callback registration failed\r\n");
    return false;
  }
  return true;
}

bool LvglPort::attach_display(MipiDsiDisplay &display) {
  display_ = &display;
  active_port = this;

  if (!bind_framebuffers()) {
    return false;
  }

  lv_disp_drv_init(&display_driver_);
  display_driver_.hor_res = config::kScreenWidth;
  display_driver_.ver_res = config::kScreenHeight;
  display_driver_.flush_cb = &LvglPort::display_flush;
  display_driver_.draw_buf = &draw_buffer_;
  display_driver_.full_refresh = 1;

  refresh_semaphore_ = xSemaphoreCreateBinaryStatic(&refresh_semaphore_buffer);
  if (refresh_semaphore_ == nullptr) {
    HMI_LOG_ERROR("[lvgl] refresh semaphore unavailable\r\n");
    return false;
  }

  if (!register_refresh_callback()) {
    return false;
  }

  display_handle_ = lv_disp_drv_register(&display_driver_);
  if (display_handle_) refresh_timer_ = _lv_disp_get_refr_timer(display_handle_);
  HMI_LOG_INFO("[lvgl] display registered %ux%u\r\n",
               static_cast<unsigned>(config::kScreenWidth),
               static_cast<unsigned>(config::kScreenHeight));
  return display_handle_ != nullptr;
}

bool LvglPort::reattach_display() {
  if (display_ == nullptr || display_handle_ == nullptr ||
      !bind_framebuffers() || !register_refresh_callback()) {
    return false;
  }
  // 새 framebuffer는 비어 있으므로 다음 timer 처리에서 화면 전체를 다시 그린다.
  lv_obj_invalidate(lv_disp_get_scr_act(display_handle_));
  return true;
}

void LvglPort::resume_after_sleep(bool touch_wake) {
  last_tick_ms_ = millis();
#if HMI_7IN_TOUCH_PROBE
  touch_probe_ = {};
#endif
  pointer_timing_.resume(touch_handle_, touch_wake);
  if (!display_handle_) return;
  if (touch_wake) lv_disp_trig_activity(display_handle_);
  lv_obj_invalidate(lv_disp_get_scr_act(display_handle_));
  lv_refr_now(display_handle_);
}

bool LvglPort::attach_touch(TouchController &touch) {
  touch_ = &touch;
  active_port = this;

  lv_indev_drv_init(&touch_driver_);
  touch_driver_.type = LV_INDEV_TYPE_POINTER;
  touch_driver_.read_cb = &LvglPort::touch_read;
  touch_driver_.user_data = this;
  touch_handle_ = lv_indev_drv_register(&touch_driver_);
#if !(HMI_7IN_TOUCH_PROBE && HMI_7IN_POINTER_BASELINE)
  if (touch_handle_) lv_timer_set_period(touch_driver_.read_timer, kTouchReadPeriodMs);
#endif
  HMI_LOG_INFO("[lvgl] touch registered=%s\r\n",
               touch_handle_ != nullptr ? "yes" : "no");
  return touch_handle_ != nullptr;
}

void LvglPort::tick(std::uint32_t now_ms) {
  if (last_tick_ms_ == 0) {
    last_tick_ms_ = now_ms;
  }
  lv_tick_inc(now_ms - last_tick_ms_);
  last_tick_ms_ = now_ms;
  lv_timer_handler();
#if HMI_7IN_TOUCH_PROBE
  if (touch_probe_.ended) {
    HMI_LOG_INFO("[7in-touch] frames=%lu avg_submit_us=%lu max_submit_us=%lu max_gap_us=%lu\r\n",
                 static_cast<unsigned long>(touch_probe_.frames),
                 static_cast<unsigned long>(touch_probe_.frames ? touch_probe_.submit_sum_us / touch_probe_.frames : 0),
                 static_cast<unsigned long>(touch_probe_.max_submit_us),
                 static_cast<unsigned long>(touch_probe_.max_gap_us));
    touch_probe_ = {};
  }
#endif
}

void LvglPort::display_flush(lv_disp_drv_t *driver, const lv_area_t *,
                             lv_color_t *colors) {
  LvglPort *self = active_port;
  if (self != nullptr && self->display_ != nullptr &&
      self->display_->panel_handle() != nullptr &&
      lv_disp_flush_is_last(driver)) {
    // 이전 refresh 신호를 지운 뒤 새 frame을 제출해 buffer 재사용 시점을 구분한다.
    xSemaphoreTake(self->refresh_semaphore_, 0);
    const esp_err_t result = esp_lcd_panel_draw_bitmap(
        self->display_->panel_handle(), 0, 0, config::kScreenWidth,
        config::kScreenHeight, colors);
    if (result == ESP_OK) {
#if HMI_7IN_TOUCH_PROBE
      auto& probe = self->touch_probe_;
      if (probe.pending_input_us != 0) {
        const auto elapsed = static_cast<std::uint32_t>(esp_timer_get_time() - probe.pending_input_us);
        probe.pending_input_us = 0;
        ++probe.frames;
        probe.submit_sum_us += elapsed;
        probe.max_submit_us = std::max(probe.max_submit_us, elapsed);
      }
#endif
      if (xSemaphoreTake(self->refresh_semaphore_, pdMS_TO_TICKS(100)) !=
          pdTRUE) {
        HMI_LOG_ERROR("[lvgl] display refresh timeout\r\n");
      } else {
        ++self->display_frame_sequence_;
      }
    } else {
      HMI_LOG_ERROR("[lvgl] display draw failed err=0x%x\r\n", result);
    }
  }
  lv_disp_flush_ready(driver);
}

void LvglPort::touch_read(lv_indev_drv_t *driver, lv_indev_data_t *data) {
  auto& port = *static_cast<LvglPort*>(driver->user_data);
#if HMI_7IN_TOUCH_PROBE
  const auto read_started = esp_timer_get_time();
#endif
  const auto point = port.touch_->read();
  data->state = point.pressed ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
  data->point.x = point.x;
  data->point.y = point.y;
  // 입력 타이머가 먼저 실행된다. 이벤트가 무효화한 영역을 이번 순회에서 그린다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/misc/lv_timer.c#L156-L170
#if HMI_7IN_TOUCH_PROBE && HMI_7IN_POINTER_BASELINE
  const bool changed = port.pointer_timing_.submit(*data, nullptr);
#else
  [[maybe_unused]] const bool changed = port.pointer_timing_.submit(*data, port.refresh_timer_);
#endif
#if HMI_7IN_TOUCH_PROBE
  auto& probe = port.touch_probe_;
  if (probe.last_read_us != 0) {
    const auto gap = static_cast<std::uint32_t>(read_started - probe.last_read_us);
    probe.max_gap_us = std::max(probe.max_gap_us, gap);
  }
  if (changed) probe.pending_input_us = read_started;
  if (point.pressed) {
    probe.last_read_us = read_started;
  } else if (probe.last_read_us != 0) {
    probe.ended = true;
    probe.last_read_us = 0;
  }
#endif
}

}  // namespace hmi::boards::jc1060p470c::internal
