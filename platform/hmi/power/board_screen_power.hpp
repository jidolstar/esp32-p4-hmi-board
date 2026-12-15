#pragma once

#include "hmi/power/screen_power_controller.hpp"

#include "board_target.hpp"
namespace hmi::storage { class StorageAccessPort; }

namespace hmi::platform::hmi_host::power {

/**
 * 선택된 Board의 백라이트·light sleep과 profile NVS namespace를 절전 port로 묶는다.
 *
 * Board와 namespace 문자열은 이 객체보다 오래 살아야 한다. 백라이트 mode와 MCU sleep은
 * Board 공개 API로만 다루고, 설정은 `Preferences`의 `pwr_*` key에 저장한다. 사용자 밝기
 * key는 건드리지 않는다. 모든 호출은 Arduino loop task에서 한다.
 */
class BoardScreenPower {
 public:
  BoardScreenPower(hmi::platform::board_target::Board& board,
                   const char* nvs_namespace, hmi::storage::StorageAccessPort* storage) noexcept;

  [[nodiscard]] hmi::power::BacklightModePort backlight_port() noexcept;
  [[nodiscard]] hmi::power::ScreenPowerSettingsStore settings_store() noexcept;
  /**
   * Board light sleep을 MCU sleep 계약으로 옮긴다. 터치로 깨어나면 Board가 LVGL 입력 활동을
   * 기록하므로 다음 tick의 무입력 시간이 0부터 다시 세어진다.
   */
  [[nodiscard]] hmi::power::McuSleepPort mcu_sleep_port() noexcept;

 private:
  static bool set_mode(void* context, hmi::power::BacklightMode mode) noexcept;
  static bool can_sleep(void* context) noexcept;
  static bool sleep_until_wake(void* context) noexcept;
  static bool load(void* context, hmi::power::ScreenPowerSettings& settings) noexcept;
  static bool save(void* context,
                   const hmi::power::ScreenPowerSettings& settings) noexcept;

  hmi::platform::board_target::Board& board_;
  const char* nvs_namespace_ = nullptr;
  hmi::storage::StorageAccessPort* storage_ = nullptr;
};

}  // namespace hmi::platform::hmi_host::power
