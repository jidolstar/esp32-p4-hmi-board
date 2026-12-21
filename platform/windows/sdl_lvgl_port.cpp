#include "sdl_lvgl_port.hpp"

#include <algorithm>
#include <cstdio>
#include <memory>

namespace hmi::platform::windows {
namespace {

static_assert(sizeof(lv_color_t) == 2);

SDL_Point initial_window_size(bool visible, int width, int height) {
  SDL_Rect usable{};
  if (!visible || SDL_GetDisplayUsableBounds(0, &usable) != 0) {
    return {width, height};
  }
  const double scale = std::min(
      {1.0, std::max(1, usable.w - 32) / static_cast<double>(width),
       std::max(1, usable.h - 80) / static_cast<double>(height)});
  return {std::max(1, static_cast<int>(width * scale)),
          std::max(1, static_cast<int>(height * scale))};
}

}  // namespace

bool SdlLvglPort::begin(const char *title, bool visible, lv_coord_t width,
                       lv_coord_t height) {
  if (width <= 0 || height <= 0 || static_cast<std::size_t>(width) > pixels_.size()) {
    return false;
  }
  SDL_SetMainReady();
  if (sdl_initialized_ || SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
    std::fprintf(stderr, "SDL initialization: %s\n", SDL_GetError());
    return false;
  }
  sdl_initialized_ = true;
  const SDL_Point size = initial_window_size(visible, width, height);
  const auto visibility = visible ? SDL_WINDOW_SHOWN : SDL_WINDOW_HIDDEN;
  window_ = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                             size.x, size.y, visibility | SDL_WINDOW_RESIZABLE);
  if (window_ != nullptr) {
    renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED);
    if (renderer_ == nullptr) {
      renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
    }
  }
  // SDL은 논리 크기에 맞춰 렌더링과 마우스 이벤트 좌표를 함께 환산한다.
  if (renderer_ != nullptr &&
      SDL_RenderSetLogicalSize(renderer_, width, height) == 0) {
    texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGB565,
                                 SDL_TEXTUREACCESS_STREAMING, width, height);
  }
  if (texture_ == nullptr) {
    std::fprintf(stderr, "SDL display: %s\n", SDL_GetError());
    shutdown();
    return false;
  }

  if (!lv_is_initialized()) {
    lv_init();
  }
  lv_disp_draw_buf_init(&draw_buffer_, pixels_.data(), nullptr, pixels_.size());
  lv_disp_drv_init(&display_driver_);
  display_driver_.hor_res = width;
  display_driver_.ver_res = height;
  display_driver_.draw_buf = &draw_buffer_;
  display_driver_.flush_cb = flush;
  display_driver_.user_data = this;
  display_ = lv_disp_drv_register(&display_driver_);
  if (display_ == nullptr) {
    shutdown();
    return false;
  }

  lv_indev_drv_init(&pointer_driver_);
  pointer_driver_.type = LV_INDEV_TYPE_POINTER;
  pointer_driver_.disp = display_;
  pointer_driver_.read_cb = read_pointer;
  pointer_driver_.user_data = this;
  pointer_ = lv_indev_drv_register(&pointer_driver_);
  if (pointer_ == nullptr) {
    shutdown();
    return false;
  }
  last_tick_ms_ = SDL_GetTicks();
  return true;
}

SdlLvglPort::~SdlLvglPort() { shutdown(); }

void SdlLvglPort::shutdown() {
  if (pointer_ != nullptr) {
    lv_indev_delete(pointer_);
    pointer_ = nullptr;
  }
  if (display_ != nullptr) {
    lv_disp_remove(display_);
    display_ = nullptr;
  }
  if (sdl_initialized_) {
    set_text_input({});
    SDL_DestroyTexture(texture_);
    SDL_DestroyRenderer(renderer_);
    SDL_DestroyWindow(window_);
    SDL_Quit();
    texture_ = nullptr;
    renderer_ = nullptr;
    window_ = nullptr;
    sdl_initialized_ = false;
  }
  button_edges_.clear();
  current_pointer_ = {};
}

