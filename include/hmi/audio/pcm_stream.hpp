#pragma once

#include "hmi/audio/preview_clip.hpp"

namespace hmi::audio {

/** 오디오가 읽는 16 kHz 모노 PCM 큐다. 소비자는 peek한 프레임 중 전송한 수만 consume한다. */
struct PcmStream {
  void *context = nullptr;
  std::size_t frames = 0;
  std::size_t (*peek)(void *, std::int16_t *, std::size_t) = nullptr;
  void (*consume)(void *, std::size_t) = nullptr;

  [[nodiscard]] bool valid() const noexcept { return context && frames && peek && consume; }
};

}  // namespace hmi::audio
