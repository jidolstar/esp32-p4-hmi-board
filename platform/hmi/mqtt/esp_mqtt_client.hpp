#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <cstddef>
#include <cstdint>

#include "hmi/mqtt/mqtt_client_port.hpp"
#include "hmi/mqtt/mqtt_receive_queue.hpp"
#include "hmi/mqtt/mqtt_publish_queue.hpp"

struct esp_mqtt_client;

namespace hmi::platform::hmi_host::mqtt {

/**
 * ESP-IDF `esp-mqtt` client를 공통 MQTT port로 감싼다.
 *
 * `esp-mqtt` task가 연결, keepalive와 재연결을 수행하고 event handler는 상태와 최근 메시지
 * queue만 갱신한다. wildcard 구독의 하위 topic 메시지가 연달아 와도 queue 상한까지 순서대로 넘긴다. UI loop는 `port()` 함수로만 읽으며 두 task 사이는 `portMUX` critical
 * section으로 분리한다. handler는 LVGL, Board, monitor에 접근하지 않는다.
 * firmware 수명 동안 유지되는 정적 객체로 조립하며 한 번에 한 연결만 소유한다.
 * `stop()`은 연결 중인 task가 끝날 때까지 기다리므로 설정 변경이나 종료에서만 호출한다.
 */
class EspMqttClient {
 public:
  EspMqttClient() noexcept = default;
  ~EspMqttClient();

  EspMqttClient(const EspMqttClient&) = delete;
  EspMqttClient& operator=(const EspMqttClient&) = delete;

  [[nodiscard]] hmi::mqtt::MqttClientPort port() noexcept;

  bool start(const hmi::mqtt::MqttConnectionSettings& settings) noexcept;
  void stop() noexcept;
  [[nodiscard]] hmi::mqtt::MqttLinkStatus status() const noexcept;
  hmi::mqtt::MqttPublishResult publish(std::string_view topic, const std::uint8_t* payload,
                                       std::size_t size) noexcept;
  bool copy_after(std::uint32_t after_generation, std::uint8_t* output,
                  std::size_t capacity, hmi::mqtt::MqttMessageInfo& info) const noexcept;

 private:
  // `esp_event_handler_t`와 같은 signature다. esp-mqtt task에서 호출된다.
  static void handle_event(void* argument, const char* base, std::int32_t id,
                           void* data);
  void on_event(void* event) noexcept;
  static void publish_worker(void* context);
  // payload가 나뉘어 오면 topic은 첫 조각(offset 0)에만 들어 있다.
  void receive_chunk(const char* topic, int topic_length, const char* data, int length,
                     int offset, int total) noexcept;
  void set_link(hmi::mqtt::MqttLinkState state,
                hmi::mqtt::MqttLinkError error) noexcept;

  esp_mqtt_client* client_ = nullptr;
  // esp-mqtt도 문자열을 복사하지만 재시작 동안 같은 값을 유지하기 위해 보관한다.
  hmi::mqtt::MqttConnectionSettings settings_{};
  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  hmi::mqtt::MqttLinkStatus status_{};
  // 아래 staging 값은 esp-mqtt task만 쓴다. 메시지가 완성되면 queue로 옮긴다.
  std::uint8_t staging_[hmi::mqtt::kMqttPayloadCapacity]{};
  char staging_topic_[hmi::mqtt::kMqttTopicCapacity]{};
  std::uint32_t staging_total_ = 0U;
  std::uint16_t staging_copied_ = 0U;
  std::uint16_t staging_topic_length_ = 0U;
  // UI loop가 꺼내기 전까지 최근 메시지를 보관한다. `mux_`로 보호한다.
  hmi::mqtt::MqttReceiveQueue messages_{};
  hmi::mqtt::MqttPublishQueue outgoing_{};
  TaskHandle_t sender_ = nullptr;
  StaticSemaphore_t sender_done_storage_{};
  SemaphoreHandle_t sender_done_ = nullptr;
  bool sender_stopping_ = false;
};

// 최근 메시지 queue 8건(각 topic 128 + payload 512 byte)이 대부분이다. 정적 객체로 한 번만 둔다.
static_assert(sizeof(EspMqttClient) <= 10000U,
              "esp-mqtt adapter는 고정 크기 송수신 queue와 staging을 보관한다");

}  // namespace hmi::platform::hmi_host::mqtt