void SdlLvglPort::set_text_input(TextInput input) {
  text_input_ = input;
  if (input.text) {
    SDL_StartTextInput();
  } else {
    SDL_StopTextInput();
  }
}

void SdlLvglPort::set_pointer_position(int x, int y) {
  current_pointer_.x = static_cast<lv_coord_t>(std::clamp(x, 0, display_driver_.hor_res - 1));
  current_pointer_.y = static_cast<lv_coord_t>(std::clamp(y, 0, display_driver_.ver_res - 1));
}

bool SdlLvglPort::process_events() {
  if (exit_requested_) return false;
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_QUIT ||
        (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) {
      return false;
    }
    if (event.type == SDL_KEYUP && event.key.keysym.scancode == wake_key_) {
      wake_key_ = SDL_SCANCODE_UNKNOWN;
      continue;
    }
    if (event.type == SDL_KEYDOWN || event.type == SDL_TEXTINPUT) {
      lv_disp_trig_activity(display_);
      if (event.type == SDL_KEYDOWN && backlight_override_ >= 0) wake_key_ = event.key.keysym.scancode;
      if (backlight_override_ >= 0 || wake_key_ != SDL_SCANCODE_UNKNOWN) continue;
    }
    // 붙여넣기는 SDL_TEXTINPUT의 이벤트 크기 제한을 피하도록 UTF-8 전체를 한 번에 전달한다.
    if (event.type == SDL_KEYDOWN && text_input_.text &&
        event.key.keysym.sym == SDLK_v && (event.key.keysym.mod & KMOD_CTRL) &&
        !(event.key.keysym.mod & KMOD_ALT)) {
      if (!event.key.repeat) {
        // https://wiki.libsdl.org/SDL2/SDL_GetClipboardText
        const std::unique_ptr<char, decltype(&SDL_free)> clipboard(SDL_GetClipboardText(), &SDL_free);
        if (clipboard && clipboard.get()[0] != '\0') {
          text_input_.text(text_input_.context, clipboard.get());
        }
      }
      continue;
    }
    // IME의 조합 중 문자열은 SDL이 관리하고 확정된 문자열만 공통 편집기에 전달한다.
    // https://wiki.libsdl.org/SDL2/SDL_TextInputEvent
    if (event.type == SDL_TEXTINPUT && text_input_.text) {
      text_input_.text(text_input_.context, event.text.text);
    } else if (event.type == SDL_KEYDOWN && text_input_.key) {
      using profiles::AppKey;
      switch (event.key.keysym.sym) {
        case SDLK_LEFT: text_input_.key(text_input_.context, AppKey::cursor_left); break;
        case SDLK_RIGHT: text_input_.key(text_input_.context, AppKey::cursor_right); break;
        case SDLK_BACKSPACE: text_input_.key(text_input_.context, AppKey::backspace); break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: text_input_.key(text_input_.context, AppKey::enter); break;
        default: break;
      }
    } else if (event.type == SDL_MOUSEMOTION) {
      set_pointer_position(event.motion.x, event.motion.y);
    } else if ((event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP) &&
               event.button.button == SDL_BUTTON_LEFT) {
      set_pointer_position(event.button.x, event.button.y);
      const bool pressed = event.type == SDL_MOUSEBUTTONDOWN;
      if (drop_pointer_until_release_) {
        if (!pressed) drop_pointer_until_release_ = false;
        continue;
      }
      if (current_pointer_.pressed != pressed) {
        current_pointer_.pressed = pressed;
        // 한 번의 SDL poll에 들어온 누름과 뗌을 LVGL이 순서대로 읽게 한다.
        button_edges_.push_back(current_pointer_);
      }
    } else if (event.type == SDL_WINDOWEVENT) {
      if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        button_edges_.clear();
        current_pointer_.pressed = false;
        drop_pointer_until_release_ = false;
        wake_key_ = SDL_SCANCODE_UNKNOWN;
        lv_indev_reset(pointer_, nullptr);
      } else if (event.window.event == SDL_WINDOWEVENT_EXPOSED ||
                 event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
        render();
      }
    }
  }
  return true;
}

