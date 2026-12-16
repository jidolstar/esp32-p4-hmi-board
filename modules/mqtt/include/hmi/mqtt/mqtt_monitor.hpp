#pragma once

#include <cstddef>
#include <cstdint>

#include "hmi/mqtt/mqtt_client_port.hpp"
#include "hmi/mqtt/mqtt_message_history.hpp"

namespace hmi::mqtt {

enum class MqttMonitorState : std::uint8_t {
  // 아직 화면이 구독을 요청하지 않았다.
  inactive,
  waiting_network,
  connecting,
  subscribing,
  // 구독이 끝났다. 메시지가 왔는지는 snapshot의 `has_message`로 구분한다.
  receiving,
  reconnecting,
  // adapter가 시작을 거부했다. 재연결 간격 뒤 다시 시도한다.
  start_failed,
};

enum class MqttRequestResult : std::uint8_t {
  accepted,
  unchanged,
  invalid_settings,
  unavailable,
};

/**
 * 화면이 소유한 접속 설정을 monitor에 전달하는 요청이다.
 *
 * 문자열 포인터는 `MqttMonitor::request` 호출 동안만 유효하면 된다. monitor가 고정 크기
 * 설정으로 복사한다. username과 password가 nullptr이면 빈 문자열로 본다.
 */
struct MqttSubscriptionRequest {
  const char* host = nullptr;
  std::uint16_t port = 1883U;
  const char* topic = nullptr;
  const char* username = nullptr;
  const char* password = nullptr;
  // host가 주는 장치 suffix 앞에 붙는다. prefix와 suffix 합은 23 byte 이하여야 한다.
  const char* client_id_prefix = nullptr;
  std::uint16_t keepalive_seconds = 30U;
  std::uint32_t reconnect_delay_ms = 5000U;
};

/** 화면이 그릴 수 있는 bounded 상태다. password와 payload byte는 포함하지 않는다. */
struct MqttMonitorSnapshot {
  MqttMonitorState state = MqttMonitorState::inactive;
  MqttLinkError last_error = MqttLinkError::none;
  bool has_message = false;
  bool payload_truncated = false;
  std::uint16_t payload_bytes = 0U;
  std::uint32_t payload_total_bytes = 0U;
  // 현재 구독 요청 이후 받은 메시지 수다. 화면이 보지 못한 중간 메시지도 포함한다.
  std::uint32_t message_count = 0U;
  std::uint32_t last_message_elapsed_ms = 0U;
  // 상태, 오류 또는 payload가 바뀔 때마다 증가한다.
  std::uint32_t revision = 0U;
};

/**
 * 한 broker의 한 topic filter 구독을 앱 수명 동안 유지하고 마지막 payload와 최근 기록을 보관한다.
 *
 * filter에 `#`·`+`가 있으면 하위 topic 메시지가 섞여 오므로 기록 항목마다 받은 topic을 함께
 * 남긴다. tick마다 adapter queue에 밀린 메시지를 순서대로 모두 꺼낸다.
 * composition root가 플랫폼 adapter와 connectivity를 주입하고 UI loop에서 `tick`을
 * 호출한다. 화면은 `request`로 구독을 시작하고 `snapshot`과 `payload`만 읽는다.
 * monitor는 task와 heap을 소유하지 않으며 adapter context는 monitor보다 오래 살아야 한다.
 * 화면을 떠나도 연결을 유지한다. 연결 중인 HMI client를 멈추면 loop가 network timeout만큼
 * 막힐 수 있으므로 adapter 중지는 설정 변경과 `shutdown`에서만 한다.
 */
class MqttMonitor {
 public:
  // suffix는 client ID 충돌을 막는 장치 식별 문자열이며 최대 12 byte까지 복사한다.
  MqttMonitor(const MqttClientPort& client,
              const MqttConnectivityPort& connectivity,
              const char* client_id_suffix) noexcept;
  ~MqttMonitor();

  MqttMonitor(const MqttMonitor&) = delete;
  MqttMonitor& operator=(const MqttMonitor&) = delete;

