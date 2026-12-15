#include "power/board_screen_power.hpp"

#include <Preferences.h>

#include "board.hpp"
#if HMI_PROFILE_HAS_STORAGE
#include "hmi/storage/storage_access_port.hpp"
#endif
#include <esp_log.h>

namespace hmi::platform::hmi_host::power {
namespace {

using hmi::platform::board_target::BacklightPowerMode;
using hmi::platform::board_target::LightSleepResult;
using hmi::power::BacklightMode;
using hmi::power::ScreenPowerSettings;

constexpr char kEnabledKey[] = "pwr_enabled";
constexpr char kDimKey[] = "pwr_dim";
constexpr char kOffKey[] = "pwr_off";
// 2026-11-13에 추가한 key다. 이전 firmware가 저장한 설정에는 없으므로 없으면 기본값을 쓴다.
constexpr char kWifiOffKey[] = "pwr_wifi";
constexpr char kMcuSleepKey[] = "pwr_mcu";
constexpr char kMcuAfterKey[] = "pwr_mcu_s";

BacklightPowerMode board_mode(BacklightMode mode) noexcept {
  switch (mode) {
    case BacklightMode::normal:
      return BacklightPowerMode::normal;
    case BacklightMode::dimmed:
      return BacklightPowerMode::dimmed;
    case BacklightMode::off:
      return BacklightPowerMode::off;
  }
  return BacklightPowerMode::normal;
}

}  // namespace

BoardScreenPower::BoardScreenPower(hmi::platform::board_target::Board& board,
                                   const char* nvs_namespace, hmi::storage::StorageAccessPort* storage) noexcept
    : board_(board), nvs_namespace_(nvs_namespace), storage_(storage) {}

hmi::power::BacklightModePort BoardScreenPower::backlight_port() noexcept {
  return {this, &BoardScreenPower::set_mode};
}

hmi::power::ScreenPowerSettingsStore BoardScreenPower::settings_store() noexcept {
  return {this, &BoardScreenPower::load, &BoardScreenPower::save};
}

hmi::power::McuSleepPort BoardScreenPower::mcu_sleep_port() noexcept {
  return {this, &BoardScreenPower::can_sleep, &BoardScreenPower::sleep_until_wake};
}

bool BoardScreenPower::set_mode(void* context, BacklightMode mode) noexcept {
  auto& self = *static_cast<BoardScreenPower*>(context);
  return self.board_.set_backlight_power_mode(board_mode(mode));
}

bool BoardScreenPower::can_sleep(void* context) noexcept {
  const auto& self = *static_cast<BoardScreenPower*>(context);
#if HMI_PROFILE_HAS_STORAGE
  if (self.storage_) {
    const auto sd = self.storage_->snapshot();
    if (sd.usb_active || sd.result == hmi::storage::StorageResult::busy) return false;
  }
#endif
  return self.board_.light_sleep_ready();
}

bool BoardScreenPower::sleep_until_wake(void* context) noexcept {
  if (!can_sleep(context)) return false;
  auto& self = *static_cast<BoardScreenPower*>(context);
  const LightSleepResult result = self.board_.light_sleep_until_touch();
  if (result != LightSleepResult::touch) {
    ESP_LOGE("power", "light sleep not entered result=%u",
                  static_cast<unsigned>(result));
    return false;
  }
  return true;
}

bool BoardScreenPower::load(void* context, ScreenPowerSettings& settings) noexcept {
  auto& self = *static_cast<BoardScreenPower*>(context);
  if (self.nvs_namespace_ == nullptr || self.nvs_namespace_[0] == '\0') {
    return false;
  }
  Preferences preferences;
  if (!preferences.begin(self.nvs_namespace_, true)) {
    return false;
  }
  // 화면 절전 세 key가 모두 있어야 저장값으로 본다. 일부만 있으면 controller가 기본값을 쓴다.
  const bool stored = preferences.isKey(kEnabledKey) && preferences.isKey(kDimKey) &&
                      preferences.isKey(kOffKey);
  if (stored) {
    const ScreenPowerSettings defaults{};
    settings.enabled = preferences.getUChar(kEnabledKey, 1U) != 0U;
    settings.dim_after_seconds = preferences.getUShort(kDimKey, 60U);
    settings.off_after_seconds = preferences.getUShort(kOffKey, 180U);
    settings.wifi_off_when_screen_off =
        preferences.getUChar(kWifiOffKey,
                             defaults.wifi_off_when_screen_off ? 1U : 0U) != 0U;
    settings.mcu_sleep_enabled =
        preferences.getUChar(kMcuSleepKey, defaults.mcu_sleep_enabled ? 1U : 0U) != 0U;
    settings.mcu_sleep_after_seconds =
        preferences.getUShort(kMcuAfterKey, defaults.mcu_sleep_after_seconds);
  }
  preferences.end();
  return stored;
}

bool BoardScreenPower::save(void* context,
                            const ScreenPowerSettings& settings) noexcept {
  auto& self = *static_cast<BoardScreenPower*>(context);
  if (self.nvs_namespace_ == nullptr || self.nvs_namespace_[0] == '\0') {
    return false;
  }
  Preferences preferences;
  if (!preferences.begin(self.nvs_namespace_, false)) {
    return false;
  }
  const bool saved =
      preferences.putUChar(kEnabledKey, settings.enabled ? 1U : 0U) == 1U &&
      preferences.putUShort(kDimKey, settings.dim_after_seconds) == 2U &&
      preferences.putUShort(kOffKey, settings.off_after_seconds) == 2U &&
      preferences.putUChar(kWifiOffKey, settings.wifi_off_when_screen_off ? 1U : 0U) ==
          1U &&
      preferences.putUChar(kMcuSleepKey, settings.mcu_sleep_enabled ? 1U : 0U) == 1U &&
      preferences.putUShort(kMcuAfterKey, settings.mcu_sleep_after_seconds) == 2U;
  preferences.end();
  return saved;
}

}  // namespace hmi::platform::hmi_host::power