void SdlLvglPort::tick() {
  const std::uint32_t now = SDL_GetTicks();
  lv_tick_inc(now - last_tick_ms_);
  last_tick_ms_ = now;
  lv_timer_handler();
}

bool SdlLvglPort::set_backlight_level(std::uint8_t level) {
  if (!texture_ || level < 1 || level > 10) {
    return false;
  }
  const auto previous = brightness_;
  brightness_ = level;
  if (!set_backlight_override(backlight_override_)) {
    brightness_ = previous;
    return false;
  }
  return true;
}

bool SdlLvglPort::set_backlight_override(int level) {
  if (!texture_ || level < -1 || level > 10) return false;
  const auto intensity = static_cast<Uint8>(255 * (level < 0 ? brightness_ : level) / 10);
  if (SDL_SetTextureColorMod(texture_, intensity, intensity, intensity) != 0) {
    return false;
  }
  backlight_override_ = level;
  render();
  return true;
}

bool SdlLvglPort::wait_for_wake() {
  SDL_Event event{};
  while (SDL_WaitEvent(&event)) {
    if (event.type == SDL_QUIT || (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) {
      exit_requested_ = true;
      return false;
    }
    if (event.type == SDL_KEYDOWN ||
        (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT)) {
      if (event.type == SDL_KEYDOWN) wake_key_ = event.key.keysym.scancode;
      else drop_pointer_until_release_ = true;
      lv_disp_trig_activity(display_);
      return true;
    }
  }
  exit_requested_ = true;
  return false;
}

void SdlLvglPort::render() {
  SDL_RenderClear(renderer_);
  SDL_RenderCopy(renderer_, texture_, nullptr, nullptr);
  SDL_RenderPresent(renderer_);
}

bool SdlLvglPort::save_screenshot(const char *path) {
  int width = 0;
  int height = 0;
  if (SDL_GetRendererOutputSize(renderer_, &width, &height) != 0) {
    return false;
  }
  std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> capture(
      SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888),
      &SDL_FreeSurface);
  if (!capture || SDL_RenderClear(renderer_) != 0 ||
      SDL_RenderCopy(renderer_, texture_, nullptr, nullptr) != 0) {
    return false;
  }
  // RenderPresent 다음 백 버퍼 내용은 보장되지 않으므로 표시 전에 픽셀을 읽는다.
  return SDL_RenderReadPixels(renderer_, nullptr, capture->format->format,
                              capture->pixels, capture->pitch) == 0 &&
         SDL_SaveBMP(capture.get(), path) == 0;
}

void SdlLvglPort::flush(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *pixels) {
  auto &port = *static_cast<SdlLvglPort *>(driver->user_data);
  const SDL_Rect update{area->x1, area->y1, lv_area_get_width(area), lv_area_get_height(area)};
  SDL_UpdateTexture(port.texture_, &update, pixels, update.w * sizeof(lv_color_t));
  if (lv_disp_flush_is_last(driver)) {
    port.render();
  }
  lv_disp_flush_ready(driver);
}

void SdlLvglPort::read_pointer(lv_indev_drv_t *driver, lv_indev_data_t *data) {
  auto &port = *static_cast<SdlLvglPort *>(driver->user_data);
  PointerState sample = port.current_pointer_;
  if (!port.button_edges_.empty()) {
    sample = port.button_edges_.front();
    port.button_edges_.pop_front();
  }
  data->point = {sample.x, sample.y};
  data->state = sample.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  data->continue_reading = !port.button_edges_.empty();
}

}  // namespace hmi::platform::windows
