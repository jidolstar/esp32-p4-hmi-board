#include <cassert>
#include <cstdint>
#include <vector>

#include "hmi/power/screen_power_controller.hpp"

namespace {

using hmi::power::BacklightMode;
using hmi::power::BacklightModePort;
using hmi::power::kDimPresetSeconds;
using hmi::power::kOffPresetSeconds;
using hmi::power::ScreenPowerController;
using hmi::power::ScreenPowerSettings;
using hmi::power::ScreenPowerSettingsStore;
using hmi::power::ScreenPowerState;
using hmi::power::SettingsResult;

struct FakeHost {
  std::vector<BacklightMode> modes;
  bool backlight_ok = true;
  bool has_stored = false;
  ScreenPowerSettings stored{};
  bool save_ok = true;
  unsigned saves = 0U;
};

bool set_mode(void* context, BacklightMode mode) noexcept {
  auto& host = *static_cast<FakeHost*>(context);
  host.modes.push_back(mode);
  return host.backlight_ok;
}

bool load(void* context, ScreenPowerSettings& settings) noexcept {
  auto& host = *static_cast<FakeHost*>(context);
  if (!host.has_stored) {
    return false;
  }
  settings = host.stored;
  return true;
}

bool save(void* context, const ScreenPowerSettings& settings) noexcept {
  auto& host = *static_cast<FakeHost*>(context);
  ++host.saves;
  if (host.save_ok) {
    host.stored = settings;
    host.has_stored = true;
  }
  return host.save_ok;
}

ScreenPowerController started(FakeHost& host) {
  ScreenPowerController controller;
  assert(controller.begin({&host, &set_mode}, {&host, &load, &save}));
  return controller;
}

ScreenPowerSettings settings(bool enabled, std::uint16_t dim, std::uint16_t off) {
  ScreenPowerSettings value;
  value.enabled = enabled;
  value.dim_after_seconds = dim;
  value.off_after_seconds = off;
  return value;
}

void test_begin_uses_defaults_or_valid_stored_settings() {
  FakeHost host;
  auto controller = started(host);
  auto snapshot = controller.snapshot();
  assert(controller.ready());
  assert(snapshot.settings == ScreenPowerSettings{});
  assert(snapshot.settings.enabled);
  assert(snapshot.settings.dim_after_seconds == 60U);
  assert(snapshot.settings.off_after_seconds == 180U);
  assert(host.modes.size() == 1U && host.modes[0] == BacklightMode::normal);

  FakeHost stored;
  stored.has_stored = true;
  stored.stored = settings(false, 30U, 300U);
  assert(started(stored).snapshot().settings == settings(false, 30U, 300U));

  // 어둡게가 끄기보다 늦은 저장값은 쓰지 않고 기본값으로 시작한다.
  FakeHost invalid;
  invalid.has_stored = true;
  invalid.stored = settings(true, 300U, 60U);
  assert(started(invalid).snapshot().settings == ScreenPowerSettings{});

  ScreenPowerController missing;
  assert(!missing.begin({}, {&host, &load, &save}));
  assert(!missing.begin({&host, &set_mode}, {}));
  missing.tick(999999U);
  assert(!missing.ready());
}

void test_inactivity_dims_then_turns_off_and_activity_wakes() {
  FakeHost host;
  auto controller = started(host);
  controller.tick(0U);
  controller.tick(59999U);
  assert(controller.snapshot().state == ScreenPowerState::awake);
  controller.tick(60000U);
  assert(controller.snapshot().state == ScreenPowerState::dimmed);
  controller.tick(179999U);
  assert(controller.snapshot().state == ScreenPowerState::dimmed);
  controller.tick(180000U);
  assert(controller.snapshot().state == ScreenPowerState::off);
  controller.tick(500000U);
  // 새 터치로 무입력 시간이 0 근처로 돌아가면 바로 깨어난다.
  controller.tick(5U);
  assert(controller.snapshot().state == ScreenPowerState::awake);
  const std::vector<BacklightMode> expected = {
      BacklightMode::normal, BacklightMode::dimmed, BacklightMode::off,
      BacklightMode::normal};
  assert(host.modes == expected);
}

void test_disabled_keeps_screen_awake() {
  FakeHost host;
  auto controller = started(host);
  controller.tick(70000U);
  assert(controller.snapshot().state == ScreenPowerState::dimmed);
  assert(controller.apply_settings(settings(false, 60U, 180U)) ==
         SettingsResult::saved);
  controller.tick(71000U);
  assert(controller.snapshot().state == ScreenPowerState::awake);
  controller.tick(10000000U);
  const auto snapshot = controller.snapshot();
  assert(snapshot.state == ScreenPowerState::awake);
  assert(snapshot.seconds_until_dim == 0U && snapshot.seconds_until_off == 0U);
}

void test_apply_settings_validates_and_reports_save_failure() {
  FakeHost host;
  auto controller = started(host);
  assert(controller.apply_settings(settings(true, 60U, 60U)) ==
         SettingsResult::invalid);
  assert(controller.apply_settings(settings(true, 45U, 180U)) ==
         SettingsResult::invalid);
  assert(controller.apply_settings(settings(true, 600U, 300U)) ==
         SettingsResult::invalid);
  assert(controller.apply_settings(ScreenPowerSettings{}) ==
         SettingsResult::unchanged);
  assert(host.saves == 0U);

  const std::uint32_t revision = controller.snapshot().revision;
  assert(controller.apply_settings(settings(true, 15U, 30U)) ==
         SettingsResult::saved);
  assert(host.stored == settings(true, 15U, 30U));
  assert(controller.snapshot().revision > revision);

  // 저장에 실패해도 이번 실행에는 새 시간을 적용한다.
  host.save_ok = false;
  assert(controller.apply_settings(settings(true, 120U, 300U)) ==
         SettingsResult::save_failed);
  assert(controller.snapshot().settings == settings(true, 120U, 300U));
  controller.tick(120000U);
  assert(controller.snapshot().state == ScreenPowerState::dimmed);
}

void test_sleep_now_holds_until_next_activity() {
  FakeHost host;
  auto controller = started(host);
  assert(controller.apply_settings(settings(false, 60U, 180U)) ==
         SettingsResult::saved);
  // 버튼을 누르기 전 마지막 tick은 무입력 시간이 길었다.
  controller.tick(5000U);
  controller.sleep_now();
  assert(controller.snapshot().state == ScreenPowerState::off);
  assert(controller.snapshot().forced_off);
  // 버튼 press 직후의 짧은 무입력 시간은 깨우는 입력으로 보지 않는다.
  controller.tick(120U);
  controller.tick(3000U);
  assert(controller.snapshot().state == ScreenPowerState::off);
  controller.tick(40U);
  const auto snapshot = controller.snapshot();
  assert(snapshot.state == ScreenPowerState::awake);
  assert(!snapshot.forced_off);
  assert(host.modes.back() == BacklightMode::normal);
}

void test_remaining_seconds_round_up() {
  FakeHost host;
  auto controller = started(host);
  controller.tick(10500U);
  auto snapshot = controller.snapshot();
  assert(snapshot.seconds_until_dim == 50U);
  assert(snapshot.seconds_until_off == 170U);
  controller.tick(60000U);
  snapshot = controller.snapshot();
  assert(snapshot.state == ScreenPowerState::dimmed);
  assert(snapshot.seconds_until_dim == 0U);
  assert(snapshot.seconds_until_off == 120U);
  controller.tick(180000U);
  assert(controller.snapshot().seconds_until_off == 0U);
}

void test_backlight_failure_is_reported() {
  FakeHost host;
  host.backlight_ok = false;
  auto controller = started(host);
  assert(controller.snapshot().backlight_error);
  host.backlight_ok = true;
  controller.tick(60000U);
  assert(!controller.snapshot().backlight_error);
}

/** 무선과 MCU sleep port를 기록하는 host다. sleep은 깨어난 뒤 입력 활동을 기록한다고 가정한다. */
struct FullHost {
  FakeHost base;
  std::vector<bool> radio_requests;
  bool radio_ok = true;
  bool radio_suspended = false;
  bool can_sleep = true;
  bool sleep_ok = true;
  unsigned can_sleep_checks = 0U;
  unsigned sleeps = 0U;
  // sleep 중 호출된 무선 상태를 기록해 무선을 먼저 껐는지 확인한다.
  bool radio_off_during_sleep = false;
};

bool set_radio(void* context, bool suspended) noexcept {
  auto& host = *static_cast<FullHost*>(context);
  host.radio_requests.push_back(suspended);
  if (host.radio_ok) {
    host.radio_suspended = suspended;
  }
  return host.radio_ok;
}

bool can_sleep(void* context) noexcept {
  auto& host = *static_cast<FullHost*>(context);
  ++host.can_sleep_checks;
  return host.can_sleep;
}

bool sleep_until_wake(void* context) noexcept {
  auto& host = *static_cast<FullHost*>(context);
  ++host.sleeps;
  host.radio_off_during_sleep = host.radio_suspended;
  return host.sleep_ok;
}

ScreenPowerController started_full(FullHost& host, bool with_radio = true) {
  hmi::power::PowerSavingPorts ports;
  ports.backlight = {&host.base, &set_mode};
  ports.store = {&host.base, &load, &save};
  if (with_radio) {
    ports.radio = {&host, &set_radio};
  }
  ports.mcu_sleep = {&host, &can_sleep, &sleep_until_wake};
  ScreenPowerController controller;
  assert(controller.begin(ports));
  return controller;
}

ScreenPowerSettings power_settings(bool wifi_off, bool mcu, std::uint16_t mcu_after) {
  ScreenPowerSettings value;
  value.wifi_off_when_screen_off = wifi_off;
  value.mcu_sleep_enabled = mcu;
  value.mcu_sleep_after_seconds = mcu_after;
  return value;
}

void test_new_settings_default_off_and_validate() {
  const ScreenPowerSettings defaults{};
  assert(!defaults.wifi_off_when_screen_off);
  assert(!defaults.mcu_sleep_enabled);
  assert(defaults.mcu_sleep_after_seconds == 30U);
  assert(hmi::power::is_valid(defaults));
  for (const std::uint16_t after : hmi::power::kMcuSleepPresetSeconds) {
    assert(hmi::power::is_valid(power_settings(true, true, after)));
  }
  assert(!hmi::power::is_valid(power_settings(false, true, 45U)));
  assert(!hmi::power::is_valid(power_settings(false, true, 0U)));

  // 새 항목이 잘못된 저장값은 쓰지 않고 기본값으로 시작한다.
  FakeHost stored;
  stored.has_stored = true;
  stored.stored = power_settings(true, true, 45U);
  assert(started(stored).snapshot().settings == ScreenPowerSettings{});
  stored.stored = power_settings(true, true, 300U);
  assert(started(stored).snapshot().settings == power_settings(true, true, 300U));

  // 무선·MCU port가 없는 host는 지원하지 않음을 보고하고 남은 MCU 시간도 0이다.
  FakeHost plain;
  auto controller = started(plain);
  assert(controller.apply_settings(power_settings(true, true, 10U)) ==
         SettingsResult::saved);
  controller.tick(1000000U);
  const auto snapshot = controller.snapshot();
  assert(!snapshot.radio_supported && !snapshot.mcu_sleep_supported);
  assert(!snapshot.radio_suspended && snapshot.seconds_until_mcu_sleep == 0U);

  // 일부만 채운 port는 없는 것으로 본다.
  FullHost partial;
  hmi::power::PowerSavingPorts ports;
  ports.backlight = {&partial.base, &set_mode};
  ports.store = {&partial.base, &load, &save};
  ports.mcu_sleep = {&partial, &can_sleep, nullptr};
  ScreenPowerController half;
  assert(half.begin(ports));
  assert(!half.snapshot().mcu_sleep_supported && !half.snapshot().radio_supported);
}

void test_wifi_turns_off_with_screen_and_returns_on_wake() {
  FullHost host;
  auto controller = started_full(host);
  controller.tick(200000U);
  // Wi-Fi 끄기를 쓰지 않으면 화면이 꺼져도 무선을 건드리지 않는다.
  assert(controller.snapshot().state == ScreenPowerState::off);
  assert(host.radio_requests.empty());
  controller.tick(10U);
  assert(controller.apply_settings(power_settings(true, false, 30U)) ==
         SettingsResult::saved);
  controller.tick(179999U);
  assert(host.radio_requests.empty());
  controller.tick(180000U);
  assert(controller.snapshot().radio_suspended);
  assert(host.radio_requests == std::vector<bool>({true}));
  controller.tick(181000U);
  assert(host.radio_requests.size() == 1U);
  // 깨우면 같은 tick에 무선을 다시 켠다.
  controller.tick(5U);
  assert(controller.snapshot().state == ScreenPowerState::awake);
  assert(!controller.snapshot().radio_suspended);
  assert(host.radio_requests == std::vector<bool>({true, false}));
}

void test_radio_request_retries_after_interval() {
  FullHost host;
  auto controller = started_full(host);
  assert(controller.apply_settings(power_settings(true, false, 30U)) ==
         SettingsResult::saved);
  host.radio_ok = false;
  controller.tick(180000U);
  assert(host.radio_requests.size() == 1U);
  assert(!controller.snapshot().radio_suspended);
  // 실패한 요청은 무입력 시간이 1초 늘 때까지 다시 보내지 않는다.
  controller.tick(180500U);
  assert(host.radio_requests.size() == 1U);
  host.radio_ok = true;
  controller.tick(181000U);
  assert(host.radio_requests.size() == 2U);
  assert(controller.snapshot().radio_suspended);
}

void test_mcu_sleeps_after_delay_with_radio_off_then_wakes_next_tick() {
  FullHost host;
  auto controller = started_full(host);
  assert(controller.apply_settings(power_settings(false, true, 30U)) ==
         SettingsResult::saved);
  controller.tick(0U);
  // 화면이 꺼지기까지 180초와 MCU 절전까지 30초를 더한 남은 시간을 보인다.
  assert(controller.snapshot().seconds_until_mcu_sleep == 210U);
  controller.tick(180000U);
  auto snapshot = controller.snapshot();
  assert(snapshot.state == ScreenPowerState::off);
  // Wi-Fi 끄기를 쓰지 않으면 화면이 꺼질 때는 무선을 유지한다.
  assert(!snapshot.radio_suspended && host.radio_requests.empty());
  assert(snapshot.seconds_until_mcu_sleep == 30U);
  controller.tick(209999U);
  assert(host.sleeps == 0U);
  const std::uint32_t revision = controller.snapshot().revision;
  controller.tick(210000U);
  assert(host.sleeps == 1U);
  assert(host.radio_off_during_sleep);
  snapshot = controller.snapshot();
  assert(snapshot.mcu_sleep_count == 1U && snapshot.revision > revision);
  // 깨어난 tick에는 화면 상태를 바꾸지 않는다.
  assert(snapshot.state == ScreenPowerState::off);
  assert(host.base.modes.back() == BacklightMode::off);
  // 다음 tick은 입력으로 보고 깨우며, MCU 절전 때문에 끈 무선도 다시 켠다.
  controller.tick(30U);
  snapshot = controller.snapshot();
  assert(snapshot.state == ScreenPowerState::awake);
  assert(host.base.modes.back() == BacklightMode::normal);
  assert(!snapshot.radio_suspended);
  assert(host.radio_requests == std::vector<bool>({true, false}));
  assert(host.sleeps == 1U);
}

void test_mcu_sleep_waits_while_blocked_or_radio_busy() {
  FullHost host;
  auto controller = started_full(host);
  assert(controller.apply_settings(power_settings(false, true, 10U)) ==
         SettingsResult::saved);
  host.can_sleep = false;
  controller.tick(190000U);
  assert(host.sleeps == 0U && controller.snapshot().mcu_sleep_blocked);
  // 다른 작업 때문에 미룬 동안에는 무선을 끄지 않는다.
  assert(host.radio_requests.empty());
  host.can_sleep = true;
  host.radio_ok = false;
  controller.tick(191000U);
  assert(host.sleeps == 0U && controller.snapshot().mcu_sleep_blocked);
  host.radio_ok = true;
  controller.tick(192000U);
  assert(host.sleeps == 1U);
  assert(!controller.snapshot().mcu_sleep_blocked);

  // 무선 port가 없는 host는 무선 없이 바로 재운다.
  FullHost no_radio;
  auto plain = started_full(no_radio, false);
  assert(plain.apply_settings(power_settings(true, true, 10U)) ==
         SettingsResult::saved);
  plain.tick(190000U);
  assert(no_radio.sleeps == 1U && no_radio.radio_requests.empty());
}

void test_mcu_sleep_failure_waits_for_activity() {
  FullHost host;
  host.sleep_ok = false;
  auto controller = started_full(host);
  assert(controller.apply_settings(power_settings(false, true, 10U)) ==
         SettingsResult::saved);
  controller.tick(190000U);
  assert(host.sleeps == 1U && controller.snapshot().mcu_sleep_failed);
  assert(host.radio_off_during_sleep && !controller.snapshot().radio_suspended);
  controller.tick(200000U);
  controller.tick(300000U);
  assert(host.sleeps == 1U);
  assert(controller.snapshot().state == ScreenPowerState::off);
  // 새 입력 뒤 다시 꺼지면 한 번 더 시도하고, 성공하면 실패 표시를 지운다.
  host.sleep_ok = true;
  controller.tick(10U);
  controller.tick(190000U);
  assert(host.sleeps == 2U);
  assert(!controller.snapshot().mcu_sleep_failed);
  assert(controller.snapshot().mcu_sleep_count == 1U);
}

void test_sleep_now_counts_mcu_delay_from_button() {
  FullHost host;
  auto controller = started_full(host);
  assert(controller.apply_settings(power_settings(true, true, 10U)) ==
         SettingsResult::saved);
  controller.tick(5000U);
  controller.sleep_now();
  controller.tick(100U);
  auto snapshot = controller.snapshot();
  assert(snapshot.state == ScreenPowerState::off && snapshot.radio_suspended);
  assert(snapshot.seconds_until_mcu_sleep == 10U);
  controller.tick(9999U);
  assert(host.sleeps == 0U);
  controller.tick(10000U);
  assert(host.sleeps == 1U);
  controller.tick(20U);
  snapshot = controller.snapshot();
  assert(snapshot.state == ScreenPowerState::awake && !snapshot.forced_off);
  assert(!snapshot.radio_suspended);
}

void test_step_preset_moves_within_list() {
  const auto* dim = kDimPresetSeconds.data();
  const std::size_t dim_count = kDimPresetSeconds.size();
  assert(hmi::power::step_preset(dim, dim_count, 60U, 1) == 120U);
  assert(hmi::power::step_preset(dim, dim_count, 60U, -1) == 30U);
  assert(hmi::power::step_preset(dim, dim_count, 15U, -1) == 15U);
  assert(hmi::power::step_preset(dim, dim_count, 600U, 1) == 600U);
  assert(hmi::power::step_preset(dim, dim_count, 45U, 1) == 60U);
  assert(hmi::power::step_preset(dim, dim_count, 9999U, -1) == 600U);
  assert(hmi::power::step_preset(kOffPresetSeconds.data(),
                                 kOffPresetSeconds.size(), 180U, 1) == 300U);
  assert(hmi::power::step_preset(nullptr, 0U, 77U, 1) == 77U);
}

}  // namespace

int main() {
  test_begin_uses_defaults_or_valid_stored_settings();
  test_inactivity_dims_then_turns_off_and_activity_wakes();
  test_disabled_keeps_screen_awake();
  test_apply_settings_validates_and_reports_save_failure();
  test_sleep_now_holds_until_next_activity();
  test_remaining_seconds_round_up();
  test_backlight_failure_is_reported();
  test_new_settings_default_off_and_validate();
  test_wifi_turns_off_with_screen_and_returns_on_wake();
  test_radio_request_retries_after_interval();
  test_mcu_sleeps_after_delay_with_radio_off_then_wakes_next_tick();
  test_mcu_sleep_waits_while_blocked_or_radio_busy();
  test_mcu_sleep_failure_waits_for_activity();
  test_sleep_now_counts_mcu_delay_from_button();
  test_step_preset_moves_within_list();
  return 0;
}
