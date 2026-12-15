#include "power/memory_screen_power_settings.hpp"

namespace hmi::platform::windows::power {

hmi::power::ScreenPowerSettingsStore MemoryScreenPowerSettings::store() noexcept {
  return {this, &MemoryScreenPowerSettings::load, &MemoryScreenPowerSettings::save};
}

bool MemoryScreenPowerSettings::load(void* context,
                                     hmi::power::ScreenPowerSettings& settings) noexcept {
  auto& self = *static_cast<MemoryScreenPowerSettings*>(context);
  if (!self.has_stored_) {
    return false;
  }
  settings = self.stored_;
  return true;
}

bool MemoryScreenPowerSettings::save(
    void* context, const hmi::power::ScreenPowerSettings& settings) noexcept {
  auto& self = *static_cast<MemoryScreenPowerSettings*>(context);
  self.stored_ = settings;
  self.has_stored_ = true;
  return true;
}

}  // namespace hmi::platform::windows::power
