#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace hmi::mqtt {

// 모든 문자열 용량은 NUL 종료 문자를 포함한다.
inline constexpr std::size_t kMqttHostCapacity = 64U;
// MQTT 3.1.1 broker가 반드시 허용해야 하는 client ID 길이는 23 byte다.
inline constexpr std::size_t kMqttClientIdCapacity = 24U;
inline constexpr std::size_t kMqttUsernameCapacity = 64U;
inline constexpr std::size_t kMqttPasswordCapacity = 64U;
inline constexpr std::size_t kMqttTopicCapacity = 128U;
// 표시와 보관에 사용하는 payload 상한이다. 초과분은 adapter가 폐기한다.
inline constexpr std::size_t kMqttPayloadCapacity = 512U;
// adapter가 UI loop에 넘기기 전까지 보관하는 최근 메시지 수다. 한 장치가 항목별 하위 topic을
// 짧은 간격으로 연달아 보내도 UI loop 한 번 사이에 놓치지 않게 한다.
inline constexpr std::size_t kMqttReceiveQueueCapacity = 8U;
inline constexpr std::size_t kMqttPublishQueueCapacity = 4U;

enum class MqttPublishResult : std::uint8_t {
  queued, invalid_topic, invalid_payload, payload_too_large, disconnected, queue_full, unavailable,
};

/**
 * adapter가 broker에 접속하고 한 topic을 구독하는 데 필요한 값이다.
 *
 * 고정 크기 배열만 사용하므로 복사해도 heap을 사용하지 않는다. password는 adapter와
 * monitor 내부에만 보관하며 화면 snapshot으로 내보내지 않는다.
 */
struct MqttConnectionSettings {
  char host[kMqttHostCapacity]{};
  char client_id[kMqttClientIdCapacity]{};
  char username[kMqttUsernameCapacity]{};
  char password[kMqttPasswordCapacity]{};
  char topic[kMqttTopicCapacity]{};
  std::uint16_t port = 1883U;
  std::uint16_t keepalive_seconds = 30U;
  // 연결이 끊긴 뒤 adapter가 다시 연결을 시도하기까지 기다리는 시간이다.
  std::uint32_t reconnect_delay_ms = 5000U;
};

enum class MqttLinkState : std::uint8_t {
  idle,
  connecting,
  subscribing,
  subscribed,
  reconnecting,
};

enum class MqttLinkError : std::uint8_t {
  none,
  resolve_failed,
  connect_failed,
  auth_rejected,
  connect_rejected,
  subscribe_rejected,
  protocol_error,
  connection_lost,
  start_failed,
};

/** adapter가 마지막으로 관찰한 연결 상태와 수신 generation이다. */
struct MqttLinkStatus {
  MqttLinkState state = MqttLinkState::idle;
  MqttLinkError last_error = MqttLinkError::none;
  // 구독 topic의 PUBLISH를 완전히 받을 때마다 1씩 증가한다. adapter 수명 동안 단조 증가한다.
  std::uint32_t message_generation = 0U;
};

/** `copy_after`가 복사한 메시지의 정보다. */
struct MqttMessageInfo {
  // adapter 수명 동안 메시지마다 1씩 증가하는 번호다.
  std::uint32_t generation = 0U;
  // broker가 보낸 payload 전체 크기다. 복사한 크기보다 크면 잘린 메시지다.
  std::uint32_t total_bytes = 0U;
  std::uint16_t copied_bytes = 0U;
  // 메시지를 받은 topic이다. 구독 filter에 wildcard가 있으면 실제 하위 topic이다.
  // NUL로 끝나며 용량을 넘으면 잘린다.
  char topic[kMqttTopicCapacity]{};
};

/**
 * 플랫폼별 MQTT client가 공통 정책에 제공하는 최소 계약이다.
 *
 * `start`는 비동기로 접속과 구독을 시작하고, 연결이 끊기면 `reconnect_delay_ms` 뒤
 * `stop` 전까지 스스로 다시 연결한다. 모든 함수는 UI loop에서만 호출된다. adapter 내부
 * task나 thread는 이 함수들과 mutex로 분리해야 하며 UI 객체에 접근하지 않는다.
 * context는 이 port를 사용하는 monitor보다 오래 살아야 한다.
 */
struct MqttClientPort {
  void* context = nullptr;
  bool (*start)(void* context,
                const MqttConnectionSettings& settings) noexcept = nullptr;
  void (*stop)(void* context) noexcept = nullptr;
  MqttLinkStatus (*status)(void* context) noexcept = nullptr;
  /**
   * generation이 `after_generation`보다 큰 메시지 중 가장 오래된 것을 복사한다. 없으면 false다.
   * adapter는 최근 `kMqttReceiveQueueCapacity`건만 보관하므로 더 밀리면 generation이 건너뛰고,
   * 호출자는 그 차이를 놓친 메시지 수로 본다. 소비 위치는 호출자가 기억한다.
   */
  bool (*copy_after)(void* context, std::uint32_t after_generation,
                     std::uint8_t* output, std::size_t capacity,
                     MqttMessageInfo& info) noexcept = nullptr;

  /** 접수할 때 토픽과 payload를 복사한다. QoS 0 접수 결과는 브로커 도착을 뜻하지 않는다. */
  MqttPublishResult (*publish)(void* context, std::string_view topic,
                               const std::uint8_t* payload, std::size_t size) noexcept = nullptr;

  [[nodiscard]] bool valid() const noexcept {
    return start != nullptr && stop != nullptr && status != nullptr &&
           copy_after != nullptr;
  }
};

/** Wi-Fi 구현과 무관하게 현재 IP 사용 가능 여부만 제공한다. */
struct MqttConnectivityPort {
  void* context = nullptr;
  bool (*has_ip)(void* context) noexcept = nullptr;

  [[nodiscard]] bool valid() const noexcept { return has_ip != nullptr; }
};

static_assert(sizeof(MqttConnectionSettings) <= 352U,
              "MQTT 접속 설정은 고정 크기 상한 안에 있어야 한다");

}  // namespace hmi::mqtt
