#pragma once

#include <cstdint>

namespace hmi::boards::jc1060p470c {

/**
 * 절전 정책이 백라이트 출력에 덮어쓰는 상태다.
 *
 * `normal`은 사용자가 고른 밝기 단계를 그대로 낸다. `dimmed`와 `off`는 출력만 바꾸며
 * 사용자 밝기 단계는 보존해 `normal`로 돌아올 때 다시 적용한다.
 */
enum class BacklightPowerMode : std::uint8_t { normal, dimmed, off };

}  // namespace hmi::boards::jc1060p470c
