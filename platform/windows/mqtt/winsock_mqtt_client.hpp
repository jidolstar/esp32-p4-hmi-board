#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>

#include "hmi/mqtt/mqtt_client_port.hpp"
#include "hmi/mqtt/mqtt_receive_queue.hpp"
#include "hmi/mqtt/mqtt_publish_queue.hpp"

namespace hmi::platform::windows::mqtt {

/**
 * Windows 시뮬레이터에서 실제 broker의 한 topic을 구독하는 MQTT 3.1.1 client다.
 *
 * worker thread 하나가 DNS, TCP 연결, CONNECT·SUBSCRIBE, keepalive와 재연결을 수행한다.
 * UI loop는 `port()`의 함수만 호출하며 상태와 최근 메시지 queue는 mutex로 보호된 복사본으로
 * 읽는다. wildcard 구독에서 하위 topic 메시지가 연달아 와도 queue 상한까지 순서대로 넘긴다. Winsock type은 이 header 밖으로 노출하지 않는다. 객체는 port를 사용하는
 * monitor보다 오래 살아야 하고, 소멸자는 worker를 멈추고 join한다.
 */
class WinsockMqttClient {
 public:
  WinsockMqttClient() noexcept;
  ~WinsockMqttClient();

  WinsockMqttClient(const WinsockMqttClient&) = delete;
  WinsockMqttClient& operator=(const WinsockMqttClient&) = delete;

  [[nodiscard]] hmi::mqtt::MqttClientPort port() noexcept;

  bool start(const hmi::mqtt::MqttConnectionSettings& settings) noexcept;
  void stop() noexcept;
  [[nodiscard]] hmi::mqtt::MqttLinkStatus status() const noexcept;
  hmi::mqtt::MqttPublishResult publish(std::string_view topic, const std::uint8_t* payload,
                                       std::size_t size) noexcept;
  bool copy_after(std::uint32_t after_generation, std::uint8_t* output,
                  std::size_t capacity, hmi::mqtt::MqttMessageInfo& info) const noexcept;

 private:
  void run() noexcept;
  hmi::mqtt::MqttLinkError run_session() noexcept;
  void set_link(hmi::mqtt::MqttLinkState state,
                hmi::mqtt::MqttLinkError error) noexcept;
  void store_message(const std::uint8_t* topic, std::size_t topic_length,
                     const std::uint8_t* payload, std::size_t available,
                     std::uint32_t total) noexcept;
  bool wait_for_stop(std::uint32_t milliseconds) noexcept;

  mutable std::mutex mutex_;
  // 재연결 대기를 깨우는 Win32 manual-reset event다. std::condition_variable의 시간 제한
  // 대기는 새 libwinpthread 함수를 요구해 PATH의 오래된 MinGW runtime과 충돌하므로 쓰지 않는다.
  void* stop_event_ = nullptr;
  std::thread worker_;
  std::atomic<bool> stop_requested_{false};
  // worker가 사용하는 socket이다. stop이 blocking 호출을 깨울 수 있게 mutex로 공유한다.
  std::uintptr_t active_socket_;
  bool winsock_ready_ = false;
  // start가 worker 시작 전에 쓰고 이후 worker만 읽는다.
  hmi::mqtt::MqttConnectionSettings settings_{};
  hmi::mqtt::MqttLinkStatus status_{};
  hmi::mqtt::MqttReceiveQueue messages_{};
  hmi::mqtt::MqttPublishQueue outgoing_{};
};

}  // namespace hmi::platform::windows::mqtt
