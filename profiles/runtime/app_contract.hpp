#pragma once

#include "hmi/settings/level_settings_port.hpp"

namespace hmi::profiles {

enum class AppKey { backspace, enter, cursor_left, cursor_right };

/** 호스트가 앱에 전달하는 플랫폼 비종속 시작 정보다. 이름은 앱보다 오래 유지한다. */
struct AppContext {
  const char *host_name = nullptr;
  hmi::settings::LevelSettingsPort level_settings{};
};

}  // namespace hmi::profiles
