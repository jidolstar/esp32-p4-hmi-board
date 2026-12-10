#include "board.hpp"

#include <Arduino.h>
#include <new>
#include <utility>

#include "internal/lvgl_port.hpp"
#include "internal/audio_preview.hpp"
#include "internal/mipi_dsi_display.hpp"
#include "internal/touch_controller.hpp"
#if HMI_PROFILE_HAS_TIME
#include "internal/rx8025t.hpp"
#endif

namespace hmi::boards::jc8012p4a1 {
namespace {

/** 터치, 코덱, RTC가 빌려 쓰는 버스다. 연결 장치들이 먼저 해제된다. */
struct ControlBus {
  i2c_master_bus_handle_t handle = nullptr;

  esp_err_t begin() {
    // 제조사 회로도에서 터치, ES8311, RX8025T는 GPIO7/8을 공유한다.
    i2c_master_bus_config_t config{};
    config.i2c_port = I2C_NUM_0;
    config.sda_io_num = GPIO_NUM_7;
    config.scl_io_num = GPIO_NUM_8;
    config.clk_source = I2C_CLK_SRC_DEFAULT;
    config.glitch_ignore_cnt = 7;
    config.flags.enable_internal_pullup = true;
    return i2c_new_master_bus(&config, &handle);
  }

  ~ControlBus() {
    if (handle) {
      i2c_del_master_bus(handle);
    }
  }
};

}  // namespace

struct Board::Runtime {
  ControlBus bus;
  internal::MipiDsiDisplay display;
  internal::TouchController touch;
  internal::LvglPort ui{display, touch};
  internal::AudioPreview audio;
#if HMI_PROFILE_HAS_TIME
  internal::Rx8025t rtc;
#endif
};

Board::Board() = default;
Board::~Board() = default;

bool Board::begin() {
  if (runtime_) {
    return true;
  }
  std::unique_ptr<Runtime> candidate(new (std::nothrow) Runtime);
  if (!candidate) {
    Serial.println("[board] runtime allocation failed");
    return false;
  }
  const esp_err_t lcd = candidate->display.begin();
  if (lcd != ESP_OK) {
    Serial.printf("[board] JD9365 failed: %s\n", esp_err_to_name(lcd));
    return false;
  }
  Serial.println("[board] JD9365 ready");

  const esp_err_t i2c = candidate->bus.begin();
  if (i2c != ESP_OK) {
    Serial.printf("[board] I2C failed: %s\n", esp_err_to_name(i2c));
    return false;
  }
  const esp_err_t touch = candidate->touch.begin(candidate->bus.handle);
  if (touch != ESP_OK) {
    Serial.printf("[board] GSL3680 failed: %s\n", esp_err_to_name(touch));
    return false;
  }
  Serial.println("[board] GSL3680 ready");
  if (!candidate->ui.begin()) {
    Serial.println("[board] LVGL registration failed");
    return false;
  }
  const esp_err_t light = candidate->display.backlight_on();
  if (light != ESP_OK) {
    Serial.printf("[board] backlight failed: %s\n", esp_err_to_name(light));
    return false;
  }
  runtime_ = std::move(candidate);
  return true;
}

void Board::tick() {
  if (runtime_) {
    runtime_->ui.tick();
    runtime_->audio.tick();
  }
}

bool Board::set_backlight_level(std::uint8_t level) {
  return runtime_ && runtime_->display.set_backlight_level(level) == ESP_OK;
}

bool Board::set_output_volume(std::uint8_t level) {
  return runtime_ && runtime_->audio.set_volume(level);
}

bool Board::play_audio_preview(hmi::audio::PreviewClip clip) {
  return runtime_ && runtime_->audio.play(runtime_->bus.handle, clip);
}

bool Board::stop_audio_preview() {
  return runtime_ && runtime_->audio.stop();
}

bool Board::play_audio_stream(hmi::audio::PcmStream stream) {
  return runtime_ && runtime_->audio.play_stream(runtime_->bus.handle, stream);
}

bool Board::pause_audio_clip() { return runtime_ && runtime_->audio.pause(); }

bool Board::resume_audio_clip() { return runtime_ && runtime_->audio.resume(); }

hmi::audio::ClipPlaybackSnapshot Board::audio_clip_snapshot() const noexcept {
  return runtime_ ? runtime_->audio.snapshot()
                  : hmi::audio::ClipPlaybackSnapshot{hmi::audio::ClipState::error, 0};
}

#if HMI_PROFILE_HAS_TIME
hmi::time::RtcStatus Board::read_rtc(hmi::time::DateTimeValue &value) noexcept {
  return runtime_ ? runtime_->rtc.read(runtime_->bus.handle, value) : hmi::time::RtcStatus::not_detected;
}

hmi::time::RtcStatus Board::write_rtc(const hmi::time::DateTimeValue &value) noexcept {
  return runtime_ ? runtime_->rtc.write(runtime_->bus.handle, value) : hmi::time::RtcStatus::not_detected;
}
#endif

bool Board::begin_storage() noexcept {
  return runtime_ && storage_.begin();
}

bool Board::end_storage() noexcept { return storage_.end(); }

StorageUsbStart Board::expose_storage_usb() noexcept {
  return runtime_ ? storage_.expose_usb() : StorageUsbStart::card_failed;
}

StorageUsbRelease Board::reclaim_storage_usb() noexcept { return storage_.reclaim_usb(); }

StorageUsbStatus Board::storage_usb_status() const noexcept { return storage_.usb_status(); }

}  // namespace hmi::boards::jc8012p4a1
