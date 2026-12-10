#pragma once

#include <cstddef>
#include <cstdint>
#include <driver/i2c_master.h>
#include <driver/i2s_std.h>

#include "hmi/audio/clip_playback_port.hpp"

namespace hmi::boards::jc8012p4a1::internal {

/** ES8311과 I²S 송신 채널을 소유한다. 재생 및 DMA 배출 구간에만 앰프를 켠다. */
class AudioPreview {
 public:
  AudioPreview() = default;
  AudioPreview(const AudioPreview &) = delete;
  AudioPreview &operator=(const AudioPreview &) = delete;
  ~AudioPreview();

  bool set_volume(std::uint8_t level);
  bool play(i2c_master_bus_handle_t bus, hmi::audio::PreviewClip clip);
  bool play_stream(i2c_master_bus_handle_t bus, hmi::audio::PcmStream stream);
  bool pause();
  bool resume();
  bool stop();
  [[nodiscard]] hmi::audio::ClipPlaybackSnapshot snapshot() const noexcept;
  void tick();

 private:
  esp_err_t begin(i2c_master_bus_handle_t bus);
  esp_err_t configure_codec();
  void release();
  bool mute(hmi::audio::ClipState next);
  bool prepare(i2c_master_bus_handle_t bus, bool valid);
  std::size_t audio_position(std::size_t frame) const noexcept;

  i2c_master_dev_handle_t codec_ = nullptr;
  i2s_chan_handle_t tx_ = nullptr;
  bool tx_enabled_ = false;
  bool amplifier_configured_ = false;
  hmi::audio::ClipState state_ = hmi::audio::ClipState::idle;
  std::uint32_t ready_at_ = 0;
  std::size_t frame_ = 0;
  std::size_t resume_frame_ = 0;
  hmi::audio::PreviewClip clip_{};
  hmi::audio::PcmStream stream_{};
  std::uint8_t volume_ = 10;
};

}  // namespace hmi::boards::jc8012p4a1::internal
