#include "pages/power_saving/power_saving_view.hpp"

namespace hmi::samples::suite::power_saving {
namespace {

using hmi::power::kDimPresetSeconds;
using hmi::power::kOffPresetSeconds;
using TextId = generated::TextId;

constexpr std::uint16_t kSecondsPerMinute = 60U;

}  // namespace

bool adjust_dim(hmi::power::ScreenPowerSettings& settings, int direction) noexcept {
  const std::uint16_t dim =
      hmi::power::step_preset(kDimPresetSeconds.data(), kDimPresetSeconds.size(),
                              settings.dim_after_seconds, direction);
  if (dim == settings.dim_after_seconds) {
    return false;
  }
  std::uint16_t off = settings.off_after_seconds;
  if (dim >= off) {
    off = 0U;
    for (const std::uint16_t candidate : kOffPresetSeconds) {
      if (candidate > dim) {
        off = candidate;
        break;
      }
    }
    if (off == 0U) {
      return false;
    }
  }
  settings.dim_after_seconds = dim;
  settings.off_after_seconds = off;
  return true;
}

bool adjust_off(hmi::power::ScreenPowerSettings& settings, int direction) noexcept {
  const std::uint16_t off =
      hmi::power::step_preset(kOffPresetSeconds.data(), kOffPresetSeconds.size(),
                              settings.off_after_seconds, direction);
  if (off == settings.off_after_seconds) {
    return false;
  }
  std::uint16_t dim = settings.dim_after_seconds;
  if (dim >= off) {
    dim = 0U;
    for (const std::uint16_t candidate : kDimPresetSeconds) {
      if (candidate < off) {
        dim = candidate;
      }
    }
    if (dim == 0U) {
      return false;
    }
  }
  settings.dim_after_seconds = dim;
  settings.off_after_seconds = off;
  return true;
}

DurationText duration_text(std::uint16_t seconds) noexcept {
  DurationText value;
  if (seconds < kSecondsPerMinute) {
    value.id = TextId::power_saving_duration_seconds;
    value.count = seconds;
  } else {
    value.id = TextId::power_saving_duration_minutes;
    value.count = seconds / kSecondsPerMinute;
  }
  return value;
}

bool adjust_mcu_after(hmi::power::ScreenPowerSettings& settings,
                      int direction) noexcept {
  const std::uint16_t after = hmi::power::step_preset(
      hmi::power::kMcuSleepPresetSeconds.data(),
      hmi::power::kMcuSleepPresetSeconds.size(), settings.mcu_sleep_after_seconds,
      direction);
  if (after == settings.mcu_sleep_after_seconds) {
    return false;
  }
  settings.mcu_sleep_after_seconds = after;
  return true;
}

TextId wifi_state_text(bool available,
                       const hmi::power::ScreenPowerSnapshot& snapshot) noexcept {
  if (!available || !snapshot.radio_supported) {
    return TextId::power_saving_wifi_state_unavailable;
  }
  if (snapshot.radio_suspended) {
    return TextId::power_saving_wifi_state_suspended;
  }
  return snapshot.settings.wifi_off_when_screen_off
             ? TextId::power_saving_wifi_state_on_until_off
             : TextId::power_saving_wifi_state_on;
}

McuStateText mcu_state_text(bool available,
                            const hmi::power::ScreenPowerSnapshot& snapshot) noexcept {
  McuStateText value;
  value.seconds = snapshot.seconds_until_mcu_sleep;
  value.count = snapshot.mcu_sleep_count;
  if (!available || !snapshot.mcu_sleep_supported) {
    value.id = TextId::power_saving_mcu_state_unavailable;
  } else if (!snapshot.settings.mcu_sleep_enabled) {
    value.id = TextId::power_saving_mcu_state_disabled;
  } else if (snapshot.mcu_sleep_failed) {
    value.id = TextId::power_saving_mcu_state_failed;
  } else if (snapshot.mcu_sleep_blocked) {
    value.id = TextId::power_saving_mcu_state_blocked;
  } else if (snapshot.seconds_until_mcu_sleep != 0U) {
    value.id = TextId::power_saving_mcu_state_remaining;
  } else {
    value.id = TextId::power_saving_mcu_state_after_screen_off;
  }
  return value;
}

TextId state_text(bool available, hmi::power::ScreenPowerState state) noexcept {
  if (!available) {
    return TextId::power_saving_state_unavailable;
  }
  switch (state) {
    case hmi::power::ScreenPowerState::awake:
      return TextId::power_saving_state_awake;
    case hmi::power::ScreenPowerState::dimmed:
      return TextId::power_saving_state_dimmed;
    case hmi::power::ScreenPowerState::off:
      return TextId::power_saving_state_off;
  }
  return TextId::power_saving_state_awake;
}

}  // namespace hmi::samples::suite::power_saving
