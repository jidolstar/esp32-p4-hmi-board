#include "level_settings_adapter.hpp"

#include <algorithm>
#include <array>

#include "sdl_lvgl_port.hpp"
#include "settings/registry_settings.hpp"

namespace hmi::platform::windows {

using hmi::audio::ClipState;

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
        auto &self = *static_cast<LevelSettingsAdapter *>(context);
        if (self.store_) {
          std::uint8_t saved = 0;
          if (self.store_->load_binary("brightness", &saved, sizeof(saved)) && saved >= 1 && saved <= 10)
            self.brightness_ = saved;
          if (self.store_->load_binary("volume", &saved, sizeof(saved)) && saved <= 10)
            self.volume_ = saved;
        }
        brightness = self.brightness_;
        volume = self.volume_;
        has_brightness = has_volume = true;
        return true;
      },
      [](void *context, std::uint8_t value) {
        auto &self = *static_cast<LevelSettingsAdapter *>(context);
        if (self.store_ && !self.store_->save_binary("brightness", &value, sizeof(value))) return false;
        self.brightness_ = value;
        return true;
      },
      [](void *context, std::uint8_t value) {
        auto &self = *static_cast<LevelSettingsAdapter *>(context);
        if (self.store_ && !self.store_->save_binary("volume", &value, sizeof(value))) return false;
        self.volume_ = value;
        return true;
      },
      [](void *context, std::uint8_t value) {
        return static_cast<LevelSettingsAdapter *>(context)->display_.set_backlight_level(value);
      },
      [](void *, std::uint8_t) { return true; },
      [](void *context) { auto &self = *static_cast<LevelSettingsAdapter *>(context);
        return self.play_clip(self.preview_); },
      [](void *context) {
        static_cast<LevelSettingsAdapter *>(context)->stop_preview();
        return true;
      },
      [](void *context, hmi::audio::PreviewClip clip) {
        static_cast<LevelSettingsAdapter *>(context)->preview_ = clip;
      },
  };
}

hmi::audio::ClipPlaybackPort LevelSettingsAdapter::clip_playback_port() noexcept {
  return {
      this,
      [](void *context, hmi::audio::PreviewClip clip) {
        return static_cast<LevelSettingsAdapter *>(context)->play_clip(clip);
      },
      [](void *context) { return static_cast<LevelSettingsAdapter *>(context)->pause_clip(); },
      [](void *context) { return static_cast<LevelSettingsAdapter *>(context)->resume_clip(); },
      [](void *context) {
        static_cast<LevelSettingsAdapter *>(context)->stop_preview();
        return true;
      },
      [](void *context) { return static_cast<LevelSettingsAdapter *>(context)->clip_snapshot(); },
      [](void *context, hmi::audio::PcmStream stream) {
        return static_cast<LevelSettingsAdapter *>(context)->play_stream(stream);
      },
  };
}

bool LevelSettingsAdapter::open_audio() {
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
  return true;
}

bool LevelSettingsAdapter::play_clip(hmi::audio::PreviewClip clip) {
  if (!clip.valid() || !volume_) return false;
  stop_preview();
  clip_state_ = ClipState::error;
  if (!open_audio()) {
    return false;
  }
  // SDL이 큐에 복사하므로 WAV 전체 길이의 작업 버퍼를 만들 필요가 없다.
  std::array<std::int16_t, 256> samples{};
  for (std::size_t offset = 0; offset < clip.frames; offset += samples.size()) {
    const std::size_t count = std::min(samples.size(), clip.frames - offset);
    for (std::size_t index = 0; index < count; ++index) {
      samples[index] = clip.sample(offset + index, volume_);
    }
    if (SDL_QueueAudio(device_, samples.data(), count * sizeof(samples[0])) != 0) {
      stop_preview();
      clip_state_ = ClipState::error;
      return false;
    }
  }
  clip_frames_ = submitted_ = clip.frames;
  clip_state_ = ClipState::playing;
  SDL_PauseAudioDevice(device_, 0);
  return true;
}

bool LevelSettingsAdapter::play_stream(hmi::audio::PcmStream stream) {
  if (!stream.valid() || !volume_) return false;
  stop_preview();
  clip_state_ = ClipState::error;
  if (!open_audio()) {
    return false;
  }
  stream_ = stream;
  clip_frames_ = stream.frames;
  clip_state_ = ClipState::playing;
  queue_stream_frames();
  if (clip_state_ == ClipState::error) {
    return false;
  }
  SDL_PauseAudioDevice(device_, 0);
  return true;
}

void LevelSettingsAdapter::queue_stream_frames() {
  // 시뮬레이터 타이머가 PCM을 보충한다. SDL 큐의 지연은 최대 256 ms로 제한한다.
  constexpr std::size_t kQueueFrames = 4096;
  std::array<std::int16_t, 512> samples;
  const auto queued = SDL_GetQueuedAudioSize(device_) / sizeof(samples[0]);
  auto room = kQueueFrames - std::min<std::size_t>(kQueueFrames, queued);
  while (room && submitted_ < clip_frames_) {
    const auto limit = std::min({room, samples.size(), clip_frames_ - submitted_});
    const auto count = stream_.peek(stream_.context, samples.data(), limit);
    if (!count) {
      return;
    }
    for (std::size_t i = 0; i < count; ++i) {
      samples[i] = hmi::audio::PreviewClip::scale(samples[i], volume_);
    }
    if (SDL_QueueAudio(device_, samples.data(), count * sizeof(samples[0])) != 0) {
      stop_preview();
      clip_state_ = ClipState::error;
      return;
    }
    stream_.consume(stream_.context, count);
    submitted_ += count;
    room -= count;
  }
}

hmi::audio::ClipPlaybackSnapshot LevelSettingsAdapter::clip_snapshot() {
  if (stream_.valid() && clip_state_ == ClipState::playing) {
    queue_stream_frames();
  }
  const std::size_t queued = device_ ? SDL_GetQueuedAudioSize(device_) / sizeof(std::int16_t) : 0;
  if (clip_state_ == ClipState::playing && submitted_ == clip_frames_ && queued == 0) {
    clip_state_ = ClipState::completed;
  }
  return {clip_state_, submitted_ - std::min(submitted_, queued)};
}

bool LevelSettingsAdapter::pause_clip() {
  if (clip_snapshot().state != ClipState::playing) {
    return false;
  }
  SDL_PauseAudioDevice(device_, 1);
  clip_state_ = SDL_GetQueuedAudioSize(device_) || submitted_ < clip_frames_
      ? ClipState::paused : ClipState::completed;
  return true;
}

bool LevelSettingsAdapter::resume_clip() {
  if (clip_state_ != ClipState::paused) {
    return false;
  }
  clip_state_ = ClipState::playing;
  SDL_PauseAudioDevice(device_, 0);
  return true;
}

void LevelSettingsAdapter::stop_preview() {
  clip_state_ = ClipState::stopped;
  clip_frames_ = submitted_ = 0;
  stream_ = {};
  if (device_) {
    SDL_PauseAudioDevice(device_, 1);
    SDL_ClearQueuedAudio(device_);
  }
}

}  // namespace hmi::platform::windows
