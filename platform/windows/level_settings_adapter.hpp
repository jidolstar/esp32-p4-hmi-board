#pragma once

#include <SDL.h>
#include "hmi/settings/level_settings_port.hpp"

namespace hmi::platform::windows {

class SdlLvglPort;

/** 시뮬레이터 세션 동안 값을 저장하고 SDL 표시 밝기와 미리 듣기를 적용한다. */
class LevelSettingsAdapter {
 public:
  explicit LevelSettingsAdapter(SdlLvglPort &display) : display_(display) {}
  ~LevelSettingsAdapter();
  LevelSettingsAdapter(const LevelSettingsAdapter &) = delete;
  LevelSettingsAdapter &operator=(const LevelSettingsAdapter &) = delete;
  hmi::settings::LevelSettingsPort port() noexcept;

 private:
  bool play_preview();
  void stop_preview();

  SdlLvglPort &display_;
  hmi::audio::PreviewClip preview_{};
  SDL_AudioDeviceID device_ = 0;
  std::uint8_t brightness_ = 10;
  std::uint8_t volume_ = 10;
  bool audio_initialized_ = false;
};

}  // namespace hmi::platform::windows
