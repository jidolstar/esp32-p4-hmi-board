#include "board.hpp"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <lvgl.h>
#include <src/extra/libs/fsdrv/lv_fsdrv.h>

#include <new>

#include "config.hpp"
#if HMI_PROFILE_HAS_ASSETS
#include "internal/asset_usb_updater.hpp"
#endif
#if HMI_PROFILE_HAS_STORAGE
#include "internal/storage_msc_transition.hpp"
#endif
#include "log.hpp"

namespace hmi::boards::jc1060p470c {
namespace {

// GT911 INT가 MCU를 깨우지 못하는 경우에도 이 간격마다 I2C로 터치를 확인한다.
constexpr std::uint64_t kTouchPollIntervalUs = 1000000ULL;

}  // namespace

Board::Board()
#if HMI_PROFILE_HAS_SETTINGS
    : touch_(touch_i2c_), storage_facade_(storage_),
      audio_service_(storage_facade_, touch_i2c_),
      audio_(audio_service_) {}
#else
    : touch_(touch_i2c_), storage_facade_(storage_) {}
#endif

Board::~Board() = default;

bool Board::begin() {
  if (!begin_hardware()) {
    return false;
  }

  lv_init();
  if (!lvgl_.attach_display(display_)) {
    HMI_LOG_ERROR("[board] LVGL display attach failed\r\n");
    return false;
  }
  if (!lvgl_.attach_touch(touch_)) {
    HMI_LOG_ERROR("[board] LVGL touch attach failed\r\n");
    return false;
  }

  HMI_LOG_INFO("[board] LVGL ready\r\n");
  return true;
}

bool Board::begin_hardware() {
  HMI_LOG_INFO("[board] begin name=%s\r\n", config::kName);

  if (!touch_i2c_.begin(config::kTouchSda, config::kTouchScl,
                        config::kTouchI2cFrequency)) {
    HMI_LOG_ERROR("[board] touch I2C init failed\r\n");
    return false;
  }
  if (!display_.begin()) {
    HMI_LOG_ERROR("[board] display init failed\r\n");
    return false;
  }
  if (!touch_.begin()) {
    HMI_LOG_ERROR("[board] touch init failed\r\n");
    return false;
  }

#if HMI_PROFILE_HAS_SETTINGS
  // 오디오 실패는 display/touch 부팅을 막지 않으며 page에서 unavailable로 드러낸다.
  if (!audio_service_.begin()) {
    HMI_LOG_ERROR("[audio] worker unavailable\r\n");
  }
#endif

  HMI_LOG_INFO("[board] hardware ready\r\n");
  return true;
}

TouchPoint Board::last_touch() const { return touch_.last_touch(); }

bool Board::set_backlight_level(std::uint8_t level) {
  return display_.set_backlight_level(level);
}

bool Board::set_backlight_power_mode(BacklightPowerMode mode) {
  return display_.set_backlight_power_mode(mode);
}

bool Board::light_sleep_ready() const noexcept {
#if HMI_PROFILE_HAS_STORAGE
  if (usb_msc_.snapshot().active) {
    return false;
  }
#endif
#if HMI_PROFILE_HAS_ASSETS
  if (asset_usb_updater_ != nullptr) {
    const AssetUpdatePhase phase = asset_usb_updater_->status().phase;
    // 완료 단계는 곧 재시작하므로 그 사이에도 재우지 않는다.
    if (phase == AssetUpdatePhase::preparing ||
        phase == AssetUpdatePhase::receiving ||
        phase == AssetUpdatePhase::completed) {
      return false;
    }
  }
#endif
#if HMI_PROFILE_HAS_SETTINGS
  switch (audio_.status().state) {
    case AudioState::starting:
    case AudioState::playing:
    case AudioState::pausing:
    case AudioState::resuming:
      return false;
    default:
      break;
  }
#endif
#if HMI_PROFILE_HAS_CAMERA
  if (camera_.active()) {
    return false;
  }
#endif
  return display_.output_ready();
}

LightSleepResult Board::light_sleep_until_touch() noexcept {
  if (!light_sleep_ready()) {
    return LightSleepResult::not_ready;
  }
  // 손가락이 이미 닿아 있으면 재우지 않는다. 이 읽기는 대기 중인 GT911 보고도 지운다.
  if (touch_.touched_now()) {
    lvgl_.resume_after_sleep(true);
    return LightSleepResult::touch;
  }
  const int idle_level = touch_.interrupt_idle_level();
  const auto irq = static_cast<gpio_num_t>(config::kTouchIrq);
  HMI_LOG_INFO("[power] light sleep enter irq_idle=%d\r\n", idle_level);
  if (!display_.suspend_output()) {
    lvgl_.resume_after_sleep(false);
    return LightSleepResult::failed;
  }

  const std::uint32_t started_ms = millis();
  unsigned polls = 0U;
  bool woke_by_irq = false;
  bool woke_by_touch = false;
  bool sleep_failed =
      gpio_wakeup_enable(irq, idle_level == 0 ? GPIO_INTR_HIGH_LEVEL
                                              : GPIO_INTR_LOW_LEVEL) != ESP_OK ||
      esp_sleep_enable_gpio_wakeup() != ESP_OK ||
      esp_sleep_enable_timer_wakeup(kTouchPollIntervalUs) != ESP_OK;
  while (!sleep_failed && !woke_by_touch) {
    if (esp_light_sleep_start() != ESP_OK) {
      sleep_failed = true;
      break;
    }
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO) {
      woke_by_irq = true;
      woke_by_touch = true;
      break;
    }
    ++polls;
    woke_by_touch = touch_.touched_now();
    // 깨어 있는 짧은 동안 다른 task와 idle task가 실행되도록 양보한다.
    vTaskDelay(1);
  }
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
  gpio_wakeup_disable(irq);

