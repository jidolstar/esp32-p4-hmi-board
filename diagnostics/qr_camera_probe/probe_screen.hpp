#pragma once

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <lvgl.h>

#include "hmi/camera/rgb565_frame.hpp"

namespace hmi::diagnostics {

/** 실기기 진단의 LCD 화면이다. 카메라 프레임은 복사하는 동안만 읽는다. */
class QrProbeScreen {
 public:
  using Action = void (*)(void*) noexcept;
  enum class Tone { neutral, success, error };

  bool mount(Action start, Action cancel, void* context, Action pick_resolution = nullptr) noexcept {
    start_ = start;
    cancel_ = cancel;
    context_ = context;
    auto* display = lv_disp_get_default();
    if (!display) return false;
    auto* screen = lv_scr_act();
    lv_obj_clean(screen);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x091827), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    const auto width = lv_disp_get_hor_res(display);
    const auto height = lv_disp_get_ver_res(display);
    const lv_coord_t side = std::min<lv_coord_t>(440, height - 140);

    auto* title = label(screen, "QR Camera Test", &lv_font_montserrat_24, 0xF0F7FF);
    lv_obj_set_pos(title, 32, 28);
    auto* heading = label(screen, "Place the test QR inside the camera frame", &lv_font_montserrat_16, 0xAEC1D4);
    lv_obj_set_pos(heading, 32, 68);
    if (pick_resolution) {
      resolution_button_ = lv_btn_create(screen);
      lv_obj_set_size(resolution_button_, 190, 48);
      lv_obj_align(resolution_button_, LV_ALIGN_TOP_RIGHT, -32, 30);
      lv_obj_set_style_radius(resolution_button_, 12, 0);
      lv_obj_set_style_bg_color(resolution_button_, lv_color_hex(0x244763), 0);
      resolution_ = label(resolution_button_, "", &lv_font_montserrat_16, 0xF0F7FF);
      lv_obj_center(resolution_);
      lv_obj_add_event_cb(resolution_button_, [](lv_event_t* event) {
        auto& self = *static_cast<QrProbeScreen*>(lv_event_get_user_data(event));
        self.pick_resolution_(self.context_);
      }, LV_EVENT_CLICKED, this);
      pick_resolution_ = pick_resolution;
    }

    auto* viewport = lv_obj_create(screen);
    style_panel(viewport, 0x10273C);
    lv_obj_set_pos(viewport, 32, 105);
    lv_obj_set_size(viewport, side, side);
    preview_ = lv_img_create(viewport);
    lv_obj_add_flag(preview_, LV_OBJ_FLAG_HIDDEN);
    placeholder_ = label(viewport, "Camera preview", &lv_font_montserrat_16, 0xAEC1D4);
    lv_obj_center(placeholder_);
    auto* guide = lv_obj_create(viewport);
    lv_obj_remove_style_all(guide);
    lv_obj_clear_flag(guide, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(guide, side * 3 / 4, side * 3 / 4);
    lv_obj_set_style_radius(guide, 12, 0);
    lv_obj_set_style_border_color(guide, lv_color_hex(0x74C5FF), 0);
    lv_obj_set_style_border_width(guide, 2, 0);
    lv_obj_center(guide);

    auto* panel = lv_obj_create(screen);
    style_panel(panel, 0x10273C);
    lv_obj_set_pos(panel, 56 + side, 105);
    lv_obj_set_size(panel, width - side - 88, side);
    auto* section = label(panel, "SCAN STATUS", &lv_font_montserrat_16, 0xAEC1D4);
    lv_obj_align(section, LV_ALIGN_TOP_LEFT, 22, 21);
    status_ = label(panel, "", &lv_font_montserrat_24, 0xF0F7FF);
    detail_ = label(panel, "", &lv_font_montserrat_16, 0xCEDBED);
    for (auto* field : {status_, detail_}) {
      lv_obj_set_width(field, width - side - 136);
      lv_label_set_long_mode(field, LV_LABEL_LONG_WRAP);
      lv_obj_set_style_text_line_space(field, 5, 0);
    }
    lv_obj_align(status_, LV_ALIGN_TOP_LEFT, 22, 59);
    lv_obj_align(detail_, LV_ALIGN_TOP_LEFT, 22, 102);
    stats_ = label(panel, "Frames: 0     Time: 0 s", &lv_font_montserrat_16, 0xAEC1D4);
    lv_obj_align(stats_, LV_ALIGN_BOTTOM_LEFT, 22, -98);
    detections_ = label(panel, "", &lv_font_montserrat_16, 0xAEC1D4);
    lv_obj_align(detections_, LV_ALIGN_BOTTOM_LEFT, 22, -126);
    detections(0, 0, 0, 0);
    primary_ = lv_btn_create(panel);
    lv_obj_set_size(primary_, width - side - 136, 56);
    lv_obj_align(primary_, LV_ALIGN_BOTTOM_MID, 0, -22);
    lv_obj_set_style_radius(primary_, 12, 0);
    lv_obj_set_style_bg_color(primary_, lv_color_hex(0xA5D5FF), 0);
    caption_ = label(primary_, "START SCAN", &lv_font_montserrat_16, 0x10273C);
    lv_obj_center(caption_);
    lv_obj_add_event_cb(primary_, clicked, LV_EVENT_CLICKED, this);

    pixels_ = static_cast<lv_color_t*>(lv_mem_alloc(kPixels * kPixels * sizeof(lv_color_t)));
    if (pixels_) {
      descriptor_.header.cf = LV_IMG_CF_TRUE_COLOR;
      descriptor_.header.w = kPixels;
      descriptor_.header.h = kPixels;
      descriptor_.data_size = kPixels * kPixels * sizeof(lv_color_t);
      descriptor_.data = reinterpret_cast<const std::uint8_t*>(pixels_);
      lv_img_set_src(preview_, &descriptor_);
      lv_img_set_zoom(preview_, static_cast<std::uint16_t>((side - 4) * LV_IMG_ZOOM_NONE / kPixels));
      lv_obj_center(preview_);
    }
    return true;
  }

