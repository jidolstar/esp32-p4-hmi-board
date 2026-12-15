#include "hmi/power/screen_power_controller.hpp"

namespace hmi::power {
namespace {

constexpr std::uint32_t kMillisecondsPerSecond = 1000U;

bool contains(const std::uint16_t* presets, std::size_t count,
              std::uint16_t value) noexcept {
  for (std::size_t index = 0U; index < count; ++index) {
    if (presets[index] == value) {
      return true;
    }
  }
  return false;
}

std::uint32_t to_ms(std::uint16_t seconds) noexcept {
  return static_cast<std::uint32_t>(seconds) * kMillisecondsPerSecond;
}

// 남은 시간은 올림으로 계산해 "0초 남음"이 실제 전환보다 먼저 보이지 않게 한다.
std::uint32_t seconds_until(std::uint32_t threshold_ms,
                            std::uint32_t inactive_ms) noexcept {
  if (inactive_ms >= threshold_ms) {
    return 0U;
  }
  return (threshold_ms - inactive_ms + kMillisecondsPerSecond - 1U) /
         kMillisecondsPerSecond;
}

BacklightMode mode_for(ScreenPowerState state) noexcept {
  switch (state) {
    case ScreenPowerState::awake:
      return BacklightMode::normal;
    case ScreenPowerState::dimmed:
      return BacklightMode::dimmed;
    case ScreenPowerState::off:
      return BacklightMode::off;
  }
  return BacklightMode::normal;
}

}  // namespace

bool is_valid(const ScreenPowerSettings& settings) noexcept {
  return contains(kDimPresetSeconds.data(), kDimPresetSeconds.size(),
                  settings.dim_after_seconds) &&
         contains(kOffPresetSeconds.data(), kOffPresetSeconds.size(),
                  settings.off_after_seconds) &&
         contains(kMcuSleepPresetSeconds.data(), kMcuSleepPresetSeconds.size(),
                  settings.mcu_sleep_after_seconds) &&
         settings.dim_after_seconds < settings.off_after_seconds;
}

std::uint16_t step_preset(const std::uint16_t* presets, std::size_t count,
                          std::uint16_t current, int direction) noexcept {
  if (presets == nullptr || count == 0U) {
    return current;
  }
  std::size_t index = 0U;
  while (index + 1U < count && presets[index] < current) {
    ++index;
  }
  if (presets[index] != current) {
    // 목록에 없는 값은 이동하지 않고 가장 가까운 큰 preset으로 맞춘다.
    return presets[index];
  }
  if (direction > 0 && index + 1U < count) {
    return presets[index + 1U];
  }
  if (direction < 0 && index > 0U) {
    return presets[index - 1U];
  }
  return current;
}

bool ScreenPowerController::begin(const PowerSavingPorts& ports) noexcept {
  *this = ScreenPowerController{};
  if (!ports.backlight.valid() || !ports.store.valid()) {
    return false;
  }
  backlight_ = ports.backlight;
  store_ = ports.store;
  // 무선과 MCU sleep은 선택 기능이다. 일부만 채운 port는 없는 것으로 본다.
  if (ports.radio.valid()) {
    radio_ = ports.radio;
  }
  if (ports.mcu_sleep.valid()) {
    mcu_ = ports.mcu_sleep;
  }
  ScreenPowerSettings loaded{};
  has_saved_settings_ = false;
  if (store_.load(store_.context, loaded) && is_valid(loaded)) {
    settings_ = loaded;
    has_saved_settings_ = true;
  }
  initialized_ = true;
  // 이전 실행이 어둡거나 꺼진 채 끝났어도 시작은 항상 정상 밝기다.
  backlight_error_ = !backlight_.set_mode(backlight_.context, BacklightMode::normal);
  ++revision_;
  return true;
}

bool ScreenPowerController::begin(const BacklightModePort& backlight,
                                  const ScreenPowerSettingsStore& store) noexcept {
  PowerSavingPorts ports;
  ports.backlight = backlight;
  ports.store = store;
  return begin(ports);
}

void ScreenPowerController::tick(std::uint32_t inactive_ms) noexcept {
  if (!initialized_) {
    return;
  }
  // LVGL 무입력 시간은 press마다 0으로 돌아가므로 줄어들면 새 입력이 있었던 것이다.
  // MCU가 깨어난 다음 tick도 입력으로 본다.
  const bool activity = wake_pending_ || inactive_ms < last_inactive_ms_;
  wake_pending_ = false;
  last_inactive_ms_ = inactive_ms;
  if (activity) {
    if (forced_off_) {
      forced_off_ = false;
      ++revision_;
    }
    mcu_attempted_ = false;
  }

  ScreenPowerState target = ScreenPowerState::awake;
  if (forced_off_) {
    target = ScreenPowerState::off;
  } else if (settings_.enabled) {
    if (inactive_ms >= to_ms(settings_.off_after_seconds)) {
      target = ScreenPowerState::off;
    } else if (inactive_ms >= to_ms(settings_.dim_after_seconds)) {
      target = ScreenPowerState::dimmed;
    }
  }
  if (target == ScreenPowerState::off && state_ != ScreenPowerState::off) {
    // 자동으로 꺼지는 순간은 무입력 시간이 끄기 시간에 닿은 때다. tick 간격이 길어도 늦게 세지 않는다.
    off_since_ms_ = to_ms(settings_.off_after_seconds);
    off_since_valid_ = true;
  } else if (target != ScreenPowerState::off) {
    off_since_valid_ = false;
    radio_hold_for_sleep_ = false;
  }
  set_state(target);
  update_radio(inactive_ms);
  service_mcu_sleep(inactive_ms);
}

SettingsResult ScreenPowerController::apply_settings(
    const ScreenPowerSettings& settings) noexcept {
  if (!initialized_ || !is_valid(settings)) {
    return SettingsResult::invalid;
  }
  if (settings == settings_) {
    return SettingsResult::unchanged;
  }
  settings_ = settings;
  // 새 설정에서는 이전 MCU 절전 실패·보류 이유를 다시 판단한다.
  mcu_blocked_ = false;
  mcu_failed_ = false;
  ++revision_;
  // 설정을 바꾸는 중에는 사용자가 화면을 보고 있으므로 다음 tick에서 무입력 시간을 다시 센다.
  if (!store_.save(store_.context, settings_)) {
    return SettingsResult::save_failed;
  }
  has_saved_settings_ = true;
  return SettingsResult::saved;
}

void ScreenPowerController::sleep_now() noexcept {
  if (!initialized_) {
    return;
  }
  forced_off_ = true;
  // 이 요청을 만든 버튼 press가 다음 tick에서 새 입력으로 보이지 않도록 기준을 지운다.
  last_inactive_ms_ = 0U;
  // 버튼을 누른 순간이 무입력 0이므로 MCU 절전까지 남은 시간도 여기서부터 센다.
  off_since_ms_ = 0U;
  off_since_valid_ = true;
  ++revision_;
  set_state(ScreenPowerState::off);
}

ScreenPowerSnapshot ScreenPowerController::snapshot() const noexcept {
  ScreenPowerSnapshot value{};
  value.state = state_;
  value.settings = settings_;
  value.forced_off = forced_off_;
  value.backlight_error = backlight_error_;
  value.radio_supported = radio_.valid();
  value.mcu_sleep_supported = mcu_.valid();
  value.radio_suspended = radio_suspended_;
  value.mcu_sleep_blocked = mcu_blocked_;
  value.mcu_sleep_failed = mcu_failed_;
  value.mcu_sleep_count = mcu_sleep_count_;
  value.has_saved_settings = has_saved_settings_;
  value.revision = revision_;
  const bool auto_off = settings_.enabled && !forced_off_;
  if (auto_off) {
    if (state_ == ScreenPowerState::awake) {
      value.seconds_until_dim =
          seconds_until(to_ms(settings_.dim_after_seconds), last_inactive_ms_);
    }
    if (state_ != ScreenPowerState::off) {
      value.seconds_until_off =
          seconds_until(to_ms(settings_.off_after_seconds), last_inactive_ms_);
    }
  }
  if (mcu_.valid() && settings_.mcu_sleep_enabled) {
    const std::uint32_t after_ms = to_ms(settings_.mcu_sleep_after_seconds);
    if (state_ == ScreenPowerState::off && off_since_valid_) {
      value.seconds_until_mcu_sleep =
          seconds_until(off_since_ms_ + after_ms, last_inactive_ms_);
    } else if (auto_off) {
      value.seconds_until_mcu_sleep = seconds_until(
          to_ms(settings_.off_after_seconds) + after_ms, last_inactive_ms_);
    }
  }
  return value;
}

void ScreenPowerController::set_state(ScreenPowerState state) noexcept {
  if (state == state_) {
    return;
  }
  state_ = state;
  backlight_error_ = !backlight_.set_mode(backlight_.context, mode_for(state));
  ++revision_;
}

void ScreenPowerController::update_radio(std::uint32_t inactive_ms) noexcept {
  if (!radio_.valid()) {
    return;
  }
  const bool want = state_ == ScreenPowerState::off &&
                    (settings_.wifi_off_when_screen_off || radio_hold_for_sleep_);
  if (want == radio_suspended_) {
    radio_retry_pending_ = false;
    return;
  }
  // 같은 요청이 방금 실패했으면 driver를 매 tick 호출하지 않는다. 새 입력으로 무입력 시간이
  // 줄어들면 바로 다시 시도한다.
  if (radio_retry_pending_ && radio_retry_want_ == want &&
      inactive_ms >= radio_attempt_ms_ &&
      inactive_ms - radio_attempt_ms_ < kRadioRetryIntervalMs) {
    return;
  }
  if (radio_.set_suspended(radio_.context, want)) {
    radio_suspended_ = want;
    radio_retry_pending_ = false;
    ++revision_;
    return;
  }
  radio_retry_pending_ = true;
  radio_retry_want_ = want;
  radio_attempt_ms_ = inactive_ms;
}

void ScreenPowerController::service_mcu_sleep(std::uint32_t inactive_ms) noexcept {
  if (!mcu_.valid() || !settings_.mcu_sleep_enabled ||
      state_ != ScreenPowerState::off || !off_since_valid_ || mcu_attempted_ ||
      inactive_ms < off_since_ms_ ||
      inactive_ms - off_since_ms_ < to_ms(settings_.mcu_sleep_after_seconds)) {
    return;
  }
  if (!mcu_.can_sleep(mcu_.context)) {
    set_mcu_blocked(true);
    return;
  }
  // MCU가 자는 동안 무선 coprocessor가 host를 깨울 수 없으므로 무선을 먼저 끈다.
  if (radio_.valid()) {
    radio_hold_for_sleep_ = true;
    update_radio(inactive_ms);
    if (!radio_suspended_) {
      set_mcu_blocked(true);
      return;
    }
  }
  mcu_attempted_ = true;
  if (!mcu_.sleep_until_wake(mcu_.context)) {
    // MCU 절전에만 필요했던 무선 정지를 풀고 화면 꺼짐 설정을 다시 적용한다.
    radio_hold_for_sleep_ = false;
    update_radio(inactive_ms);
    if (!mcu_failed_) {
      mcu_failed_ = true;
      ++revision_;
    }
    return;
  }
  ++mcu_sleep_count_;
  mcu_failed_ = false;
  mcu_blocked_ = false;
  // 깨어난 tick에는 화면 상태를 바꾸지 않는다. 다음 loop의 입력 읽기가 아직 켜진 첫 터치
  // guard로 들어가야 깨우는 터치가 버튼을 누르지 않는다.
  wake_pending_ = true;
  ++revision_;
}

void ScreenPowerController::set_mcu_blocked(bool blocked) noexcept {
  if (mcu_blocked_ != blocked) {
    mcu_blocked_ = blocked;
    ++revision_;
  }
}

}  // namespace hmi::power