  if (!display_.resume_output() || !lvgl_.reattach_display()) {
    // 화면 없이 계속 동작하면 사용자가 복구할 수 없으므로 재시작해 부팅 경로로 되살린다.
    HMI_LOG_ERROR("[power] display restore failed after light sleep\r\n");
    restart();
  }
  lvgl_.resume_after_sleep(woke_by_touch);
  HMI_LOG_INFO("[power] light sleep wake=%s slept_ms=%lu polls=%u\r\n",
               sleep_failed ? "failed" : (woke_by_irq ? "irq" : "poll"),
               static_cast<unsigned long>(millis() - started_ms), polls);
  return sleep_failed ? LightSleepResult::failed : LightSleepResult::touch;
}

bool Board::begin_storage() {
  if (!storage_facade_.ready() && !storage_.begin()) {
    return false;
  }

  if (lvgl_storage_ready_) {
    return true;
  }

  // lv_font_load의 A: 경로가 Arduino VFS의 /sdcard mount를 사용하도록 연결한다.
#if LV_USE_FS_STDIO
  lv_fs_stdio_init();
#endif
  lvgl_storage_ready_ = true;
  HMI_LOG_INFO("[board] LVGL storage driver ready letter=A\r\n");
  return true;
}

bool Board::storage_ready() const noexcept { return storage_facade_.ready(); }

UsbMscEnterResult Board::enter_usb_msc() noexcept {
#if HMI_PROFILE_HAS_STORAGE
  return internal::enter_storage_usb_msc(storage_, usb_msc_);
#else
  return UsbMscEnterResult::unavailable;
#endif
}

UsbMscExitResult Board::exit_usb_msc(
    std::uint32_t drain_timeout_ms) noexcept {
#if HMI_PROFILE_HAS_STORAGE
  return internal::exit_storage_usb_msc(storage_, usb_msc_,
                                        drain_timeout_ms);
#else
  (void)drain_timeout_ms;
  return UsbMscExitResult::not_active;
#endif
}

bool Board::retry_storage_mount() noexcept {
  return !storage_facade_.ready() && storage_.begin();
}

UsbMscStatus Board::usb_msc_status() const noexcept {
#if HMI_PROFILE_HAS_STORAGE
  const auto status = usb_msc_.snapshot();
  return {status.active,
          status.media_present,
          status.host_seen,
          status.host_active,
          status.host_ejected,
          status.usb_started,
          status.usb_stopped,
          status.suspended,
          status.io_error,
          status.in_flight,
          status.event_revision,
          status.can_release};
#else
  return {};
#endif
}

bool Board::enable_usb_asset_updates(const char* profile_id,
                                     const char* storage_root) {
#if HMI_PROFILE_HAS_ASSETS
  if (!asset_usb_updater_) {
    asset_usb_updater_.reset(
        new (std::nothrow) internal::AssetUsbUpdater(storage_facade_));
  }
  return asset_usb_updater_ != nullptr &&
         asset_usb_updater_->begin(profile_id, storage_root);
#else
  (void)profile_id;
  (void)storage_root;
  return false;
#endif
}

AssetUpdateStatus Board::asset_update_status() const noexcept {
#if HMI_PROFILE_HAS_ASSETS
  return asset_usb_updater_ == nullptr ? AssetUpdateStatus{}
                                       : asset_usb_updater_->status();
#else
  return {};
#endif
}

void Board::restart() noexcept {
  HMI_LOG_INFO("[board] software restart requested\r\n");
  ESP.restart();
}

void Board::tick() {
  // CDC 수신량을 제한해 같은 loop의 LVGL timer 처리를 계속 보장한다.
#if HMI_PROFILE_HAS_ASSETS
  if (asset_usb_updater_ != nullptr) {
    asset_usb_updater_->tick();
  }
#endif
  lvgl_.tick(millis());
}

}  // namespace hmi::boards::jc1060p470c
