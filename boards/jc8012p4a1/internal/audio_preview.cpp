#include "audio_preview.hpp"

#include <Arduino.h>
#include <algorithm>
#include <array>
#include <driver/gpio.h>
#include <esp_check.h>

namespace hmi::boards::jc8012p4a1::internal {
namespace {

using hmi::audio::ClipState;

constexpr int kSampleRate = hmi::audio::PreviewClip::kSampleRate;
constexpr char kTag[] = "jc8012-audio";
// BSP 핀 표와 코덱 회로도에 맞춰 송신 및 앰프 핀만 사용한다.
// https://github.com/profi-max/JC8012P4A1_BSP_ESP32P4/blob/864d486942f45dc5c4858dcdb4acd5d36cdb49b1/README.md#L125-L140
constexpr auto kAmplifier = GPIO_NUM_20;
constexpr unsigned kDmaBlocks = 4;
constexpr unsigned kBlockFrames = 128;
constexpr unsigned kDrainFrames = kDmaBlocks * kBlockFrames;
constexpr unsigned kDrainMs = kDrainFrames * 1000 / kSampleRate + 5;
constexpr unsigned kLeadFrames = kSampleRate / 100;

}  // namespace

AudioPreview::~AudioPreview() { release(); }

esp_err_t AudioPreview::configure_codec() {
  // ESP-IDF ES8311 예제의 MCLK 사용, I²S 표준 입력과 16비트 설정을 적용한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/examples/peripherals/i2s/i2s_codec/i2s_es8311/main/i2s_es8311_example.c
  // 레지스터 값은 제조사 7인치 BSP esp_codec_dev의 es8311_open/start/config_sample에서
  // 16 kHz, MCLK 4.096 MHz, DAC 출력에 해당하는 항목만 사용한다.
  constexpr std::uint8_t registers[][2] = {
      {0x0d, 0xfa}, {0x44, 0x08}, {0x44, 0x08},  // 전원 대기, I²C 잡음 내성
      {0x00, 0x80}, {0x01, 0x3f}, {0x02, 0x00},  // 슬레이브, 외부 MCLK
      {0x03, 0x10}, {0x04, 0x20}, {0x05, 0x00}, {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xff},
      {0x09, 0x0c}, {0x0a, 0x4c},                // 16비트 Philips I²S, ADC 출력 비활성
      {0x0b, 0x00}, {0x0c, 0x00}, {0x10, 0x1f}, {0x11, 0x7f},
      {0x13, 0x10}, {0x0e, 0x02}, {0x12, 0x00}, {0x14, 0x1a}, {0x0d, 0x01},
      {0x31, 0x00}, {0x32, 0xbf}, {0x37, 0x08}, {0x45, 0x00},  // DAC 출력, 0 dB
  };
  for (const auto &pair : registers) {
    ESP_RETURN_ON_ERROR(i2c_master_transmit(codec_, pair, sizeof(pair), 20), kTag, "ES8311 register");
  }
  return ESP_OK;
}

esp_err_t AudioPreview::begin(i2c_master_bus_handle_t bus) {
  ESP_RETURN_ON_ERROR(gpio_set_level(kAmplifier, 0), kTag, "amplifier mute");
  ESP_RETURN_ON_ERROR(gpio_set_direction(kAmplifier, GPIO_MODE_OUTPUT), kTag, "amplifier GPIO");
  amplifier_configured_ = true;
  ESP_RETURN_ON_ERROR(i2c_master_probe(bus, 0x18, 20), kTag, "ES8311 address");
  i2c_device_config_t codec{};
  codec.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  codec.device_address = 0x18;
  codec.scl_speed_hz = 100000;
  ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &codec, &codec_), kTag, "ES8311 bus device");

  i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  channel.dma_desc_num = kDmaBlocks;
  channel.dma_frame_num = kBlockFrames;
  channel.auto_clear_after_cb = true;
  ESP_RETURN_ON_ERROR(i2s_new_channel(&channel, &tx_, nullptr), kTag, "I2S TX");
  i2s_std_config_t config{};
  config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(kSampleRate);
  config.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  config.gpio_cfg.mclk = GPIO_NUM_13;
  config.gpio_cfg.bclk = GPIO_NUM_12;
  config.gpio_cfg.ws = GPIO_NUM_10;
  config.gpio_cfg.dout = GPIO_NUM_9;
  config.gpio_cfg.din = I2S_GPIO_UNUSED;
  ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(tx_, &config), kTag, "I2S standard mode");
  ESP_RETURN_ON_ERROR(i2s_channel_enable(tx_), kTag, "I2S clock");
  tx_enabled_ = true;
  return configure_codec();
}

bool AudioPreview::set_volume(std::uint8_t level) {
  if (level > 10) {
    return false;
  }
  volume_ = level;
  return level != 0 || stop();
}

bool AudioPreview::play(i2c_master_bus_handle_t bus, hmi::audio::PreviewClip clip) {
  if (!prepare(bus, clip.valid())) {
    return false;
  }
  clip_ = clip;
  return true;
}

bool AudioPreview::play_stream(i2c_master_bus_handle_t bus, hmi::audio::PcmStream stream) {
  if (!prepare(bus, stream.valid())) {
    return false;
  }
  stream_ = stream;
  return true;
}

