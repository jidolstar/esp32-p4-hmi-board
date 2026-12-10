#pragma once

#include "hmi/audio/pcm_stream.hpp"

namespace hmi::audio {

enum class ClipState : std::uint8_t {
  idle, starting, playing, pausing, paused, completed, stopped, error,
};

struct ClipPlaybackSnapshot {
  ClipState state = ClipState::idle;
  std::size_t position_frames = 0;
};

/** 호스트의 오디오 출력을 빌린다. play에 전달한 PCM은 stop 또는 재생 종료까지 유지한다. */
struct ClipPlaybackPort {
  void *context = nullptr;
  bool (*play)(void *, PreviewClip) = nullptr;
  bool (*pause)(void *) = nullptr;
  bool (*resume)(void *) = nullptr;
  bool (*stop)(void *) = nullptr;
  ClipPlaybackSnapshot (*snapshot)(void *) = nullptr;
  bool (*play_stream)(void *, PcmStream) = nullptr;

  [[nodiscard]] bool valid() const noexcept {
    return context && play && pause && resume && stop && snapshot;
  }
};

}  // namespace hmi::audio
