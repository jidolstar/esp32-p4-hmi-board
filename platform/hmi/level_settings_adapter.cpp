#include "level_settings_adapter.hpp"

#include <Preferences.h>

#include "board.hpp"

namespace hmi::platform::embedded {
namespace {

// 7인치판과 동일한 키를 사용한다. 네임스페이스는 선택 프로필이 제공한다.
constexpr char kBrightness[] = "disp_level";
constexpr char kVolume[] = "sound_level";

bool set_volume(board_target::Board& board, std::uint8_t level) {
#if HMI_BOARD_JC1060P470C
  return level <= 10 && board.audio().set_volume(level * 10);
#else
  return board.set_output_volume(level);
#endif
}

bool play_preview(board_target::Board& board, hmi::audio::PreviewClip clip) {
#if HMI_BOARD_JC1060P470C
  return board.audio().play(clip);
#else
  return board.play_audio_preview(clip);
#endif
}

bool stop_playback(board_target::Board& board) {
#if HMI_BOARD_JC1060P470C
  return board.audio().stop();
#else
  return board.stop_audio_preview();
#endif
}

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
        return set_volume(static_cast<LevelSettingsAdapter *>(context)->board_, value);
      },
      [](void *context) {
        auto &self = *static_cast<LevelSettingsAdapter *>(context);
        return play_preview(self.board_, self.preview_);
      },
      [](void *context) { return stop_playback(static_cast<LevelSettingsAdapter *>(context)->board_); },
      [](void *context, hmi::audio::PreviewClip clip) {
        static_cast<LevelSettingsAdapter *>(context)->preview_ = clip;
      },
  };
}

hmi::audio::ClipPlaybackPort LevelSettingsAdapter::clip_playback_port() noexcept {
  using board_target::Board;
  return {
      &board_,
      [](void *board, hmi::audio::PreviewClip clip) {
        return play_preview(*static_cast<Board *>(board), clip);
      },
#if HMI_BOARD_JC1060P470C
      [](void *board) { return static_cast<Board *>(board)->audio().pause(); },
      [](void *board) { return static_cast<Board *>(board)->audio().resume(); },
      [](void *board) { return stop_playback(*static_cast<Board *>(board)); },
      [](void *board) {
        using board_target::AudioState;
        using hmi::audio::ClipState;
        const auto status = static_cast<Board *>(board)->audio().status();
        ClipState state = ClipState::idle;
        switch (status.state) {
          case AudioState::idle: break;
          case AudioState::starting:
          case AudioState::resuming: state = ClipState::starting; break;
          case AudioState::playing: state = ClipState::playing; break;
          case AudioState::pausing: state = ClipState::pausing; break;
          case AudioState::paused: state = ClipState::paused; break;
          case AudioState::completed: state = ClipState::completed; break;
          case AudioState::stopped: state = ClipState::stopped; break;
          case AudioState::error: state = ClipState::error; break;
        }
        return hmi::audio::ClipPlaybackSnapshot{state, std::size_t(status.position_ms) * 16U};
      },
      [](void *board, hmi::audio::PcmStream stream) {
        return static_cast<Board *>(board)->audio().play(stream);
      },
#else
      [](void *board) { return static_cast<Board *>(board)->pause_audio_clip(); },
      [](void *board) { return static_cast<Board *>(board)->resume_audio_clip(); },
      [](void *board) { return static_cast<Board *>(board)->stop_audio_preview(); },
      [](void *board) { return static_cast<Board *>(board)->audio_clip_snapshot(); },
      [](void *board, hmi::audio::PcmStream stream) {
        return static_cast<Board *>(board)->play_audio_stream(stream);
      },
#endif
  };
}

}  // namespace hmi::platform::embedded
