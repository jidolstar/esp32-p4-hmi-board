#include <cassert>
#include <set>

#include "pages/power_saving/power_saving_view.hpp"

namespace {

using hmi::power::is_valid;
using hmi::power::kDimPresetSeconds;
using hmi::power::kOffPresetSeconds;
using hmi::power::ScreenPowerSettings;
using hmi::power::ScreenPowerState;
using hmi::samples::suite::generated::TextId;
using namespace hmi::samples::suite::power_saving;

ScreenPowerSettings make(std::uint16_t dim, std::uint16_t off) {
  ScreenPowerSettings settings;
  settings.dim_after_seconds = dim;
  settings.off_after_seconds = off;
  return settings;
}

void test_adjust_dim_raises_off_when_needed() {
  auto settings = make(60U, 180U);
  assert(adjust_dim(settings, 1));
  assert(settings.dim_after_seconds == 120U && settings.off_after_seconds == 180U);
  // 어둡게 300초는 끄기 180초보다 길어지므로 끄기를 더 긴 가장 가까운 600초로 올린다.
  assert(adjust_dim(settings, 1));
  assert(settings.dim_after_seconds == 300U && settings.off_after_seconds == 600U);
  settings = make(600U, 1800U);
  assert(!adjust_dim(settings, 1));
  assert(settings.dim_after_seconds == 600U && settings.off_after_seconds == 1800U);
  settings = make(15U, 30U);
  assert(!adjust_dim(settings, -1));
}

void test_adjust_off_lowers_dim_when_needed() {
  auto settings = make(60U, 180U);
  // 끄기 60초는 어둡게 60초와 같으므로 어둡게를 더 짧은 가장 가까운 30초로 내린다.
  assert(adjust_off(settings, -1));
  assert(settings.dim_after_seconds == 30U && settings.off_after_seconds == 60U);
  settings = make(60U, 180U);
  assert(adjust_off(settings, 1));
  assert(settings.dim_after_seconds == 60U && settings.off_after_seconds == 300U);
  settings = make(15U, 30U);
  assert(!adjust_off(settings, -1));
  settings = make(600U, 1800U);
  assert(!adjust_off(settings, 1));
}

void test_every_adjustment_keeps_settings_valid() {
  for (const std::uint16_t dim : kDimPresetSeconds) {
    for (const std::uint16_t off : kOffPresetSeconds) {
      const auto original = make(dim, off);
      if (!is_valid(original)) {
        continue;
      }
      for (const int direction : {-1, 1}) {
        auto settings = original;
        if (adjust_dim(settings, direction)) {
          assert(is_valid(settings));
          assert(!(settings == original));
        } else {
          assert(settings == original);
        }
        settings = original;
        if (adjust_off(settings, direction)) {
          assert(is_valid(settings));
          assert(!(settings == original));
        } else {
          assert(settings == original);
        }
      }
    }
  }
}

void test_duration_and_state_text() {
  auto duration = duration_text(15U);
  assert(duration.id == TextId::power_saving_duration_seconds && duration.count == 15U);
  duration = duration_text(30U);
  assert(duration.id == TextId::power_saving_duration_seconds && duration.count == 30U);
  duration = duration_text(60U);
  assert(duration.id == TextId::power_saving_duration_minutes && duration.count == 1U);
  duration = duration_text(1800U);
  assert(duration.id == TextId::power_saving_duration_minutes && duration.count == 30U);
  for (const std::uint16_t seconds : kOffPresetSeconds) {
    const auto value = duration_text(seconds);
    // 1분 이상 preset은 모두 분 단위로 나누어 떨어져야 표시가 정확하다.
    if (value.id == TextId::power_saving_duration_minutes) {
      assert(value.count * 60U == seconds);
    }
  }

  std::set<TextId> states = {
      state_text(true, ScreenPowerState::awake),
      state_text(true, ScreenPowerState::dimmed),
      state_text(true, ScreenPowerState::off),
      state_text(false, ScreenPowerState::awake)};
  assert(states.size() == 4U);
  assert(state_text(false, ScreenPowerState::off) ==
         TextId::power_saving_state_unavailable);
}

void test_adjust_mcu_after_stays_in_presets() {
  auto settings = make(60U, 180U);
  assert(settings.mcu_sleep_after_seconds == 30U);
  assert(adjust_mcu_after(settings, 1));
  assert(settings.mcu_sleep_after_seconds == 60U && is_valid(settings));
  assert(adjust_mcu_after(settings, -1) && adjust_mcu_after(settings, -1));
  assert(settings.mcu_sleep_after_seconds == 10U);
  assert(!adjust_mcu_after(settings, -1));
  settings.mcu_sleep_after_seconds = 600U;
  assert(!adjust_mcu_after(settings, 1));
  // 화면 시간과 무관하게 바뀌며 모든 preset에서 결과가 유효하다.
  for (const std::uint16_t after : hmi::power::kMcuSleepPresetSeconds) {
    for (const int direction : {-1, 1}) {
      auto value = make(15U, 30U);
      value.mcu_sleep_after_seconds = after;
      adjust_mcu_after(value, direction);
      assert(is_valid(value));
      assert(value.dim_after_seconds == 15U && value.off_after_seconds == 30U);
    }
  }
  // 10초 preset은 초, 1분 이상은 분 단위로 나누어 떨어진다.
  for (const std::uint16_t after : hmi::power::kMcuSleepPresetSeconds) {
    const auto value = duration_text(after);
    if (value.id == TextId::power_saving_duration_minutes) {
      assert(value.count * 60U == after);
    }
  }
}

void test_wifi_and_mcu_state_text() {
  hmi::power::ScreenPowerSnapshot snapshot;
  assert(wifi_state_text(true, snapshot) == TextId::power_saving_wifi_state_unavailable);
  assert(wifi_state_text(false, snapshot) == TextId::power_saving_wifi_state_unavailable);
  snapshot.radio_supported = true;
  assert(wifi_state_text(true, snapshot) == TextId::power_saving_wifi_state_on);
  snapshot.settings.wifi_off_when_screen_off = true;
  assert(wifi_state_text(true, snapshot) ==
         TextId::power_saving_wifi_state_on_until_off);
  snapshot.radio_suspended = true;
  assert(wifi_state_text(true, snapshot) == TextId::power_saving_wifi_state_suspended);

  hmi::power::ScreenPowerSnapshot mcu;
  mcu.mcu_sleep_count = 3U;
  mcu.seconds_until_mcu_sleep = 42U;
  assert(mcu_state_text(true, mcu).id == TextId::power_saving_mcu_state_unavailable);
  mcu.mcu_sleep_supported = true;
  assert(mcu_state_text(false, mcu).id == TextId::power_saving_mcu_state_unavailable);
  assert(mcu_state_text(true, mcu).id == TextId::power_saving_mcu_state_disabled);
  mcu.settings.mcu_sleep_enabled = true;
  auto state = mcu_state_text(true, mcu);
  assert(state.id == TextId::power_saving_mcu_state_remaining);
  assert(state.seconds == 42U && state.count == 3U);
  mcu.seconds_until_mcu_sleep = 0U;
  state = mcu_state_text(true, mcu);
  assert(state.id == TextId::power_saving_mcu_state_after_screen_off && state.count == 3U);
  // 미룸과 실패는 남은 시간보다 먼저 보이고, 실패가 미룸보다 우선한다.
  mcu.seconds_until_mcu_sleep = 42U;
  mcu.mcu_sleep_blocked = true;
  assert(mcu_state_text(true, mcu).id == TextId::power_saving_mcu_state_blocked);
  mcu.mcu_sleep_failed = true;
  assert(mcu_state_text(true, mcu).id == TextId::power_saving_mcu_state_failed);
}

}  // namespace

int main() {
  test_adjust_dim_raises_off_when_needed();
  test_adjust_off_lowers_dim_when_needed();
  test_every_adjustment_keeps_settings_valid();
  test_duration_and_state_text();
  test_adjust_mcu_after_stays_in_presets();
  test_wifi_and_mcu_state_text();
  return 0;
}