  void report(const char* title, const char* detail, Tone tone = Tone::neutral) noexcept {
    const auto color = tone == Tone::success ? 0x7BE0A8 : tone == Tone::error ? 0xFFB3A9 : 0xF0F7FF;
    lv_obj_set_style_text_color(status_, lv_color_hex(color), 0);
    lv_label_set_text(status_, title);
    lv_label_set_text(detail_, detail);
  }

  void progress(unsigned frames, unsigned long seconds) noexcept {
    if (frames == last_frames_ && seconds == last_seconds_) return;
    last_frames_ = frames;
    last_seconds_ = seconds;
    char text[64];
    std::snprintf(text, sizeof(text), "Frames: %u     Time: %lu s", frames, seconds);
    lv_label_set_text(stats_, text);
  }

  void set_scanning(bool active) noexcept {
    scanning_ = active;
    lv_label_set_text(caption_, active ? "CANCEL SCAN" : "START SCAN");
    if (resolution_button_) {
      if (active) lv_obj_add_state(resolution_button_, LV_STATE_DISABLED);
      else lv_obj_clear_state(resolution_button_, LV_STATE_DISABLED);
    }
    if (active) return;
    lv_obj_add_flag(preview_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(placeholder_, LV_OBJ_FLAG_HIDDEN);
    if (pixels_) {
      lv_img_cache_invalidate_src(&descriptor_);
      std::memset(pixels_, 0, descriptor_.data_size);
    }
  }

  void set_resolution(unsigned width) noexcept {
    if (!resolution_) return;
    char value[24];
    std::snprintf(value, sizeof(value), "SCAN %u x %u", width, width);
    lv_label_set_text(resolution_, value);
  }

  void detections(unsigned none, unsigned unreadable, unsigned invalid, unsigned multiple) noexcept {
    char text[96];
    std::snprintf(text, sizeof(text), "No QR: %u   Unreadable: %u   Invalid: %u   Multi: %u",
                  none, unreadable, invalid, multiple);
    lv_label_set_text(detections_, text);
  }

  [[nodiscard]] bool has_preview_buffer() const noexcept { return pixels_ != nullptr; }

  bool draw(const camera::CameraFrameView& frame) noexcept {
    // 인식기가 보는 RGB565 프레임의 중앙 정사각형을 같은 비율로 표시한다.
    if (!camera::copy_centered_rgb565(frame, reinterpret_cast<std::uint8_t*>(pixels_), kPixels)) return false;
    lv_obj_add_flag(placeholder_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(preview_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(preview_);
    return true;
  }

 private:
  static constexpr unsigned kPixels = 240;

  static void clicked(lv_event_t* event) noexcept {
    auto& self = *static_cast<QrProbeScreen*>(lv_event_get_user_data(event));
    (self.scanning_ ? self.cancel_ : self.start_)(self.context_);
  }

  static lv_obj_t* label(lv_obj_t* parent, const char* value, const lv_font_t* font,
                         std::uint32_t color) noexcept {
    auto* object = lv_label_create(parent);
    lv_obj_set_style_text_font(object, font, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    lv_label_set_text(object, value);
    return object;
  }

  static void style_panel(lv_obj_t* panel, std::uint32_t color) noexcept {
    lv_obj_remove_style_all(panel);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(panel, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, 16, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(0x2D4A62), 0);
    lv_obj_set_style_border_width(panel, 1, 0);
  }

  lv_obj_t* preview_ = nullptr;
  lv_obj_t* placeholder_ = nullptr;
  lv_obj_t* status_ = nullptr;
  lv_obj_t* detail_ = nullptr;
  lv_obj_t* stats_ = nullptr;
  lv_obj_t* detections_ = nullptr;
  lv_obj_t* primary_ = nullptr;
  lv_obj_t* caption_ = nullptr;
  lv_obj_t* resolution_button_ = nullptr;
  lv_obj_t* resolution_ = nullptr;
  lv_img_dsc_t descriptor_{};
  lv_color_t* pixels_ = nullptr;
  Action start_ = nullptr;
  Action cancel_ = nullptr;
  Action pick_resolution_ = nullptr;
  void* context_ = nullptr;
  unsigned last_frames_ = 0;
  unsigned long last_seconds_ = 0;
  bool scanning_ = false;
};

}  // namespace hmi::diagnostics