bool AudioPreview::prepare(i2c_master_bus_handle_t bus, bool valid) {
  if (!stop()) {
    return false;
  }
  if (!volume_ || !valid) {
    state_ = ClipState::error;
    return false;
  }
  if (!tx_) {
    const auto result = begin(bus);
    if (result != ESP_OK) {
      ESP_LOGW(kTag, "playback unavailable: %s", esp_err_to_name(result));
      release();
      state_ = ClipState::error;
      return false;
    }
  }
  // 이전 DMA 조각이 모두 지나갈 동안 앰프를 끈 채 새 재생을 보류한다.
  ready_at_ = millis() + kDrainMs;
  state_ = ClipState::starting;
  return true;
}

bool AudioPreview::pause() {
  if (state_ == ClipState::starting) {
    return mute(ClipState::paused);
  }
  if (state_ != ClipState::playing) {
    return false;
  }
  // 새 조각의 제출을 멈추고 이미 DMA에 넘긴 샘플까지 출력한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_driver_i2s/i2s_common.c
  // i2s_channel_write는 DMA에 복사한 바이트 수를 돌려준다. 전송 완료까지 최대 DMA 링 길이만큼 기다린다.
  ready_at_ = millis() + kDrainMs;
  state_ = ClipState::pausing;
  return true;
}

bool AudioPreview::resume() {
  if (state_ != ClipState::paused) {
    return false;
  }
  resume_frame_ = frame_;
  ready_at_ = millis() + kDrainMs;
  state_ = ClipState::starting;
  return true;
}

bool AudioPreview::mute(ClipState next) {
  const bool muted = !amplifier_configured_ || gpio_set_level(kAmplifier, 0) == ESP_OK;
  state_ = muted ? next : ClipState::error;
  return muted;
}

bool AudioPreview::stop() {
  clip_ = {};
  stream_ = {};
  frame_ = resume_frame_ = 0;
  return mute(ClipState::stopped);
}

hmi::audio::ClipPlaybackSnapshot AudioPreview::snapshot() const noexcept {
  std::size_t audible = frame_;
  if (state_ == ClipState::playing || state_ == ClipState::pausing) {
    audible = frame_ > kDrainFrames ? frame_ - kDrainFrames : 0;
    audible = std::max(audible, resume_frame_);
  }
  return {state_, audio_position(audible)};
}

std::size_t AudioPreview::audio_position(std::size_t frame) const noexcept {
  const auto total = stream_.valid() ? stream_.frames : clip_.frames;
  return frame > kLeadFrames ? std::min(frame - kLeadFrames, total) : 0;
}

void AudioPreview::tick() {
  const bool ready = static_cast<std::int32_t>(millis() - ready_at_) >= 0;
  const bool streaming = stream_.valid();
  const auto frames = streaming ? stream_.frames : clip_.frames;
  if (state_ == ClipState::pausing && ready) {
    mute(frame_ >= kLeadFrames + frames ? ClipState::completed : ClipState::paused);
  }
  if (state_ == ClipState::starting && ready) {
    state_ = gpio_set_level(kAmplifier, 1) == ESP_OK ? ClipState::playing : ClipState::error;
  }
  if (state_ != ClipState::playing) {
    return;
  }
  // UI 태스크에서는 DMA를 기다리지 않는다. 부분 전송이면 다음 tick에서 이어 쓴다.
  std::array<std::int16_t, kBlockFrames * 2> stereo{};
  std::array<std::int16_t, kBlockFrames> mono{};
  for (unsigned block = 0; block < kDmaBlocks; ++block) {
    std::size_t count = kBlockFrames;
    const auto position = audio_position(frame_);
    const auto lead = frame_ < kLeadFrames ? std::min<std::size_t>(count, kLeadFrames - frame_) : 0;
    std::size_t buffered = 0;
    if (streaming && position < frames) {
      buffered = stream_.peek(stream_.context, mono.data(), count - lead);
      count = lead + buffered;
      if (!count) {
        return;
      }
    }
    for (std::size_t index = 0; index < count; ++index) {
      std::int16_t sample = 0;
      if (streaming) {
        if (index >= lead && index - lead < buffered) {
          sample = hmi::audio::PreviewClip::scale(mono[index - lead], volume_);
        }
      } else if (frame_ + index >= kLeadFrames) {
        sample = clip_.sample(frame_ + index - kLeadFrames, volume_);
      }
      stereo[2 * index] = stereo[2 * index + 1] = sample;
    }
    std::size_t bytes = 0;
    const auto result = i2s_channel_write(tx_, stereo.data(), count * 2 * sizeof(stereo[0]), &bytes, 0);
    frame_ += bytes / (2 * sizeof(stereo[0]));
    if (streaming) {
      stream_.consume(stream_.context, audio_position(frame_) - position);
    }
    if (result != ESP_OK && result != ESP_ERR_TIMEOUT) {
      mute(ClipState::error);
      return;
    }
    if (frame_ >= kLeadFrames + frames + kDrainFrames) {
      mute(ClipState::completed);
      return;
    }
    if (result == ESP_ERR_TIMEOUT) {
      return;
    }
  }
}

void AudioPreview::release() {
  stop();
  if (tx_enabled_) {
    i2s_channel_disable(tx_);
    tx_enabled_ = false;
  }
  if (tx_) {
    i2s_del_channel(tx_);
    tx_ = nullptr;
  }
  if (codec_) {
    i2c_master_bus_rm_device(codec_);
    codec_ = nullptr;
  }
}

}  // namespace hmi::boards::jc8012p4a1::internal
