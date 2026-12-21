#pragma once

#include "hmi/power/screen_power_controller.hpp"
#include "settings/registry_settings.hpp"

namespace hmi::platform::windows::power {

/** 절전 구성을 레지스트리에 한 항목으로 저장한다. settings는 컨트롤러보다 오래 살아야 한다. */
inline hmi::power::ScreenPowerSettingsStore registry_screen_power_settings(RegistrySettings &settings) noexcept {
  using hmi::power::ScreenPowerSettings;
  return {&settings,
      [](void *context, ScreenPowerSettings &out) noexcept {
        std::array<std::uint16_t, 5> fields{};
        if (!static_cast<RegistrySettings *>(context)->load_binary("screen_power", fields.data(), sizeof(fields)) ||
            fields[0] != 1U || fields[1] > 7U) return false;
        const ScreenPowerSettings value{bool(fields[1] & 1U), bool(fields[1] & 2U), bool(fields[1] & 4U),
            fields[2], fields[3], fields[4]};
        if (!hmi::power::is_valid(value)) return false;
        out = value;
        return true;
      },
      [](void *context, const ScreenPowerSettings &value) noexcept {
        if (!hmi::power::is_valid(value)) return false;
        const auto flags = static_cast<std::uint16_t>(value.enabled |
            (value.wifi_off_when_screen_off << 1) | (value.mcu_sleep_enabled << 2));
        const std::array<std::uint16_t, 5> fields{
            1U, flags, value.dim_after_seconds, value.off_after_seconds, value.mcu_sleep_after_seconds};
        return static_cast<RegistrySettings *>(context)->save_binary("screen_power", fields.data(), sizeof(fields));
      }};
}

}  // namespace hmi::platform::windows::power
