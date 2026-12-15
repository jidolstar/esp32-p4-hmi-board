#pragma once

#include <cstdint>

#include "generated/text_catalog.hpp"
#include "hmi/power/screen_power_controller.hpp"

namespace hmi::samples::suite::power_saving {

/**
 * 어둡게 시간을 preset 한 단계 바꾼다. 끄기 시간보다 같거나 길어지면 끄기 시간을 새 어둡게
 * 시간보다 긴 가장 가까운 preset으로 함께 올린다. 바꿀 수 없으면 false이고 값은 그대로다.
 */
bool adjust_dim(hmi::power::ScreenPowerSettings& settings, int direction) noexcept;

/**
 * 끄기 시간을 preset 한 단계 바꾼다. 어둡게 시간이 같거나 길어지면 어둡게 시간을 새 끄기
 * 시간보다 짧은 가장 가까운 preset으로 함께 내린다. 바꿀 수 없으면 false이고 값은 그대로다.
 */
bool adjust_off(hmi::power::ScreenPowerSettings& settings, int direction) noexcept;

/** 시간을 `n초` 또는 `n분` 문구와 숫자로 나눈다. */
struct DurationText {
  generated::TextId id = generated::TextId::count;
  std::uint32_t count = 0U;
};

// 60초 미만은 초, 나머지는 분으로 표시한다. preset의 1분 이상 값은 모두 분 단위로 나누어진다.
[[nodiscard]] DurationText duration_text(std::uint16_t seconds) noexcept;

// controller가 없으면 사용할 수 없음 문구를 반환한다.
[[nodiscard]] generated::TextId state_text(
    bool available, hmi::power::ScreenPowerState state) noexcept;

/** 화면이 꺼진 뒤 MCU 절전까지 시간을 preset 한 단계 바꾼다. 바꿀 수 없으면 false다. */
bool adjust_mcu_after(hmi::power::ScreenPowerSettings& settings, int direction) noexcept;

// 무선 port가 없으면 제어할 수 없음, 절전으로 꺼졌으면 꺼짐, 켜져 있으면 설정에 따라 둘로 나눈다.
[[nodiscard]] generated::TextId wifi_state_text(
    bool available, const hmi::power::ScreenPowerSnapshot& snapshot) noexcept;

/** MCU 절전 상태 문구와 서식 숫자다. 문구에 없는 숫자는 서식에서 쓰이지 않는다. */
struct McuStateText {
  generated::TextId id = generated::TextId::count;
  std::uint32_t seconds = 0U;
  std::uint32_t count = 0U;
};

// 지원 안 함 > 사용하지 않음 > 실패 > 미룸 > 남은 시간 > 화면이 꺼진 뒤 시작 순서로 고른다.
[[nodiscard]] McuStateText mcu_state_text(
    bool available, const hmi::power::ScreenPowerSnapshot& snapshot) noexcept;

}  // namespace hmi::samples::suite::power_saving
