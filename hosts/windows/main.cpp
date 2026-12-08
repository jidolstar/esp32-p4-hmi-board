#include <cstring>

#include "sdl_lvgl_port.hpp"
#include "selected_profile.hpp"

int main(int argc, char **argv) {
  const bool capture = argc == 3 && std::strcmp(argv[1], "--screenshot") == 0;
  const bool smoke = capture || (argc == 2 && std::strcmp(argv[1], "--smoke") == 0);
  hmi::platform::windows::SdlLvglPort port;
  if (!port.begin("ESP32-P4 10.1-inch HMI", !smoke)) {
    return 1;
  }
  hmi::profiles::generated::SelectedProfileApp app;
  if (!app.begin({hmi::profiles::generated::kSelectedHostId})) {
    return 2;
  }
  if (smoke) {
    lv_refr_now(nullptr);
    return capture && !port.save_screenshot(argv[2]) ? 3 : 0;
  }
  while (port.process_events()) {
    port.tick();
    SDL_Delay(5);
  }
  return 0;
}