  /**
   * 구독 설정을 적용한다. 같은 설정의 재요청은 연결을 유지하고 `unchanged`를 반환한다.
   * 다른 설정이면 기존 연결을 멈추고 수신 기록을 초기화한 뒤 다시 시작한다.
   */
  [[nodiscard]] MqttRequestResult request(const MqttSubscriptionRequest& request,
                                          std::uint32_t now_ms) noexcept;
  // host가 마지막 `tick`에 준 시각을 사용한다. 화면은 이 overload만 써서 시간 기준을 섞지 않는다.
  [[nodiscard]] MqttRequestResult request(
      const MqttSubscriptionRequest& request) noexcept;
  /** 저장 등 적용 전 검증에 사용한다. 현재 연결과 기록을 바꾸지 않는다. */
  [[nodiscard]] bool accepts(const MqttSubscriptionRequest& request) const noexcept;
  void tick(std::uint32_t now_ms) noexcept;
  // adapter를 멈추고 inactive로 돌아간다. 앱 종료 전에 호출한다.
  void shutdown() noexcept;

  /** 호출한 앱이 발행할 토픽과 업무 payload를 선택한다. */
  MqttPublishResult publish(std::string_view topic, const std::uint8_t* payload,
                            std::size_t size) noexcept;

  [[nodiscard]] MqttMonitorSnapshot snapshot(std::uint32_t now_ms) const noexcept;
  // 경과 시간을 마지막 `tick` 시각 기준으로 계산한다. host와 화면의 시계가 달라도 된다.
  [[nodiscard]] MqttMonitorSnapshot snapshot() const noexcept {
    return snapshot(current_ms_);
  }
  // snapshot의 `payload_bytes` 길이만큼 유효하다. 다음 `tick` 전까지만 사용한다.
  [[nodiscard]] const std::uint8_t* payload() const noexcept { return payload_; }
  // 현재 구독에서 관찰한 최근 메시지 기록이다. 다음 `tick` 전까지만 항목 data가 유효하다.
  [[nodiscard]] const MqttMessageHistory& history() const noexcept {
    return history_;
  }
  // 기록 항목을 받은 뒤 마지막 `tick`까지 지난 시간이다. 단조 시각의 차이만 쓰므로
  // uint32_t wraparound 뒤에도 맞다. 화면은 host 시계를 직접 읽지 않고 이 값을 쓴다.
  [[nodiscard]] std::uint32_t elapsed_ms(const MqttHistoryEntry& entry) const noexcept {
    return current_ms_ - entry.received_ms;
  }
  [[nodiscard]] const char* host() const noexcept { return settings_.host; }
  [[nodiscard]] std::uint16_t port() const noexcept { return settings_.port; }
  [[nodiscard]] const char* topic() const noexcept { return settings_.topic; }
  [[nodiscard]] const char* client_id() const noexcept {
    return settings_.client_id;
  }

 private:
  void set_state(MqttMonitorState state, MqttLinkError error) noexcept;
  void receive_messages(std::uint32_t now_ms) noexcept;
  void reset_messages() noexcept;

  MqttClientPort client_{};
  MqttConnectivityPort connectivity_{};
  MqttConnectionSettings settings_{};
  std::uint8_t payload_[kMqttPayloadCapacity]{};
  MqttMessageHistory history_{};
  char client_id_suffix_[13]{};
  bool requested_ = false;
  bool started_ = false;
  bool has_message_ = false;
  MqttMonitorState state_ = MqttMonitorState::inactive;
  MqttLinkError last_error_ = MqttLinkError::none;
  std::uint16_t payload_bytes_ = 0U;
  std::uint32_t payload_total_bytes_ = 0U;
  std::uint32_t observed_generation_ = 0U;
  std::uint32_t message_count_ = 0U;
  std::uint32_t last_message_ms_ = 0U;
  std::uint32_t start_failed_ms_ = 0U;
  // host가 마지막으로 `tick`에 전달한 시각이다.
  std::uint32_t current_ms_ = 0U;
  std::uint32_t revision_ = 0U;
};

static_assert(sizeof(MqttMonitorSnapshot) <= 28U,
              "MQTT 화면 snapshot은 작은 값 복사로 유지해야 한다");
static_assert(sizeof(MqttMonitor) <= 1024U + sizeof(MqttMessageHistory),
              "MQTT monitor는 최근 기록과 1 KiB 이하의 상태만 보관해야 한다");

}  // namespace hmi::mqtt
