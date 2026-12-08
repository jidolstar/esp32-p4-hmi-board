#include <cstdio>
#include <cstring>

#include "app.hpp"
#include "sdl_lvgl_port.hpp"

namespace {

bool label_exists(lv_obj_t *root, const char *text) {
  if (lv_obj_check_type(root, &lv_label_class) &&
      std::strcmp(lv_label_get_text(root), text) == 0) {
    return true;
  }
  const auto children = lv_obj_get_child_cnt(root);
  for (std::uint32_t index = 0; index < children; ++index) {
    if (label_exists(lv_obj_get_child(root, index), text)) {
      return true;
    }
  }
  return false;
}

bool click(hmi::platform::windows::SdlLvglPort &port, int x, int y) {
  SDL_Event edge{};
  edge.type = SDL_MOUSEBUTTONDOWN;
  edge.button.button = SDL_BUTTON_LEFT;
  edge.button.x = x;
  edge.button.y = y;
  if (SDL_PushEvent(&edge) != 1) {
    return false;
  }
  edge.type = SDL_MOUSEBUTTONUP;
  if (SDL_PushEvent(&edge) != 1 || !port.process_events()) {
    return false;
  }
  SDL_Delay(40);
  port.tick();
  return true;
}

bool verify(hmi::platform::windows::SdlLvglPort &port) {
  hmi::samples::suite::SampleSuiteApp app;
  if (!app.begin({"windows"})) {
    return false;
  }
  lv_obj_t *screen = lv_scr_act();
  lv_obj_update_layout(screen);
  if (!label_exists(screen, "HMI Sample") || !label_exists(screen, "Count: 0") ||
      lv_disp_get_hor_res(nullptr) != 1280 || lv_disp_get_ver_res(nullptr) != 800) {
    return false;
  }

  auto *root = lv_obj_get_child(screen, 0);
  lv_obj_t *button = lv_obj_get_child(root, -1);
  if (button == nullptr || !lv_obj_check_type(button, &lv_btn_class)) {
    return false;
  }
  lv_area_t button_rect{};
  lv_obj_get_coords(button, &button_rect);
  const int x = (button_rect.x1 + button_rect.x2) / 2;
  const int y = (button_rect.y1 + button_rect.y2) / 2;
  return click(port, x, y) && label_exists(screen, "Count: 1") &&
         click(port, x, y) && label_exists(screen, "Count: 2") &&
         click(port, x, y) && label_exists(screen, "Count: 3") &&
         click(port, 10, 10) && label_exists(screen, "Count: 3");
}

}  // namespace

int main() {
  hmi::platform::windows::SdlLvglPort port;
  if (!port.begin("Basic interaction test", false) || !verify(port)) {
    std::fputs("Basic page rendering or pointer interaction failed.\n", stderr);
    return 1;
  }
  hmi::samples::suite::SampleSuiteApp restarted;
  return restarted.begin({"windows"}) && label_exists(lv_scr_act(), "Count: 0") ? 0 : 2;
}
