#include "level_settings_adapter.hpp"

#include <Preferences.h>

#include "board.hpp"

namespace hmi::platform::embedded {
namespace {

// 7인치판과 동일한 키를 사용한다. 네임스페이스는 선택 프로필이 제공한다.
constexpr char kBrightness[] = "disp_level";
constexpr char kVolume[] = "sound_level";

}  // namespace

bool LevelSettingsAdapter::load(std::uint8_t &brightness, std::uint8_t &volume,
                                bool &has_brightness, bool &has_volume) const {
  Preferences preferences;
  if (!preferences.begin(namespace_, false)) {
    return false;
  }
  has_brightness = preferences.isKey(kBrightness);
  has_volume = preferences.isKey(kVolume);
  brightness = preferences.getUChar(kBrightness, brightness);
  volume = preferences.getUChar(kVolume, volume);
  return true;
}

bool LevelSettingsAdapter::save(const char *key, std::uint8_t value) const {
  Preferences preferences;
  return preferences.begin(namespace_, false) && preferences.putUChar(key, value) == sizeof(value);
}

hmi::settings::LevelSettingsPort LevelSettingsAdapter::port() noexcept {
  return {
      this,
      [](void *context, std::uint8_t &brightness, std::uint8_t &volume,
         bool &has_brightness, bool &has_volume) {
        return static_cast<LevelSettingsAdapter *>(context)->load(brightness, volume, has_brightness, has_volume);
      },
      [](void *context, std::uint8_t value) {
        return static_cast<LevelSettingsAdapter *>(context)->save(kBrightness, value);
      },
      [](void *context, std::uint8_t value) {
        return static_cast<LevelSettingsAdapter *>(context)->save(kVolume, value);
      },
      [](void *context, std::uint8_t value) {
        return static_cast<LevelSettingsAdapter *>(context)->board_.set_backlight_level(value);
      },
      [](void *context, std::uint8_t value) {
        return static_cast<LevelSettingsAdapter *>(context)->board_.set_output_volume(value);
      },
      [](void *context) {
        auto &self = *static_cast<LevelSettingsAdapter *>(context);
        return self.board_.play_audio_preview(self.preview_);
      },
      [](void *context) { return static_cast<LevelSettingsAdapter *>(context)->board_.stop_audio_preview(); },
      [](void *context, hmi::audio::PreviewClip clip) {
        static_cast<LevelSettingsAdapter *>(context)->preview_ = clip;
      },
  };
}

hmi::audio::ClipPlaybackPort LevelSettingsAdapter::clip_playback_port() noexcept {
  using boards::jc8012p4a1::Board;
  return {
      &board_,
      [](void *board, hmi::audio::PreviewClip clip) {
        return static_cast<Board *>(board)->play_audio_preview(clip);
      },
      [](void *board) { return static_cast<Board *>(board)->pause_audio_clip(); },
      [](void *board) { return static_cast<Board *>(board)->resume_audio_clip(); },
      [](void *board) { return static_cast<Board *>(board)->stop_audio_preview(); },
      [](void *board) { return static_cast<Board *>(board)->audio_clip_snapshot(); },
      [](void *board, hmi::audio::PcmStream stream) {
        return static_cast<Board *>(board)->play_audio_stream(stream);
      },
  };
}

}  // namespace hmi::platform::embedded
