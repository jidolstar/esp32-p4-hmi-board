#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace hmi::power {

/** 백라이트 출력 상태다. `normal`은 사용자가 저장한 밝기를 그대로 낸다. */
enum class BacklightMode : std::uint8_t { normal, dimmed, off };

enum class ScreenPowerState : std::uint8_t { awake, dimmed, off };

// 화면에서 고를 수 있는 시간(초)이다. 어둡게 되는 시간은 꺼지는 시간보다 짧아야 한다.
inline constexpr std::array<std::uint16_t, 6U> kDimPresetSeconds = {
    15U, 30U, 60U, 120U, 300U, 600U};
inline constexpr std::array<std::uint16_t, 6U> kOffPresetSeconds = {
    30U, 60U, 180U, 300U, 600U, 1800U};
// 화면이 꺼진 뒤 MCU를 재우기까지 기다리는 시간(초)이다.
inline constexpr std::array<std::uint16_t, 5U> kMcuSleepPresetSeconds = {
    10U, 30U, 60U, 300U, 600U};
// 무선을 끄거나 켜지 못하면 무입력 시간이 이만큼 늘 때마다 다시 시도한다.
inline constexpr std::uint32_t kRadioRetryIntervalMs = 1000U;

struct ScreenPowerSettings {
  bool enabled = true;
  // 화면이 꺼져 있는 동안 STA 연결을 끊고 무선을 끈다.
  bool wifi_off_when_screen_off = false;
  // 화면이 꺼진 뒤 `mcu_sleep_after_seconds`가 지나면 MCU를 다음 입력까지 재운다.
  bool mcu_sleep_enabled = false;
  std::uint16_t dim_after_seconds = 60U;
  std::uint16_t off_after_seconds = 180U;
  std::uint16_t mcu_sleep_after_seconds = 30U;

  [[nodiscard]] bool operator==(const ScreenPowerSettings& other) const noexcept {
    return enabled == other.enabled &&
           wifi_off_when_screen_off == other.wifi_off_when_screen_off &&
           mcu_sleep_enabled == other.mcu_sleep_enabled &&
           dim_after_seconds == other.dim_after_seconds &&
           off_after_seconds == other.off_after_seconds &&
           mcu_sleep_after_seconds == other.mcu_sleep_after_seconds;
  }
};

// 세 시간이 각 preset에 있고 어둡게 < 끄기일 때만 유효하다.
[[nodiscard]] bool is_valid(const ScreenPowerSettings& settings) noexcept;

/**
 * preset 목록에서 현재 값의 다음(direction > 0) 또는 이전(direction < 0) 값을 반환한다.
 * 끝에서는 그대로 두고, 목록에 없는 값은 그보다 크거나 같은 가장 가까운 preset으로 맞춘다.
 */
[[nodiscard]] std::uint16_t step_preset(const std::uint16_t* presets,
                                        std::size_t count,
                                        std::uint16_t current,
                                        int direction) noexcept;

/** host가 백라이트 출력을 바꾸는 계약이다. 저장된 사용자 밝기는 바꾸지 않아야 한다. */
struct BacklightModePort {
  void* context = nullptr;
  bool (*set_mode)(void* context, BacklightMode mode) noexcept = nullptr;

  [[nodiscard]] bool valid() const noexcept { return set_mode != nullptr; }
};

/** 절전 설정을 재부팅 뒤에도 유지하는 저장소 계약이다. */
struct ScreenPowerSettingsStore {
  void* context = nullptr;
  // 저장값이 없으면 false를 반환한다.
  bool (*load)(void* context, ScreenPowerSettings& settings) noexcept = nullptr;
  bool (*save)(void* context, const ScreenPowerSettings& settings) noexcept = nullptr;

  [[nodiscard]] bool valid() const noexcept {
    return load != nullptr && save != nullptr;
  }
};

/**
 * 화면이 꺼진 동안 무선을 멈추는 계약이다.
 *
 * `suspended`가 true이면 연결을 끊고 무선을 끈다. false이면 무선을 켜고 꺼지기 전에 연결돼
 * 있던 AP에 다시 연결한다. 이미 그 상태이면 true다. 검색·연결 중이거나 AP 진단 중이라 지금
 * 바꿀 수 없으면 false를 반환하고, controller가 `kRadioRetryIntervalMs`마다 다시 요청한다.
 */
