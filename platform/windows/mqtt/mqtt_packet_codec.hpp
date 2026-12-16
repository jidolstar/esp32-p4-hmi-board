#pragma once

#include <cstddef>
#include <cstdint>

#include "hmi/mqtt/mqtt_client_port.hpp"
#include "hmi/mqtt/mqtt_publish_queue.hpp"

namespace hmi::platform::windows::mqtt {

inline constexpr std::uint8_t kPacketConnect = 0x10U;
inline constexpr std::uint8_t kPacketConnack = 0x20U;
inline constexpr std::uint8_t kPacketPublish = 0x30U;

std::size_t encode_publish(const hmi::mqtt::MqttPublication& message,
                           std::uint8_t* output, std::size_t capacity) noexcept;
inline constexpr std::uint8_t kPacketPuback = 0x40U;
inline constexpr std::uint8_t kPacketSubscribe = 0x82U;
inline constexpr std::uint8_t kPacketSuback = 0x90U;
inline constexpr std::uint8_t kPacketPingreq = 0xC0U;
inline constexpr std::uint8_t kPacketPingresp = 0xD0U;
inline constexpr std::uint8_t kPacketDisconnect = 0xE0U;
inline constexpr std::uint32_t kMaximumRemainingLength = 268435455U;
inline constexpr std::uint8_t kSubackFailure = 0x80U;

enum class LengthDecode : std::uint8_t { complete, need_more, malformed };

/**
 * MQTT 3.1.1 구독 client에 필요한 packet만 만들고 해석한다.
 *
 * 모든 함수는 호출자가 준 buffer만 사용하며 socket, thread, heap을 알지 않는다. encode
 * 함수는 쓴 byte 수를 반환하고 용량이 부족하거나 값이 규격을 벗어나면 0을 반환한다.
 */
std::size_t encode_remaining_length(std::uint32_t value,
                                    std::uint8_t output[4]) noexcept;
LengthDecode decode_remaining_length(const std::uint8_t* data,
                                     std::size_t available,
                                     std::uint32_t& value,
                                     std::size_t& used) noexcept;

std::size_t encode_connect(const hmi::mqtt::MqttConnectionSettings& settings,
                           std::uint8_t* output, std::size_t capacity) noexcept;
std::size_t encode_subscribe(std::uint16_t packet_id, const char* topic,
                             std::uint8_t* output,
                             std::size_t capacity) noexcept;
std::size_t encode_puback(std::uint16_t packet_id, std::uint8_t* output,
                          std::size_t capacity) noexcept;
std::size_t encode_pingreq(std::uint8_t* output, std::size_t capacity) noexcept;
std::size_t encode_disconnect(std::uint8_t* output,
                              std::size_t capacity) noexcept;

// CONNACK body 2 byte를 해석해 return code를 돌려준다.
bool parse_connack(const std::uint8_t* body, std::size_t length,
                   std::uint8_t& return_code) noexcept;
// 한 topic SUBSCRIBE에 대한 SUBACK이다. 실패 시 granted는 0x80이다.
bool parse_suback(const std::uint8_t* body, std::size_t length,
                  std::uint16_t expected_packet_id,
                  std::uint8_t& granted) noexcept;

/** PUBLISH body 안의 topic과 payload 위치다. 포인터는 해석한 body buffer를 가리킨다. */
struct PublishView {
  const std::uint8_t* topic = nullptr;
  std::uint16_t topic_length = 0U;
  std::uint8_t qos = 0U;
  bool retain = false;
  std::uint16_t packet_id = 0U;
  const std::uint8_t* payload = nullptr;
  // buffer에 실제로 들어 있는 payload byte 수다.
  std::size_t payload_available = 0U;
  // remaining length 기준 전체 payload 크기다. buffer보다 크면 나머지는 버려졌다.
  std::uint32_t payload_total = 0U;
};

/**
 * `body`에는 remaining length 중 앞부분 `available` byte가 들어 있다. topic과 packet ID는
 * 모두 그 안에 있어야 하며 payload는 일부만 있어도 된다.
 */
bool parse_publish(std::uint8_t fixed_header, const std::uint8_t* body,
                   std::size_t available, std::uint32_t remaining_length,
                   PublishView& view) noexcept;

}  // namespace hmi::platform::windows::mqtt
