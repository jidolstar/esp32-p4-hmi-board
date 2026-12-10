#pragma once

#include <cstdint>

namespace hmi::diagnostics::sd_wifi {

/** 비교 실행 중 저장소 작업 태스크만 바꾸고 읽는 마운트 설정이다. */
struct CardOptions {
  std::uint32_t max_khz = 20000;
  std::uint8_t width = 4;
  bool guard_capacity = false;
  bool tracing = false;
};

inline CardOptions card_options{};

/** 공유 컨트롤러 잠금 아래 수집한 한 회차의 명령 통계다. */
struct BusSample {
  std::uint32_t sd_commands = 0;
  std::uint32_t hosted_commands = 0;
  std::uint32_t slot_switches = 0;
  std::uint32_t data_errors = 0;
  std::uint32_t first_opcode = 0;
  std::uint32_t first_response = 0;
  std::uint32_t first_elapsed_us = 0;
  int first_error = 0;
  bool hosted_slot = false;
  bool guard_budget_exceeded = false;
};

void begin_bus_sample() noexcept;
BusSample end_bus_sample() noexcept;

}  // namespace hmi::diagnostics::sd_wifi