struct RadioPowerPort {
  void* context = nullptr;
  bool (*set_suspended)(void* context, bool suspended) noexcept = nullptr;

  [[nodiscard]] bool valid() const noexcept { return set_suspended != nullptr; }
};

/**
 * MCU를 다음 입력까지 재우는 계약이다.
 *
 * `can_sleep`은 USB 전송, 소리 재생, 카메라처럼 sleep으로 끊기면 안 되는 작업이 있으면 false다.
 * `sleep_until_wake`는 깨어날 때까지 반환하지 않으며, 깨어난 뒤에는 host 입력 활동을 기록해
 * 다음 `tick`의 무입력 시간이 다시 0부터 세어지게 해야 한다. 재우지 못했으면 즉시 false다.
 * 화면 백라이트와 무선은 호출 전에 controller가 이미 꺼 둔다.
 */
struct McuSleepPort {
  void* context = nullptr;
  bool (*can_sleep)(void* context) noexcept = nullptr;
  bool (*sleep_until_wake)(void* context) noexcept = nullptr;

  [[nodiscard]] bool valid() const noexcept {
    return can_sleep != nullptr && sleep_until_wake != nullptr;
  }
};

/** controller가 쓰는 port 묶음이다. 무선·MCU sleep port가 없으면 그 host는 해당 기능이 없다. */
struct PowerSavingPorts {
  BacklightModePort backlight{};
  ScreenPowerSettingsStore store{};
  RadioPowerPort radio{};
  McuSleepPort mcu_sleep{};
};

enum class SettingsResult : std::uint8_t { saved, unchanged, invalid, save_failed };

struct ScreenPowerSnapshot {
  ScreenPowerState state = ScreenPowerState::awake;
  ScreenPowerSettings settings{};
  // `sleep_now`로 다음 활동까지 강제로 끈 상태다.
  bool forced_off = false;
  bool backlight_error = false;
  // host가 무선 정지와 MCU sleep port를 제공했는지다.
  bool radio_supported = false;
  bool mcu_sleep_supported = false;
  // 절전 정책이 무선을 끈 상태다.
  bool radio_suspended = false;
  // MCU를 재울 시점에 다른 작업이나 무선 정지 실패로 미뤘다. 다음 MCU 절전이 성공하면 지운다.
  bool mcu_sleep_blocked = false;
  // MCU를 재우지 못했다. 다음 성공이나 설정 변경까지 유지한다.
  bool mcu_sleep_failed = false;
  // 저장소에 유효한 설정이 있다(`begin`에서 읽었거나 `apply_settings`가 저장했다). false면 기본값으로
  // 시작한 첫 부팅이다. 제품 앱은 이 값으로 저장값이 없을 때의 제품 기본값을 한 번 적용할 수 있다.
  bool has_saved_settings = false;
  // 절전이 꺼져 있거나 이미 해당 단계를 지났으면 0이다.
  std::uint32_t seconds_until_dim = 0U;
  std::uint32_t seconds_until_off = 0U;
  // MCU 절전을 쓰지 않거나, 화면이 자동으로 꺼지지 않거나, 이미 시점을 지났으면 0이다.
  std::uint32_t seconds_until_mcu_sleep = 0U;
  // 부팅 뒤 MCU가 잠들었다 깨어난 횟수다.
  std::uint32_t mcu_sleep_count = 0U;
  // 상태, 설정 또는 오류가 바뀔 때마다 증가한다. 남은 시간 변화는 포함하지 않는다.
  std::uint32_t revision = 0U;
};

