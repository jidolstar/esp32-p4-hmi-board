#include "board.hpp"

#include <Arduino.h>
#include <new>
#include <utility>

#if HMI_PROFILE_HAS_POWER
#include <esp_sleep.h>
#include <esp_system.h>
#endif

#if HMI_PROFILE_HAS_CAMERA
#include "camera.hpp"
#endif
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
  std::uint8_t brightness = 10;
  BacklightPowerMode backlight_mode = BacklightPowerMode::normal;
#if HMI_PROFILE_HAS_CAMERA
  Camera camera{bus.handle};
#endif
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

std::uint32_t Board::display_frame_sequence() const noexcept {
  return runtime_ ? runtime_->ui.display_frame_sequence() : 0;
}

bool Board::display_frame_confirmed_after(std::uint32_t baseline) noexcept {
  return runtime_ && runtime_->ui.display_frame_confirmed_after(baseline);
}

Camera *Board::camera() noexcept {
#if HMI_PROFILE_HAS_CAMERA
  if (runtime_) return &runtime_->camera;
#endif
  return nullptr;
}

bool Board::set_backlight_level(std::uint8_t level) {
  if (!runtime_ || level < 1 || level > 10) return false;
  if (runtime_->backlight_mode == BacklightPowerMode::normal &&
      runtime_->display.set_backlight_level(level) != ESP_OK) return false;
  runtime_->brightness = level;
  return true;
}

bool Board::set_backlight_power_mode(BacklightPowerMode mode) {
  if (!runtime_) return false;
  const auto level = mode == BacklightPowerMode::off ? 0 :
                     mode == BacklightPowerMode::dimmed ? 1 : runtime_->brightness;
  if (runtime_->display.set_backlight_level(level) != ESP_OK) return false;
  runtime_->backlight_mode = mode;
  return true;
}

bool Board::light_sleep_ready() const noexcept {
#if HMI_PROFILE_HAS_POWER
  if (!runtime_ || runtime_->backlight_mode != BacklightPowerMode::off || storage_.usb_status().active) return false;
#if HMI_PROFILE_HAS_CAMERA
  if (runtime_->camera.active()) return false;
#endif
  using hmi::audio::ClipState;
  const auto state = runtime_->audio.snapshot().state;
  return state != ClipState::starting && state != ClipState::playing && state != ClipState::pausing;
#else
  return false;
#endif
}

LightSleepResult Board::light_sleep_until_touch() noexcept {
#if HMI_PROFILE_HAS_POWER
  if (!light_sleep_ready()) return LightSleepResult::not_ready;
  auto &runtime = *runtime_;
  internal::Point point{};
  if (runtime.touch.read(point)) {
    Serial.println("[screen-power] sleep skipped reason=touch_already_down");
    runtime.ui.resume_after_sleep(true);
    return LightSleepResult::touch;
  }
  const auto pin = internal::TouchController::kInterrupt;
  const auto wake_level = gpio_get_level(pin) == 0 ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL;

  // P4에서는 디지털 GPIO 레벨로 light sleep을 깨운다. 짧은 INT 펄스가 누락될 때는 I²C로 다시 확인한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/docs/en/api-reference/system/sleep_modes.rst
  constexpr std::uint64_t touch_poll_us = 250000;
  if (const auto result = esp_sleep_enable_timer_wakeup(touch_poll_us); result != ESP_OK) {
    Serial.printf("[screen-power] sleep failed stage=timer error=%s\n", esp_err_to_name(result));
    return LightSleepResult::failed;
  }
  const bool pin_armed = gpio_wakeup_enable(pin, wake_level) == ESP_OK;
  const bool gpio_armed = pin_armed && esp_sleep_enable_gpio_wakeup() == ESP_OK;
  const bool suspended = runtime.display.suspend_output();
  esp_err_t sleep_result = ESP_OK;
  bool touched = false;
  unsigned polls = 0;
  unsigned sleep_cycles = 0;
  const char *wake = "none";
  if (suspended) {
    // 기본 빌드에서 SDK 상세 로그를 꺼도 실기기 인수에 필요한 기록은 UART로 남긴다.
    Serial.printf("[screen-power] sleep begin gpio_armed=%d\n", gpio_armed);
    do {
      // 패널을 내리는 동안 이미 들어온 터치는 잠들기 전에 먼저 소비한다.
      touched = runtime.touch.read(point);
      if (touched) {
        wake = sleep_cycles != 0 ? "touch_poll" : "touch_before_sleep";
        break;
      }
      sleep_result = esp_light_sleep_start();
      if (sleep_result != ESP_OK) break;
      ++sleep_cycles;
      touched = gpio_armed && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO;
      if (touched) wake = "gpio";
      if (!touched) {
        ++polls;
        vTaskDelay(1);
      }
    } while (!touched);
  }
  if (gpio_armed) esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
  if (pin_armed) gpio_wakeup_disable(pin);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
  if (!suspended) {
    Serial.println("[screen-power] sleep failed stage=panel_suspend");
    return LightSleepResult::failed;
  }

  if (runtime.display.begin() != ESP_OK || runtime.display.backlight_on(0) != ESP_OK) {
    Serial.println("[screen-power] sleep failed stage=panel_restore");
    Serial.flush();
    esp_restart();
  }
  runtime.ui.resume_after_sleep(touched);
  Serial.printf("[screen-power] sleep end result=%s wake=%s cycles=%u polls=%u\n",
                esp_err_to_name(sleep_result), wake, sleep_cycles, polls);
  if (touched && sleep_result == ESP_OK) return LightSleepResult::touch;
  return LightSleepResult::failed;
#else
  return LightSleepResult::not_ready;
#endif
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
