#pragma once

#include <cstddef>
#include <cstdint>

namespace hmi::storage {

struct WavInfo {
  std::uint64_t data_offset = 0U;
  std::uint32_t data_bytes = 0U;
  std::uint16_t channels = 0U;
  std::uint16_t bits_per_sample = 0U;
  std::uint32_t sample_rate = 0U;
};

enum class WavResult : std::uint8_t { ok, invalid, unsupported, truncated };
using WavReadAt = bool (*)(void*, std::uint64_t, std::uint8_t*, std::size_t);

/** WAV 전체를 적재하지 않고 PCM mono/stereo header와 chunk 범위만 검사한다. */
WavResult parse_wav(WavReadAt read, void* context, std::uint64_t file_size,
                    WavInfo& out);
bool wav_sample_rate_supported(std::uint32_t rate) noexcept;
std::size_t wav_frame_bytes(const WavInfo& info) noexcept;
// WAV의 mono/stereo PCM 프레임 하나를 모노 signed 16-bit로 변환한다.
std::int16_t wav_mono_sample(const std::uint8_t *frame, const WavInfo &info) noexcept;

}  // namespace hmi::storage
