#pragma once

#include <array>
#include <cstdint>
#include <deque>

#include <SDL.h>
#include <lvgl.h>

#include "hmi/display/geometry.hpp"
#include "profiles/runtime/app_contract.hpp"

namespace hmi::platform::windows {

/** SDL 창과 LVGL 표시·포인터 드라이버를 소유한다. 호스트는 앱을 먼저 파괴한다. */
class SdlLvglPort {
 public:
  /** 확정된 키보드 입력, 붙여넣기 문자열과 편집 키를 호스트가 선택한 앱으로 전달한다. */
  struct TextInput {
    void *context = nullptr;
    void (*text)(void *, const char *) = nullptr;
    void (*key)(void *, profiles::AppKey) = nullptr;
  };
  SdlLvglPort() = default;
  SdlLvglPort(const SdlLvglPort &) = delete;
  SdlLvglPort &operator=(const SdlLvglPort &) = delete;
  ~SdlLvglPort();

  bool begin(const char *title, bool visible = true,
             lv_coord_t width = display::kWidth, lv_coord_t height = display::kHeight);
  bool process_events();
  void set_text_input(TextInput input);
  void tick();
  bool set_backlight_level(std::uint8_t level);
  /** -1은 설정 밝기, 0은 소등, 1~10은 임시 밝기다. */
  bool set_backlight_override(int level);
  bool wait_for_wake();
  bool save_screenshot(const char *path);

 private:
  struct PointerState {
    lv_coord_t x = 0;
    lv_coord_t y = 0;
    bool pressed = false;
  };

  static void flush(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *pixels);
  static void read_pointer(lv_indev_drv_t *driver, lv_indev_data_t *data);
  void render();
  void set_pointer_position(int x, int y);
  void shutdown();

  SDL_Window *window_ = nullptr;
  SDL_Renderer *renderer_ = nullptr;
  SDL_Texture *texture_ = nullptr;
  lv_disp_t *display_ = nullptr;
  lv_indev_t *pointer_ = nullptr;
  lv_disp_draw_buf_t draw_buffer_{};
  lv_disp_drv_t display_driver_{};
  lv_indev_drv_t pointer_driver_{};
  std::array<lv_color_t, display::kWidth * 40> pixels_{};
  PointerState current_pointer_;
  std::deque<PointerState> button_edges_;
  std::uint32_t last_tick_ms_ = 0;
  bool sdl_initialized_ = false;
  TextInput text_input_{};
  int backlight_override_ = -1;
  std::uint8_t brightness_ = 10;
  SDL_Scancode wake_key_ = SDL_SCANCODE_UNKNOWN;
  bool drop_pointer_until_release_ = false;
  bool exit_requested_ = false;
};

}  // namespace hmi::platform::windows
