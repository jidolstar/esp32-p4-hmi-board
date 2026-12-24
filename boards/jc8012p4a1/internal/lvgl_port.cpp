#include "lvgl_port.hpp"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <cstdlib>
#if HMI_LCD_CACHE_SAFE
#include <esp_timer.h>
#include "../../../platform/hmi/display/flash_scanout.h"
#endif
#if HMI_LCD_SCROLL_PROBE
#include <algorithm>
#include <cinttypes>
#include <esp_timer.h>
#endif

#include "mipi_dsi_display.hpp"
#include "touch_controller.hpp"
#if HMI_LCD_SCROLL_REUSE
#include "hmi/display/scroll_reuse_source.hpp"
#endif

namespace hmi::boards::jc8012p4a1::internal {
namespace {

constexpr char kTag[] = "hmi-lvgl";
constexpr std::uint32_t kBufferPixels = display::kWidth * 160;
constexpr std::uint32_t kFallbackBufferPixels = display::kWidth * 20;
constexpr std::uint32_t kTouchReadPeriodMs = 10;
static_assert(sizeof(lv_color_t) == 2);

}  // namespace

LvglPort::LvglPort(MipiDsiDisplay &display, TouchController &touch)
    : display_(display), touch_(touch) {}

bool LvglPort::begin() {
#if HMI_LCD_CACHE_SAFE
  hmi_scanout_init();
#endif
  // 스크롤 영역을 더 적은 조각으로 그려 같은 위젯과 글꼴을 반복 처리하는 비용을 줄인다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L603-L626
  constexpr auto caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT;
  auto buffer_pixels = kBufferPixels;
  pixels_ = static_cast<lv_color_t *>(heap_caps_malloc(
      buffer_pixels * sizeof(lv_color_t), caps));
  if (pixels_ == nullptr) {
    buffer_pixels = kFallbackBufferPixels;
    pixels_ = static_cast<lv_color_t *>(heap_caps_malloc(buffer_pixels * sizeof(lv_color_t), caps));
  }
  if (pixels_ == nullptr) {
    ESP_LOGE(kTag, "PSRAM draw buffer allocation failed");
    return false;
  }
  if (buffer_pixels == kBufferPixels && display_.supports_async_rotation()) {
    alternate_pixels_ = static_cast<lv_color_t *>(heap_caps_malloc(
        buffer_pixels * sizeof(lv_color_t), caps));
  }
  if (!lv_is_initialized()) {
    lv_init();
  }
  lv_disp_draw_buf_init(&buffer_, pixels_, alternate_pixels_, buffer_pixels);

  lv_disp_drv_init(&display_driver_);
  display_driver_.hor_res = kPanelWidth;
  display_driver_.ver_res = kPanelHeight;
  // rotated는 논리 해상도와 입력 좌표를 정한다. 픽셀은 뒤 프레임버퍼에 직접 회전한다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L1293-L1297
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_indev.c#L346-L354
  display_driver_.sw_rotate = 0;
  display_driver_.rotated = LV_DISP_ROT_270;
  display_driver_.draw_buf = &buffer_;
  display_driver_.flush_cb = flush;
  display_driver_.wait_cb = wait_for_flush;
  display_driver_.render_start_cb = begin_frame;
#if HMI_LCD_SCROLL_REUSE
  display_driver_.rounder_cb = record_invalidation;
#endif
#if HMI_LCD_SCROLL_PROBE
  display_driver_.monitor_cb = finish_frame;
#endif
  display_driver_.user_data = this;
  lv_display_ = lv_disp_drv_register(&display_driver_);
  if (lv_display_ == nullptr) {
    return false;
  }
#if HMI_LCD_SCROLL_PROBE
  install_draw_probe();
#endif
  refresh_timer_ = _lv_disp_get_refr_timer(lv_display_);
  lv_timer_set_cb(refresh_timer_, refresh_display);

  lv_indev_drv_init(&pointer_driver_);
  pointer_driver_.type = LV_INDEV_TYPE_POINTER;
  pointer_driver_.disp = lv_display_;
  pointer_driver_.read_cb = read_pointer;
  pointer_driver_.user_data = this;
  lv_pointer_ = lv_indev_drv_register(&pointer_driver_);
  if (lv_pointer_ == nullptr) {
    return false;
  }
  lv_timer_set_period(pointer_driver_.read_timer, kTouchReadPeriodMs);
  previous_ms_ = millis();
  return true;
}

LvglPort::~LvglPort() {
  finish_rotation();
  if (lv_pointer_ != nullptr) {
    lv_indev_delete(lv_pointer_);
  }
  if (lv_display_ != nullptr) {
    lv_disp_remove(lv_display_);
  }
  heap_caps_free(pixels_);
  heap_caps_free(alternate_pixels_);
}

void LvglPort::tick() {
  const std::uint32_t now = millis();
  lv_tick_inc(now - previous_ms_);
  previous_ms_ = now;
  lv_timer_handler();
#if HMI_LCD_SCROLL_PROBE
  if (gesture_.ended) {
    report_gesture();
    gesture_ = {};
    refresh_defers_since_frame_ = 0;
  }
#endif
  if (frame_failed_) {
    // 실패한 조각이 빠진 프레임을 제출하지 않고 다음 갱신에서 화면 전체를 복원한다.
#if HMI_LCD_SCROLL_REUSE
    previous_scroll_ = {};
#endif
    lv_obj_invalidate(lv_disp_get_scr_act(lv_display_));
    frame_failed_ = false;
  }
}

void LvglPort::resume_after_sleep(bool touch_wake) {
  previous_ms_ = millis();
  last_pressed_ = false;
  drag_refresh_.reset();
#if HMI_LCD_SCROLL_REUSE
  previous_scroll_ = {};
  reuse_plan_ = {};
#endif
  if (touch_wake) {
    lv_indev_wait_release(lv_pointer_);
    lv_disp_trig_activity(lv_display_);
  }
  lv_obj_invalidate(lv_disp_get_scr_act(lv_display_));
  lv_refr_now(lv_display_);
}

void LvglPort::flush(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *pixels) {
  auto &port = *static_cast<LvglPort *>(driver->user_data);
#if HMI_LCD_SCROLL_PROBE
  ++port.frame_pieces_;
#endif
  if (!port.frame_failed_) {
    // 마지막 논리 영역까지 뒤 버퍼에 모은 뒤 완성된 프레임을 제출한다.
    const bool last = lv_disp_flush_is_last(driver);
#if HMI_LCD_CACHE_SAFE
    hmi_scanout_lock();
    const auto transfer_started = esp_timer_get_time();
#endif
    esp_err_t result = port.display_.stage_landscape(
        area->x1, area->y1, area->x2 + 1, area->y2 + 1, pixels,
        port.alternate_pixels_ != nullptr && !last);
    if (port.display_.rotation_pending()) {
#if HMI_LCD_CACHE_SAFE
      // 비동기 전송이 끝날 때까지 LVGL 태스크가 이 잠금을 소유한다.
      port.rotation_started_us_ = transfer_started;
#endif
      return;
    }
    if (result == ESP_OK && last) {
#if HMI_LCD_SCROLL_PROBE
      const auto present_started = esp_timer_get_time();
#endif
      result = port.display_.present();
      if (result == ESP_OK) ++port.display_frame_sequence_;
#if HMI_LCD_SCROLL_PROBE
      const auto present_completed = esp_timer_get_time();
      port.present_us_ = static_cast<std::uint32_t>(present_completed - present_started);
      if (result == ESP_OK) {
        port.frame_submitted_us_ = present_completed;
      }
#endif
#if HMI_LCD_SCROLL_REUSE
      if (result == ESP_OK) {
        // lv_refr_now로 직접 제출한 경우에도 다음 복사의 기준은 실제 앞 버퍼와 같아야 한다.
        auto *view = port.last_pressed_ ? lv_indev_get_scroll_obj(port.lv_pointer_) : nullptr;
        port.remember_scroll_frame(view);
        port.invalidations_ = 0;
        port.uniform_invalidations_ = true;
      }
#endif
    }
#if HMI_LCD_CACHE_SAFE
    hmi_scanout_transfer_time(static_cast<std::uint32_t>(esp_timer_get_time() - transfer_started));
    hmi_scanout_unlock();
#endif
    if (result != ESP_OK) {
      port.frame_failed_ = true;
      ESP_LOGE(kTag, "LCD frame update failed: %s", esp_err_to_name(result));
    }
  }
  lv_disp_flush_ready(driver);
}

bool LvglPort::display_frame_confirmed_after(std::uint32_t baseline) noexcept {
  return display_frame_sequence_ != baseline && display_.wait_for_presented_frame() == ESP_OK;
}

void LvglPort::wait_for_flush(lv_disp_drv_t *driver) {
  auto &port = *static_cast<LvglPort *>(driver->user_data);
  // 부분 이중 버퍼에서 LVGL은 반대쪽 버퍼에 그린 뒤 다음 flush 전에 여기서 기다린다.
  // 마지막 조각은 동기로 처리해 프레임을 제출할 때 PPA 쓰기가 모두 끝나게 한다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L1168-L1205
  port.finish_rotation();
  lv_disp_flush_ready(driver);
}

void LvglPort::finish_rotation() {
  display_.wait_for_rotation();
#if HMI_LCD_CACHE_SAFE
  if (rotation_started_us_ != 0) {
    hmi_scanout_transfer_time(static_cast<std::uint32_t>(esp_timer_get_time() - rotation_started_us_));
    rotation_started_us_ = 0;
    hmi_scanout_unlock();
  }
#endif
}

void LvglPort::read_pointer(lv_indev_drv_t *driver, lv_indev_data_t *data) {
  auto &port = *static_cast<LvglPort *>(driver->user_data);
  const auto previous = port.last_point_;
#if HMI_LCD_SCROLL_PROBE
  const auto read_started = esp_timer_get_time();
#endif
  const bool pressed = port.touch_.read(port.last_point_);
  const bool moved = pressed &&
      (previous.x != port.last_point_.x || previous.y != port.last_point_.y);
  if (pressed != port.last_pressed_) {
    port.drag_refresh_.reset();
#if HMI_LCD_SCROLL_REUSE
    port.previous_scroll_ = {};
#endif
  }
  if (moved && port.last_pressed_) {
    const int dx = port.last_point_.y - previous.y;
    const int dy = previous.x - port.last_point_.x;
    const auto direction = lv_indev_get_scroll_dir(port.lv_pointer_);
    int delta = std::abs(dy) >= std::abs(dx) ? dy : dx;
    if (direction == LV_DIR_VER) {
      delta = dy;
    } else if (direction == LV_DIR_HOR) {
      delta = dx;
    }
    [[maybe_unused]] const bool reversed = port.drag_refresh_.note_motion(delta);
#if HMI_LCD_SCROLL_PROBE
    auto *scroll_obj = lv_indev_get_scroll_obj(port.lv_pointer_);
    if (reversed && scroll_obj != nullptr && (direction == LV_DIR_VER || direction == LV_DIR_HOR)) {
      ++port.gesture_.reversals;
      port.reversal_read_started_us_ = read_started;
      port.reversal_scroll_obj_ = scroll_obj;
      port.reversal_axis_ = direction;
      port.reversal_scroll_offset_ = direction == LV_DIR_VER ?
          lv_obj_get_scroll_y(scroll_obj) : lv_obj_get_scroll_x(scroll_obj);
    }
#endif
  }
  if (pressed != port.last_pressed_ || moved) {
    // 입력 타이머는 화면 타이머보다 먼저 순회한다. 입력 이벤트가 영역을 무효화하면
    // 같은 순회에서 그릴 수 있게 한다. 무효 영역이 없으면 추가 그리기를 하지 않는다.
    // https://github.com/lvgl/lvgl/blob/v8.4.0/src/misc/lv_timer.c#L156-L170
    // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_indev.c#L64-L103
    lv_timer_ready(port.refresh_timer_);
  }
#if HMI_LCD_SCROLL_PROBE
  const auto read_completed = esp_timer_get_time();
  port.sample_gesture(pressed, previous);
  if (pressed) {
    ++port.gesture_.touch_reads;
    port.gesture_.touch_read_us += read_completed - read_started;
  }
  if (!pressed) {
    port.motion_read_started_us_ = 0;
    port.reversal_read_started_us_ = 0;
    port.reversal_scroll_obj_ = nullptr;
  } else if (moved && port.last_pressed_ && lv_indev_get_scroll_obj(port.lv_pointer_) != nullptr) {
    port.motion_read_started_us_ = read_started;
  }
#endif
  port.last_pressed_ = pressed;
  // LVGL은 이 네이티브 좌표에 display의 rotated 설정을 한 번 적용한다.
  data->point.x = port.last_point_.x;
  data->point.y = port.last_point_.y;
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void LvglPort::refresh_display(lv_timer_t *timer) {
  auto &display = *static_cast<lv_disp_t *>(timer->user_data);
  auto &port = *static_cast<LvglPort *>(display.driver->user_data);
  auto *scroll_view = port.last_pressed_ ? lv_indev_get_scroll_obj(port.lv_pointer_) : nullptr;
  const bool dragging = scroll_view != nullptr;
#if HMI_LCD_SCROLL_PROBE
  port.check_reversal_motion();
#endif
  const auto remaining = port.drag_refresh_.delay_ms(lv_tick_get(), dragging, display.inv_p != 0);
  if (remaining != 0) {
    // 무효 영역을 그대로 두면 이후 입력이 같은 목록의 최신 위치에 반영된다.
    // LVGL은 원래 갱신 콜백을 실행할 때만 무효 영역을 소비한다.
    // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L266-L329
    lv_timer_set_period(timer, remaining);
#if HMI_LCD_SCROLL_PROBE
    ++port.gesture_.refresh_defers;
    ++port.refresh_defers_since_frame_;
#endif
    return;
  }
  lv_timer_set_period(timer, LV_DISP_DEF_REFR_PERIOD);
#if HMI_LCD_SCROLL_PROBE
  port.refresh_started_us_ = esp_timer_get_time();
#endif
#if HMI_LCD_SCROLL_REUSE
#if HMI_LCD_SCROLL_PROBE
  port.frame_reuse_ = port.prepare_scroll_reuse(display, scroll_view);
#else
  port.prepare_scroll_reuse(display, scroll_view);
#endif
#endif
  _lv_disp_refr_timer(timer);
#if HMI_LCD_SCROLL_REUSE
  port.reuse_plan_ = {};
#endif
#if HMI_LCD_SCROLL_PROBE
  port.frame_reuse_ = {};
  port.refresh_started_us_ = 0;
#endif
}

void LvglPort::begin_frame(lv_disp_drv_t *driver) {
  auto &port = *static_cast<LvglPort *>(driver->user_data);
  const auto &display = *port.lv_display_;
#if HMI_LCD_SCROLL_PROBE
  // 갱신 진입부터 이 콜백까지 레이아웃과 무효 영역 병합을 포함한다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L295-L312
  port.prepare_us_ = port.refresh_started_us_ != 0 ?
      esp_timer_get_time() - port.refresh_started_us_ : 0;
#endif
  bool full_overwrite = false;
  // LVGL 8.4는 이 시점에 영역 병합을 끝냈다. 실제로 그릴 단일 영역이 이전 변경을
  // 전부 덮을 때만 복사를 생략한다. 떨어진 여러 영역의 경계 상자로 판단하면 틈이 남는다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L540-L575
  for (std::uint16_t index = 0; index < display.inv_p; ++index) {
    const auto &area = display.inv_areas[index];
    if (!display.inv_area_joined[index] &&
        port.display_.redraw_covers_previous(area.x1, area.y1, area.x2 + 1, area.y2 + 1)) {
      full_overwrite = true;
      break;
    }
  }
#if HMI_LCD_SCROLL_REUSE
  full_overwrite = full_overwrite || port.reuse_plan_.valid;
#endif
  port.display_.begin_frame(full_overwrite);
#if HMI_LCD_SCROLL_PROBE
  // render_start_cb와 monitor_cb 사이에 LVGL의 프레임 그리기와 flush가 실행된다.
  // lv_tick_inc는 handler 밖에서 호출하므로 콜백 내부는 ESP Timer로 잰다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L540-L575
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_timer/include/esp_timer.h
  port.frame_started_us_ = esp_timer_get_time();
  port.frame_submitted_us_ = 0;
  port.frame_draw_ = {};
  port.frame_pieces_ = 0;
  port.measure_draw_ = port.gesture_.started_us != 0 && !port.gesture_.ended;
  port.present_us_ = 0;
#endif
#if HMI_LCD_SCROLL_REUSE
  if (port.reuse_plan_.valid) {
    const auto &from = port.reuse_plan_.source;
    const auto &to = port.reuse_plan_.destination;
    const auto result = port.display_.stage_scroll_copy(
        landscape_to_panel(from.x1, from.y1, from.x2 + 1, from.y2 + 1),
        landscape_to_panel(to.x1, to.y1, to.x2 + 1, to.y2 + 1));
    if (result != ESP_OK) {
      port.frame_failed_ = true;
      ESP_LOGE(kTag, "LCD scroll copy failed: %s", esp_err_to_name(result));
    }
  }
#endif
}

#if HMI_LCD_SCROLL_REUSE
void LvglPort::record_invalidation(lv_disp_drv_t *driver, lv_area_t *area) {
  auto &port = *static_cast<LvglPort *>(driver->user_data);
  // rounder_cb는 LVGL이 포함된 영역을 제거하기 전에도 호출된다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L235-L253
  if (port.invalidations_++ == 0) {
    port.invalidated_bounds_ = *area;
  } else if (!_lv_area_is_equal(area, &port.invalidated_bounds_)) {
    port.uniform_invalidations_ = false;
  }
}

LvglPort::ReuseDecision LvglPort::prepare_scroll_reuse(lv_disp_t &display, lv_obj_t *view) {
  if (view == nullptr) {
    return {ReuseReason::kNoActiveScroll};
  }
  const auto *source = hmi::display::ScrollReuseSource::get(view);
  if (source == nullptr) {
    return {ReuseReason::kNotOptedIn};
  }
  if (previous_scroll_.view != view) {
    return {ReuseReason::kNoPreviousFrame};
  }

  // 전체 그리기로 넘어가도 이전 제출 위치와의 차이를 같은 프레임의 로그에 남긴다.
  const std::int32_t delta_y = lv_obj_get_scroll_y(view) - previous_scroll_.scroll_y;
  const auto decision = [delta_y](ReuseReason reason) {
    return ReuseDecision{reason, delta_y, true};
  };
  if (display.inv_p != 1 || !uniform_invalidations_ ||
      invalidations_ != source->sequence() - previous_scroll_.sequence) {
    return decision(ReuseReason::kOtherDamage);
  }
  if (display.act_scr->scr_layout_inv || display.top_layer->scr_layout_inv ||
      display.sys_layer->scr_layout_inv) {
    return decision(ReuseReason::kLayoutPending);
  }
  if (display.prev_scr != nullptr ||
      lv_obj_get_child_cnt(display.top_layer) != 0 || lv_obj_get_child_cnt(display.sys_layer) != 0) {
    return decision(ReuseReason::kOverlay);
  }

  lv_area_t bounds;
  lv_obj_get_coords(view, &bounds);
  const auto &damage = display.inv_areas[0];
  lv_area_t expected = bounds;
  const auto extra = _lv_obj_get_ext_draw_size(view);
  lv_area_increase(&expected, extra, extra);
  // lv_obj_invalidate_area와 같은 변환 및 부모 클리핑을 적용해 화면 좌표를 비교한다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_obj_pos.c#L834-L861
  if (!_lv_area_is_equal(&bounds, &previous_scroll_.bounds)) {
    return decision(ReuseReason::kViewportChanged);
  }
  if (!lv_obj_area_is_visible(view, &expected) ||
      !_lv_area_is_in(&bounds, &damage, 0) ||
      !_lv_area_is_equal(&expected, &damage) ||
      !_lv_area_is_equal(&damage, &invalidated_bounds_)) {
    return decision(ReuseReason::kViewportDamage);
  }
  if (!display_.redraw_covers_previous(damage.x1, damage.y1, damage.x2 + 1, damage.y2 + 1)) {
    return decision(ReuseReason::kPreviousDamageOutside);
  }
  if (lv_obj_get_style_bg_opa(view, LV_PART_MAIN) != LV_OPA_COVER ||
      lv_obj_get_style_bg_grad_dir(view, LV_PART_MAIN) != LV_GRAD_DIR_NONE ||
      lv_obj_get_style_radius(view, LV_PART_MAIN) >= ScrollReusePlan::kSide ||
      lv_obj_get_style_border_width(view, LV_PART_MAIN) > ScrollReusePlan::kEdge) {
    return decision(ReuseReason::kStyle);
  }

  lv_area_t horizontal_bar, vertical_bar;
  lv_obj_get_scrollbar_area(view, &horizontal_bar, &vertical_bar);
  if (lv_area_get_size(&horizontal_bar) > 0 ||
      (lv_area_get_size(&vertical_bar) > 0 &&
       vertical_bar.x1 <= bounds.x2 - ScrollReusePlan::kSide &&
       vertical_bar.x2 >= bounds.x1 + ScrollReusePlan::kSide)) {
    return decision(ReuseReason::kScrollbar);
  }

  reuse_plan_ = plan_scroll_reuse(bounds, damage, -delta_y);
  if (!reuse_plan_.valid) {
    if (delta_y == 0) {
      return decision(ReuseReason::kNoVerticalMotion);
    }
    if (delta_y < -ScrollReusePlan::kMaxDelta || delta_y > ScrollReusePlan::kMaxDelta) {
      return decision(ReuseReason::kDeltaLimit);
    }
    return decision(ReuseReason::kNoOverlap);
  }
  // LVGL 8.4가 무효 영역을 병합하고 마지막 flush를 고르기 전에 네 띠로 바꾼다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L295-L313
  static_assert(LV_INV_BUF_SIZE >= 4);
  for (std::size_t i = 0; i < reuse_plan_.redraw.size(); ++i) {
    display.inv_areas[i] = reuse_plan_.redraw[i];
    display.inv_area_joined[i] = 0;
  }
  display.inv_p = reuse_plan_.redraw.size();
  return decision(ReuseReason::kApplied);
}

void LvglPort::remember_scroll_frame(lv_obj_t *view) {
  const auto *source = hmi::display::ScrollReuseSource::get(view);
  if (source == nullptr) {
    previous_scroll_ = {};
    return;
  }
  previous_scroll_.view = view;
  lv_obj_get_coords(view, &previous_scroll_.bounds);
  previous_scroll_.sequence = source->sequence();
  previous_scroll_.scroll_y = lv_obj_get_scroll_y(view);
}
#endif

#if HMI_LCD_SCROLL_PROBE
template <auto Callback, auto Bucket, typename... Args>
void LvglPort::time_draw(lv_draw_ctx_t *ctx, Args... args) {
  auto &port = *static_cast<LvglPort *>(ctx->user_data);
  const auto draw = port.original_draw_.*Callback;
  if (!port.measure_draw_) {
    draw(ctx, args...);
    return;
  }
  // 선·원호나 글리프가 내부에서 사각형을 그리는 경우 바깥 호출에만 시간을 더한다.
  port.measure_draw_ = false;
  const auto started = esp_timer_get_time();
  draw(ctx, args...);
  port.frame_draw_.*Bucket += esp_timer_get_time() - started;
  port.measure_draw_ = true;
}

void LvglPort::install_draw_probe() {
  // LVGL이 만든 이 디스플레이의 draw context에만 원래 백엔드를 부르는 래퍼를 연결한다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/draw/lv_draw.h#L71-L110
  auto &ctx = *display_driver_.draw_ctx;
  original_draw_ = ctx;
  ctx.user_data = this;
  ctx.draw_rect = time_draw<&lv_draw_ctx_t::draw_rect, &DrawTiming::rect_us>;
  ctx.draw_bg = time_draw<&lv_draw_ctx_t::draw_bg, &DrawTiming::rect_us>;
  ctx.draw_letter = time_draw<&lv_draw_ctx_t::draw_letter, &DrawTiming::glyph_us>;
  ctx.draw_line = time_draw<&lv_draw_ctx_t::draw_line, &DrawTiming::graphics_us>;
  ctx.draw_arc = time_draw<&lv_draw_ctx_t::draw_arc, &DrawTiming::graphics_us>;
  ctx.draw_polygon = time_draw<&lv_draw_ctx_t::draw_polygon, &DrawTiming::graphics_us>;
  ctx.draw_img_decoded = time_draw<&lv_draw_ctx_t::draw_img_decoded, &DrawTiming::graphics_us>;
}

void LvglPort::check_reversal_motion() {
  if (reversal_scroll_obj_ == nullptr) {
    return;
  }
  // 입력 콜백 뒤 LVGL이 실제 스크롤 좌표를 바꾼 경우에만 첫 제출을 기다린다.
  auto *scroll_obj = lv_indev_get_scroll_obj(lv_pointer_);
  if (scroll_obj != reversal_scroll_obj_ || reversal_scroll_offset_ ==
      (reversal_axis_ == LV_DIR_VER ? lv_obj_get_scroll_y(scroll_obj) : lv_obj_get_scroll_x(scroll_obj))) {
    reversal_read_started_us_ = 0;
  }
  reversal_scroll_obj_ = nullptr;
}

void LvglPort::finish_frame(lv_disp_drv_t *driver, std::uint32_t, std::uint32_t pixels) {
  auto &port = *static_cast<LvglPort *>(driver->user_data);
  const auto now = esp_timer_get_time();
  const auto elapsed = now - port.frame_started_us_;
  const auto motion_started = port.motion_read_started_us_;
  port.motion_read_started_us_ = 0;
  const auto defers = port.refresh_defers_since_frame_;
  port.refresh_defers_since_frame_ = 0;
  const auto timing = port.display_.take_frame_timing();
  auto &gesture = port.gesture_;
  port.measure_draw_ = false;
  if (gesture.started_us == 0 || gesture.ended || port.frame_failed_) {
    return;
  }
  const auto flush_us = timing.wait_us + timing.copy_us + timing.scroll_copy_us +
      timing.rotate_us + port.present_us_;
  const auto render_us = std::max<std::int64_t>(0, elapsed - flush_us);
  const auto measured_draw_us = static_cast<std::int64_t>(port.frame_draw_.rect_us +
      port.frame_draw_.glyph_us + port.frame_draw_.graphics_us);
  ++gesture.frames;
  gesture.pixels += pixels;
  gesture.render_us += render_us;
  gesture.prepare_us += port.prepare_us_;
  gesture.draw.rect_us += port.frame_draw_.rect_us;
  gesture.draw.glyph_us += port.frame_draw_.glyph_us;
  gesture.draw.graphics_us += port.frame_draw_.graphics_us;
  gesture.other_draw_us += std::max<std::int64_t>(0, render_us - measured_draw_us);
  gesture.pieces += port.frame_pieces_;
  gesture.wait_us += timing.wait_us;
  gesture.copy_us += timing.copy_us;
  gesture.scroll_copy_us += timing.scroll_copy_us;
#if HMI_LCD_SCROLL_REUSE
  const bool reused = port.reuse_plan_.valid;
  if (reused) {
    ++gesture.reuse_frames;
    gesture.reuse_draw_us += render_us;
  }
#else
  constexpr bool reused = false;
#endif
  gesture.rotate_us += timing.rotate_us;
  gesture.present_us += port.present_us_;
  gesture.ppa_ops += timing.ppa_ops;
  gesture.async_ops += timing.async_ops;
  gesture.copies_skipped += timing.copy_skipped;
  const auto reversal_started = port.reversal_read_started_us_;
  const bool reversal = reversal_started != 0 && port.reversal_scroll_obj_ == nullptr &&
      port.frame_submitted_us_ != 0;
  if (motion_started != 0 && motion_started <= port.frame_started_us_) {
    const auto submit_us = static_cast<std::uint32_t>(now - motion_started);
    const auto touch_to_draw_us = static_cast<std::uint32_t>(port.frame_started_us_ - motion_started);
    ++gesture.motion_frames;
    gesture.touch_to_draw_us += touch_to_draw_us;
    gesture.touch_to_submit_us += submit_us;
    if (gesture.slowest.index == 0 || submit_us > gesture.slowest.touch_to_submit_us) {
      auto &slowest = gesture.slowest;
      slowest.index = gesture.frames;
      slowest.touch_to_submit_us = submit_us;
      slowest.touch_to_draw_us = touch_to_draw_us;
      slowest.prepare_us = static_cast<std::uint32_t>(port.prepare_us_);
      slowest.draw_us = static_cast<std::uint32_t>(render_us);
      slowest.wait_us = timing.wait_us;
      slowest.copy_us = timing.copy_us;
      slowest.scroll_copy_us = timing.scroll_copy_us;
      slowest.rotate_us = timing.rotate_us;
      slowest.rotation_wait_us = timing.rotation_wait_us;
      slowest.present_us = port.present_us_;
      slowest.defers = defers;
      slowest.pixels = pixels;
      slowest.reuse = port.frame_reuse_;
      slowest.reused = reused;
      slowest.reversal = reversal;
    }
  }
  if (reversal) {
    port.reversal_read_started_us_ = 0;
    ++gesture.reversal_frames;
    gesture.reuse_reversal_frames += reused;
    gesture.reversal_to_draw_us += port.frame_started_us_ - reversal_started;
    const auto submit_us = static_cast<std::uint32_t>(port.frame_submitted_us_ - reversal_started);
    gesture.reversal_to_submit_us += submit_us;
    gesture.max_reversal_to_submit_us = std::max(gesture.max_reversal_to_submit_us, submit_us);
  }
}

void LvglPort::sample_gesture(bool pressed, Point previous) {
  if (!pressed) {
    gesture_.ended = gesture_.started_us != 0;
    return;
  }
  const auto now = esp_timer_get_time();
  if (gesture_.started_us == 0) {
    gesture_.started_us = now;
  } else {
    const auto gap = static_cast<std::uint32_t>(now - gesture_.last_touch_us);
    gesture_.max_touch_gap_us = std::max(gesture_.max_touch_gap_us, gap);
    gesture_.moves += previous.x != last_point_.x || previous.y != last_point_.y;
  }
  gesture_.last_touch_us = now;
}

const char *LvglPort::reuse_reason_name(ReuseReason reason) {
  switch (reason) {
    case ReuseReason::kDisabled: return "disabled";
    case ReuseReason::kDirectRefresh: return "direct_refresh";
    case ReuseReason::kNoActiveScroll: return "no_active_scroll";
    case ReuseReason::kNotOptedIn: return "not_opted_in";
    case ReuseReason::kNoPreviousFrame: return "no_previous_frame";
    case ReuseReason::kOtherDamage: return "other_damage";
    case ReuseReason::kLayoutPending: return "layout_pending";
    case ReuseReason::kOverlay: return "overlay_or_transition";
    case ReuseReason::kViewportChanged: return "viewport_changed";
    case ReuseReason::kViewportDamage: return "viewport_damage";
    case ReuseReason::kPreviousDamageOutside: return "previous_damage_outside";
    case ReuseReason::kStyle: return "unsupported_style";
    case ReuseReason::kScrollbar: return "scrollbar_overlap";
    case ReuseReason::kNoVerticalMotion: return "no_vertical_motion";
    case ReuseReason::kDeltaLimit: return "delta_limit";
    case ReuseReason::kNoOverlap: return "no_copy_overlap";
    case ReuseReason::kApplied: return "applied";
  }
  return "unknown";
}

void LvglPort::report_gesture() {
  const auto held_ms = (gesture_.last_touch_us - gesture_.started_us) / 1000;
  if (held_ms < 500 || gesture_.moves < 3 || gesture_.frames == 0) {
    return;
  }
  const auto average = [count = gesture_.frames](std::uint64_t sum) {
    return static_cast<std::uint32_t>(sum / count);
  };
  const auto motion_average = [count = gesture_.motion_frames](std::uint64_t sum) {
    return count != 0 ? static_cast<std::uint32_t>(sum / count) : 0U;
  };
  const auto reversal_average = [count = gesture_.reversal_frames](std::uint64_t sum) {
    return count != 0 ? static_cast<std::uint32_t>(sum / count) : 0U;
  };
  const auto reuse_average = [count = gesture_.reuse_frames](std::uint64_t sum) {
    return count != 0 ? static_cast<std::uint32_t>(sum / count) : 0U;
  };
#if HMI_LCD_SCROLL_REUSE
  constexpr unsigned reuse_enabled = 1;
#else
  constexpr unsigned reuse_enabled = 0;
#endif
  // 드래그 도중 UART 출력을 피한다. FPS 계산에는 held_ms와 frames를 사용한다.
  Serial.printf("[lcd-scroll] held_ms=%" PRId64 " frames=%" PRIu32 " moves=%" PRIu32
                " max_touch_gap_us=%" PRIu32 " px/frame=%" PRIu32
                " avg_us/frame draw=%" PRIu32 " wait=%" PRIu32 " copy=%" PRIu32
                " rotate=%" PRIu32 " present=%" PRIu32 " ppa_ops=%" PRIu32
                " copy_skip=%" PRIu32 " async_ops=%" PRIu32
                " touch_read_us=%" PRIu32 " motion_frames=%" PRIu32
                " touch_to_draw_us=%" PRIu32 " touch_to_submit_us=%" PRIu32
                " max_touch_to_submit_us=%" PRIu32 " refresh_defers=%" PRIu32 "\n",
                held_ms, gesture_.frames, gesture_.moves, gesture_.max_touch_gap_us,
                average(gesture_.pixels), average(gesture_.render_us), average(gesture_.wait_us),
                average(gesture_.copy_us), average(gesture_.rotate_us), average(gesture_.present_us),
                gesture_.ppa_ops, gesture_.copies_skipped, gesture_.async_ops,
                static_cast<std::uint32_t>(gesture_.touch_read_us / gesture_.touch_reads),
                gesture_.motion_frames, motion_average(gesture_.touch_to_draw_us),
                motion_average(gesture_.touch_to_submit_us), gesture_.slowest.touch_to_submit_us,
                gesture_.refresh_defers);
  Serial.printf("[lcd-scroll-detail] frames=%" PRIu32 " pieces=%" PRIu32
                " avg_us/frame prepare=%" PRIu32 " rect=%" PRIu32 " glyph=%" PRIu32
                " graphics=%" PRIu32 " other_draw=%" PRIu32
                " reversals=%" PRIu32 " reversal_frames=%" PRIu32
                " reversal_to_draw_us=%" PRIu32 " reversal_to_submit_us=%" PRIu32
                " max_reversal_to_submit_us=%" PRIu32
                " reuse_enabled=%u reuse_frames=%" PRIu32 " reuse_reversal_frames=%" PRIu32
                " scroll_copy_us=%" PRIu32 " reuse_draw_us=%" PRIu32 "\n",
                gesture_.frames, gesture_.pieces, average(gesture_.prepare_us),
                average(gesture_.draw.rect_us), average(gesture_.draw.glyph_us),
                average(gesture_.draw.graphics_us), average(gesture_.other_draw_us),
                gesture_.reversals, gesture_.reversal_frames,
                reversal_average(gesture_.reversal_to_draw_us),
                reversal_average(gesture_.reversal_to_submit_us), gesture_.max_reversal_to_submit_us,
                reuse_enabled, gesture_.reuse_frames, gesture_.reuse_reversal_frames,
                reuse_average(gesture_.scroll_copy_us), reuse_average(gesture_.reuse_draw_us));
  const auto &slowest = gesture_.slowest;
  if (slowest.index != 0) {
    Serial.printf("[lcd-scroll-max] frame=%" PRIu32 " reused=%u reversal=%u pixels=%" PRIu32
                  " scroll_dy_px=%" PRId32 " scroll_dy_valid=%u reuse_reason=%s"
                  " touch_to_submit_us=%" PRIu32 " touch_to_draw_us=%" PRIu32
                  " prepare_us=%" PRIu32 " refresh_defers=%" PRIu32
                  " wait_us=%" PRIu32 " copy_us=%" PRIu32 " scroll_copy_us=%" PRIu32
                  " draw_us=%" PRIu32 " rotate_us=%" PRIu32 " rotation_wait_us=%" PRIu32
                  " present_us=%" PRIu32 "\n",
                  slowest.index, static_cast<unsigned>(slowest.reused),
                  static_cast<unsigned>(slowest.reversal), slowest.pixels,
                  slowest.reuse.delta_y, static_cast<unsigned>(slowest.reuse.delta_valid),
                  reuse_reason_name(slowest.reuse.reason),
                  slowest.touch_to_submit_us, slowest.touch_to_draw_us, slowest.prepare_us,
                  slowest.defers, slowest.wait_us, slowest.copy_us, slowest.scroll_copy_us,
                  slowest.draw_us, slowest.rotate_us, slowest.rotation_wait_us, slowest.present_us);
  }
}
#endif

}  // namespace hmi::boards::jc8012p4a1::internal