/**
 * 무입력 시간에 따라 화면을 깨어 있음·어둡게·꺼짐으로 바꾸고, 화면이 꺼진 동안 무선 정지와
 * MCU sleep을 요청하는 공통 절전 정책이다.
 *
 * host가 LVGL 무입력 시간으로 `tick`을 호출하고, 무입력 시간이 줄어들면 새 입력으로 보고
 * 깨운다. MCU가 깨어난 tick에는 상태를 바꾸지 않고 다음 tick을 입력으로 처리해, 그 사이 host의
 * 입력 처리가 아직 켜진 첫 터치 guard로 들어가게 한다. 백라이트, 저장, 무선, MCU sleep은 port로만
 * 접근하며 task, heap, LVGL을 알지 않는다. port context는 controller보다 오래 살아야 하고 모든
 * 호출은 UI loop에서만 한다.
 */
class ScreenPowerController {
 public:
  // 저장된 설정을 읽고(없거나 잘못되면 기본값) 백라이트를 정상 밝기로 맞춘다.
  [[nodiscard]] bool begin(const PowerSavingPorts& ports) noexcept;
  // 무선·MCU sleep이 없는 host용이다.
  [[nodiscard]] bool begin(const BacklightModePort& backlight,
                           const ScreenPowerSettingsStore& store) noexcept;
  // MCU sleep을 요청하면 깨어날 때까지 반환하지 않는다.
  void tick(std::uint32_t inactive_ms) noexcept;
  // 유효한 설정을 즉시 적용하고 저장한다. 저장에 실패해도 이번 실행에는 적용한다.
  [[nodiscard]] SettingsResult apply_settings(
      const ScreenPowerSettings& settings) noexcept;
  // 다음 입력이 있을 때까지 화면을 끈다. 절전 사용 여부와 무관하게 동작한다.
  void sleep_now() noexcept;
  [[nodiscard]] ScreenPowerSnapshot snapshot() const noexcept;
  [[nodiscard]] bool ready() const noexcept { return initialized_; }

 private:
  void set_state(ScreenPowerState state) noexcept;
  void update_radio(std::uint32_t inactive_ms) noexcept;
  void service_mcu_sleep(std::uint32_t inactive_ms) noexcept;
  void set_mcu_blocked(bool blocked) noexcept;

  BacklightModePort backlight_{};
  ScreenPowerSettingsStore store_{};
  RadioPowerPort radio_{};
  McuSleepPort mcu_{};
  ScreenPowerSettings settings_{};
  ScreenPowerState state_ = ScreenPowerState::awake;
  bool initialized_ = false;
  bool has_saved_settings_ = false;
  bool forced_off_ = false;
  bool backlight_error_ = false;
  bool radio_suspended_ = false;
  // MCU sleep 직전에 Wi-Fi 설정과 관계없이 무선을 꺼 둔다.
  bool radio_hold_for_sleep_ = false;
  bool radio_retry_pending_ = false;
  bool radio_retry_want_ = false;
  // MCU가 깨어난 다음 tick을 입력으로 처리한다.
  bool wake_pending_ = false;
  bool off_since_valid_ = false;
  // 재우기에 실패하면 다음 활동까지 다시 시도하지 않는다.
  bool mcu_attempted_ = false;
  bool mcu_blocked_ = false;
  bool mcu_failed_ = false;
  std::uint32_t last_inactive_ms_ = 0U;
  // 화면이 꺼진 시점의 무입력 시간이다. MCU 절전까지 남은 시간을 여기서부터 센다.
  std::uint32_t off_since_ms_ = 0U;
  std::uint32_t radio_attempt_ms_ = 0U;
  std::uint32_t mcu_sleep_count_ = 0U;
  std::uint32_t revision_ = 0U;
};

static_assert(sizeof(ScreenPowerSettings) <= 10U,
              "절전 설정은 저장소에 그대로 복사하는 작은 값이어야 한다");
// 무선·MCU 상태 5개 bool과 남은 시간·횟수 2개 u32를 더해 24 byte에서 늘렸다.
static_assert(sizeof(ScreenPowerSnapshot) <= 40U,
              "절전 snapshot은 작은 값 복사로 유지해야 한다");
// port 4개(함수 포인터 6개와 context 4개)를 보관하므로 64 byte에서 늘렸다. heap은 쓰지 않는다.
static_assert(sizeof(ScreenPowerController) <= 128U,
              "절전 controller는 port와 작은 상태만 보관해야 한다");

}  // namespace hmi::power
