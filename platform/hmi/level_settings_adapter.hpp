#pragma once

#include "hmi/audio/clip_playback_port.hpp"
#include "hmi/settings/level_settings_port.hpp"

namespace hmi::boards::jc8012p4a1 { class Board; }

namespace hmi::platform::embedded {

/** 프로필 NVS에 저장하고 장치 출력은 Board에 위임한다. */
class LevelSettingsAdapter {
 public:
  LevelSettingsAdapter(boards::jc8012p4a1::Board &board, const char *nvs_namespace)
      : board_(board), namespace_(nvs_namespace) {}
  hmi::settings::LevelSettingsPort port() noexcept;
  hmi::audio::ClipPlaybackPort clip_playback_port() noexcept;

 private:
  bool load(std::uint8_t &brightness, std::uint8_t &volume,
            bool &has_brightness, bool &has_volume) const;
  bool save(const char *key, std::uint8_t value) const;

  boards::jc8012p4a1::Board &board_;
  const char *namespace_;
  hmi::audio::PreviewClip preview_{};
};

}  // namespace hmi::platform::embedded
