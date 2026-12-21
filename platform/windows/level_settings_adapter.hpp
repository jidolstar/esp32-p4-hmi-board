#pragma once

#include <SDL.h>
#include "hmi/audio/clip_playback_port.hpp"
#include "hmi/settings/level_settings_port.hpp"

namespace hmi::platform::windows {

class SdlLvglPort;
class RegistrySettings;

/** 저장된 밝기·음량을 SDL에 적용한다. 선택 저장소는 adapter보다 오래 살아야 한다. */
class LevelSettingsAdapter {
 public:
  explicit LevelSettingsAdapter(SdlLvglPort &display, RegistrySettings *store = nullptr)
      : display_(display), store_(store) {}
  ~LevelSettingsAdapter();
  LevelSettingsAdapter(const LevelSettingsAdapter &) = delete;
  LevelSettingsAdapter &operator=(const LevelSettingsAdapter &) = delete;
  hmi::settings::LevelSettingsPort port() noexcept;
  hmi::audio::ClipPlaybackPort clip_playback_port() noexcept;

 private:
  bool play_clip(hmi::audio::PreviewClip clip);
  bool play_stream(hmi::audio::PcmStream stream);
  bool open_audio();
  void queue_stream_frames();
  bool pause_clip();
  bool resume_clip();
  void stop_preview();
  hmi::audio::ClipPlaybackSnapshot clip_snapshot();

  SdlLvglPort &display_;
  RegistrySettings *store_;
  hmi::audio::PreviewClip preview_{};
  SDL_AudioDeviceID device_ = 0;
  hmi::audio::ClipState clip_state_ = hmi::audio::ClipState::idle;
  std::size_t clip_frames_ = 0;
  std::size_t submitted_ = 0;
  hmi::audio::PcmStream stream_{};
  std::uint8_t brightness_ = 10;
  std::uint8_t volume_ = 10;
  bool audio_initialized_ = false;
};

}  // namespace hmi::platform::windows
