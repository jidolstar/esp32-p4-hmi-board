#pragma once

#include <cstdint>

namespace hmi::boards::jc1060p470c {

/** `Board::light_sleep_until_touch`의 결과다. */
enum class LightSleepResult : std::uint8_t {
  // 터치로 깨어나 화면 출력을 다시 만들었다.
  touch,
  // USB 전송, 소리 재생, 카메라 동작 중이라 재우지 않았다.
  not_ready,
  // 깨우기 설정이나 sleep 진입에 실패해 화면을 되살리고 돌아왔다.
  failed,
};

}  // namespace hmi::boards::jc1060p470c
