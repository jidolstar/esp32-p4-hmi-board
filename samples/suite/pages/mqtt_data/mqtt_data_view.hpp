#pragma once

#include <cstddef>
#include <cstdint>

#include "generated/text_catalog.hpp"
#include "hmi/mqtt/mqtt_monitor.hpp"

namespace hmi::samples::suite::mqtt_data {

/** 화면에 표시할 연결 상태다. monitor 상태에 page가 아는 설정 상태를 더한다. */
enum class StatusKind : std::uint8_t {
  unavailable,
  not_configured,
  invalid_settings,
  waiting_network,
  connecting,
  subscribing,
  waiting_message,
  receiving,
  reconnecting,
  start_failed,
};

struct StatusInput {
  bool monitor_available = false;
  bool configured = false;
  // monitor가 page의 접속 설정을 거부했다.
  bool settings_rejected = false;
};

[[nodiscard]] StatusKind status_kind(
    const StatusInput& input,
    const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept;
[[nodiscard]] generated::TextId status_text(StatusKind kind) noexcept;
// 연결이 정상 수신 상태가 아니고 원인이 있을 때만 최근 오류를 보인다.
[[nodiscard]] bool shows_error(StatusKind kind,
                               hmi::mqtt::MqttLinkError error) noexcept;
// `none`이면 `TextId::count`를 반환한다. 먼저 `shows_error`로 표시 여부를 확인한다.
[[nodiscard]] generated::TextId error_text(hmi::mqtt::MqttLinkError error) noexcept;

/**
 * payload byte를 ASCII 공통 font만으로 그릴 수 있는 NUL 종료 문자열로 바꾼다.
 *
 * 출력 가능한 ASCII와 줄바꿈은 유지하고 tab은 공백으로 바꾸며 CR은 버린다. 그 밖의 제어
 * 문자와 0x80 이상 byte는 `?`로 바꾼다. 출력이 가득 차면 거기서 자르고 쓴 길이를 반환한다.
 */
std::size_t to_display_text(const std::uint8_t* payload, std::size_t length,
                            char* output, std::size_t capacity) noexcept;

}  // namespace hmi::samples::suite::mqtt_data
