#pragma once

#include <cstring>

#include <SDL.h>

namespace hmi::samples::suite::test {

/** CTest의 기본 dummy 드라이버는 유지하고, 명시적으로 요청한 실행만 SDL 창을 연다. */
inline bool show_window() noexcept {
  const char *setting = SDL_getenv("HMI_TEST_VISIBLE");
  if (!setting || std::strcmp(setting, "1") != 0) return false;
  SDL_setenv("SDL_VIDEODRIVER", "windows", 1);
  return true;
}

}  // namespace hmi::samples::suite::test
