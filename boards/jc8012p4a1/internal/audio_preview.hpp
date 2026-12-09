#pragma once

#include <cstddef>
#include <cstdint>
#include <driver/i2c_master.h>
#include <driver/i2s_std.h>

#include "hmi/audio/preview_clip.hpp"

namespace hmi::boards::jc8012p4a1::internal {

/** ES8311과 I²S 송신 채널을 소유한다. 미리 듣기 외에는 앰프를 끈다. */
class AudioPreview {
 public:
  AudioPreview() = default;
  AudioPreview(const AudioPreview &) = delete;
  AudioPreview &operator=(const AudioPreview &) = delete;
  ~AudioPreview();

  bool set_volume(std::uint8_t level);
  bool play(i2c_master_bus_handle_t bus, hmi::audio::PreviewClip clip);
  bool stop();
  void tick();

 private:
  esp_err_t begin(i2c_master_bus_handle_t bus);
  esp_err_t configure_codec();
  void release();

  i2c_master_dev_handle_t codec_ = nullptr;
  i2s_chan_handle_t tx_ = nullptr;
  bool tx_enabled_ = false;
  bool amplifier_configured_ = false;
  bool pending_ = false;
  bool playing_ = false;
  std::uint32_t ready_at_ = 0;
  std::size_t frame_ = 0;
  hmi::audio::PreviewClip clip_{};
  std::uint8_t volume_ = 10;
};

}  // namespace hmi::boards::jc8012p4a1::internal
