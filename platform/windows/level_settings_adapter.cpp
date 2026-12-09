#include "level_settings_adapter.hpp"

#include <algorithm>
#include <array>

#include "sdl_lvgl_port.hpp"

namespace hmi::platform::windows {

LevelSettingsAdapter::~LevelSettingsAdapter() {
  if (device_) {
    SDL_CloseAudioDevice(device_);
  }
  if (audio_initialized_) {
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
}

hmi::settings::LevelSettingsPort LevelSettingsAdapter::port() noexcept {
  return {
      this,
      [](void *context, std::uint8_t &brightness, std::uint8_t &volume,
         bool &has_brightness, bool &has_volume) {
        const auto &self = *static_cast<LevelSettingsAdapter *>(context);
        brightness = self.brightness_;
        volume = self.volume_;
        has_brightness = has_volume = true;
        return true;
      },
      [](void *context, std::uint8_t value) {
        static_cast<LevelSettingsAdapter *>(context)->brightness_ = value;
        return true;
      },
      [](void *context, std::uint8_t value) {
        static_cast<LevelSettingsAdapter *>(context)->volume_ = value;
        return true;
      },
      [](void *context, std::uint8_t value) {
        return static_cast<LevelSettingsAdapter *>(context)->display_.set_backlight_level(value);
      },
      [](void *, std::uint8_t) { return true; },
      [](void *context) { return static_cast<LevelSettingsAdapter *>(context)->play_preview(); },
      [](void *context) {
        static_cast<LevelSettingsAdapter *>(context)->stop_preview();
        return true;
      },
      [](void *context, hmi::audio::PreviewClip clip) {
        static_cast<LevelSettingsAdapter *>(context)->preview_ = clip;
      },
  };
}

bool LevelSettingsAdapter::play_preview() {
  if (!preview_.valid()) {
    return false;
  }
  if (!audio_initialized_) {
    audio_initialized_ = SDL_InitSubSystem(SDL_INIT_AUDIO) == 0;
    if (!audio_initialized_) {
      return false;
    }
  }
  if (!device_) {
    SDL_AudioSpec format{};
    format.freq = hmi::audio::PreviewClip::kSampleRate;
    format.format = AUDIO_S16SYS;
    format.channels = 1;
    format.samples = 256;
    device_ = SDL_OpenAudioDevice(nullptr, 0, &format, nullptr, 0);
    if (!device_) {
      return false;
    }
  }
  stop_preview();
  // SDL이 큐에 복사하므로 WAV 전체 길이의 작업 버퍼를 만들 필요가 없다.
  std::array<std::int16_t, 256> samples{};
  for (std::size_t offset = 0; offset < preview_.frames; offset += samples.size()) {
    const std::size_t count = std::min(samples.size(), preview_.frames - offset);
    for (std::size_t index = 0; index < count; ++index) {
      samples[index] = preview_.sample(offset + index, volume_);
    }
    if (SDL_QueueAudio(device_, samples.data(), count * sizeof(samples[0])) != 0) {
      stop_preview();
      return false;
    }
  }
  SDL_PauseAudioDevice(device_, 0);
  return true;
}

void LevelSettingsAdapter::stop_preview() {
  if (device_) {
    SDL_PauseAudioDevice(device_, 1);
    SDL_ClearQueuedAudio(device_);
  }
}

}  // namespace hmi::platform::windows
