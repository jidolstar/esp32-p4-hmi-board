#pragma once

#include <cstddef>
#include <cstdint>

namespace hmi::audio {

/** 프로필의 정적 16 kHz 모노 PCM을 빌려 쓰는 뷰다. 호스트가 재생 중 원본을 유지한다. */
struct PreviewClip {
  static constexpr int kSampleRate = 16000;

  const std::int16_t *samples = nullptr;
  std::size_t frames = 0;

  [[nodiscard]] bool valid() const noexcept { return samples && frames; }
  [[nodiscard]] std::int16_t sample(std::size_t frame, std::uint8_t level) const noexcept {
    return frame < frames ? scale(samples[frame], level) : 0;
  }

  [[nodiscard]] static std::int16_t scale(std::int16_t sample, std::uint8_t level) noexcept {
    // 작은 음량을 세밀하게 조절할 수 있도록 낮은 단계의 PCM 진폭 간격을 좁힌다.
    static constexpr std::uint8_t kGainPercent[] = {0, 1, 3, 6, 10, 16, 25, 40, 55, 75, 100};
    const std::uint8_t gain = kGainPercent[level < 10 ? level : 10];
    return static_cast<std::int16_t>(static_cast<std::int32_t>(sample) * gain / 100);
  }
};

}  // namespace hmi::audio
