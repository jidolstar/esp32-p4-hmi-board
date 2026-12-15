#pragma once

#include "hmi/power/screen_power_controller.hpp"

namespace hmi::platform::windows::power {

/**
 * Windows simulator에서 절전 설정을 실행 동안만 보관하는 저장소다.
 *
 * PC 파일이나 registry에 쓰지 않으므로 simulator를 다시 열면 기본값으로 시작한다. 객체는
 * controller보다 오래 살아야 한다. 백라이트 출력은 SDL port를 소유한 host가 연결한다.
 */
class MemoryScreenPowerSettings {
 public:
  [[nodiscard]] hmi::power::ScreenPowerSettingsStore store() noexcept;

 private:
  static bool load(void* context, hmi::power::ScreenPowerSettings& settings) noexcept;
  static bool save(void* context,
                   const hmi::power::ScreenPowerSettings& settings) noexcept;

  hmi::power::ScreenPowerSettings stored_{};
  bool has_stored_ = false;
};

}  // namespace hmi::platform::windows::power
