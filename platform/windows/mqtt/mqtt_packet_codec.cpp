#include "mqtt/mqtt_packet_codec.hpp"

#include <cstring>

namespace hmi::platform::windows::mqtt {
namespace {

constexpr std::uint8_t kProtocolLevel311 = 4U;
constexpr std::uint8_t kConnectCleanSession = 0x02U;
constexpr std::uint8_t kConnectPassword = 0x40U;
constexpr std::uint8_t kConnectUsername = 0x80U;
constexpr std::size_t kMaximumStringBytes = 65535U;

void write_u16(std::uint8_t* output, std::uint16_t value) noexcept {
  output[0] = static_cast<std::uint8_t>(value >> 8U);
  output[1] = static_cast<std::uint8_t>(value & 0xFFU);
}

std::uint16_t read_u16(const std::uint8_t* input) noexcept {
  return static_cast<std::uint16_t>((static_cast<unsigned>(input[0]) << 8U) |
                                    input[1]);
}

// MQTT UTF-8 string은 2 byte 길이 뒤에 본문이 온다.
std::uint8_t* write_string(std::uint8_t* output, const char* text,
                           std::size_t length) noexcept {
  write_u16(output, static_cast<std::uint16_t>(length));
  std::memcpy(output + 2U, text, length);
  return output + 2U + length;
}

// fixed header와 remaining length를 쓰고 variable header 시작 위치를 돌려준다.
std::uint8_t* write_fixed_header(std::uint8_t type, std::uint32_t remaining,
                                 std::uint8_t* output, std::size_t capacity,
                                 std::size_t& total) noexcept {
  std::uint8_t length_bytes[4]{};
  const std::size_t length_size = encode_remaining_length(remaining, length_bytes);
  if (length_size == 0U) {
    return nullptr;
  }
  total = 1U + length_size + remaining;
  if (output == nullptr || total > capacity) {
    return nullptr;
  }
  output[0] = type;
  std::memcpy(output + 1U, length_bytes, length_size);
  return output + 1U + length_size;
}

}  // namespace

std::size_t encode_remaining_length(std::uint32_t value,
                                    std::uint8_t output[4]) noexcept {
  if (value > kMaximumRemainingLength) {
    return 0U;
  }
  std::size_t used = 0U;
  do {
    std::uint8_t digit = static_cast<std::uint8_t>(value % 128U);
    value /= 128U;
    if (value != 0U) {
      digit = static_cast<std::uint8_t>(digit | 0x80U);
    }
    output[used++] = digit;
  } while (value != 0U);
  return used;
}

LengthDecode decode_remaining_length(const std::uint8_t* data,
                                     std::size_t available,
                                     std::uint32_t& value,
                                     std::size_t& used) noexcept {
  std::uint32_t result = 0U;
  std::uint32_t multiplier = 1U;
  for (std::size_t index = 0U; index < 4U; ++index) {
    if (index >= available) {
      return LengthDecode::need_more;
    }
    const std::uint8_t digit = data[index];
    result += static_cast<std::uint32_t>(digit & 0x7FU) * multiplier;
    if ((digit & 0x80U) == 0U) {
      value = result;
      used = index + 1U;
      return LengthDecode::complete;
    }
    multiplier *= 128U;
  }
  // 네 번째 byte에도 continuation bit가 있으면 규격 최대값을 넘는다.
  return LengthDecode::malformed;
}

std::size_t encode_connect(const hmi::mqtt::MqttConnectionSettings& settings,
                           std::uint8_t* output, std::size_t capacity) noexcept {
  const std::size_t client_length = std::strlen(settings.client_id);
  const std::size_t username_length = std::strlen(settings.username);
  const std::size_t password_length = std::strlen(settings.password);
  // MQTT 3.1.1은 username 없이 password만 보내는 것을 허용하지 않는다.
  if (client_length == 0U || client_length > kMaximumStringBytes ||
      username_length > kMaximumStringBytes ||
      password_length > kMaximumStringBytes ||
      (username_length == 0U && password_length != 0U)) {
    return 0U;
  }
  std::uint8_t flags = kConnectCleanSession;
  std::size_t remaining = 10U + 2U + client_length;
  if (username_length != 0U) {
    flags = static_cast<std::uint8_t>(flags | kConnectUsername);
    remaining += 2U + username_length;
  }
  if (password_length != 0U) {
    flags = static_cast<std::uint8_t>(flags | kConnectPassword);
    remaining += 2U + password_length;
  }
  std::size_t total = 0U;
  std::uint8_t* cursor =
      write_fixed_header(kPacketConnect, static_cast<std::uint32_t>(remaining),
                         output, capacity, total);
  if (cursor == nullptr) {
    return 0U;
  }
  cursor = write_string(cursor, "MQTT", 4U);
  *cursor++ = kProtocolLevel311;
  *cursor++ = flags;
  write_u16(cursor, settings.keepalive_seconds);
  cursor += 2U;
  cursor = write_string(cursor, settings.client_id, client_length);
  if (username_length != 0U) {
    cursor = write_string(cursor, settings.username, username_length);
  }
  if (password_length != 0U) {
    write_string(cursor, settings.password, password_length);
  }
  return total;
}

std::size_t encode_subscribe(std::uint16_t packet_id, const char* topic,
                             std::uint8_t* output,
                             std::size_t capacity) noexcept {
  if (packet_id == 0U || topic == nullptr) {
    return 0U;
  }
  const std::size_t topic_length = std::strlen(topic);
  if (topic_length == 0U || topic_length > kMaximumStringBytes) {
    return 0U;
  }
  // packet ID 2 + topic 길이 2 + topic + 요청 QoS 1이다. 이 sample은 QoS 0만 요청한다.
  const std::size_t remaining = 2U + 2U + topic_length + 1U;
  std::size_t total = 0U;
  std::uint8_t* cursor = write_fixed_header(
      kPacketSubscribe, static_cast<std::uint32_t>(remaining), output, capacity,
      total);
  if (cursor == nullptr) {
    return 0U;
  }
  write_u16(cursor, packet_id);
  cursor = write_string(cursor + 2U, topic, topic_length);
  *cursor = 0U;
  return total;
}

std::size_t encode_puback(std::uint16_t packet_id, std::uint8_t* output,
                          std::size_t capacity) noexcept {
  if (packet_id == 0U || output == nullptr || capacity < 4U) {
    return 0U;
  }
  output[0] = kPacketPuback;
  output[1] = 2U;
  write_u16(output + 2U, packet_id);
  return 4U;
}

std::size_t encode_publish(const hmi::mqtt::MqttPublication& message,
                           std::uint8_t* output, std::size_t capacity) noexcept {
  const std::size_t topic_size = std::strlen(message.topic);
  std::size_t total = 0;
  auto* body = write_fixed_header(kPacketPublish,
      static_cast<std::uint32_t>(2U + topic_size + message.size), output, capacity, total);
  if (body == nullptr) return 0;
  auto* payload = write_string(body, message.topic, topic_size);
  std::memcpy(payload, message.payload, message.size);
  return total;
}

std::size_t encode_pingreq(std::uint8_t* output, std::size_t capacity) noexcept {
  if (output == nullptr || capacity < 2U) {
    return 0U;
  }
  output[0] = kPacketPingreq;
  output[1] = 0U;
  return 2U;
}

std::size_t encode_disconnect(std::uint8_t* output,
                              std::size_t capacity) noexcept {
  if (output == nullptr || capacity < 2U) {
    return 0U;
  }
  output[0] = kPacketDisconnect;
  output[1] = 0U;
  return 2U;
}

bool parse_connack(const std::uint8_t* body, std::size_t length,
                   std::uint8_t& return_code) noexcept {
  // 첫 byte는 session present bit 외의 값을 가질 수 없다.
  if (body == nullptr || length != 2U || (body[0] & 0xFEU) != 0U) {
    return false;
  }
  return_code = body[1];
  return true;
}

bool parse_suback(const std::uint8_t* body, std::size_t length,
                  std::uint16_t expected_packet_id,
                  std::uint8_t& granted) noexcept {
  if (body == nullptr || length != 3U ||
      read_u16(body) != expected_packet_id) {
    return false;
  }
  const std::uint8_t code = body[2];
  if (code > 2U && code != kSubackFailure) {
    return false;
  }
  granted = code;
  return true;
}

bool parse_publish(std::uint8_t fixed_header, const std::uint8_t* body,
                   std::size_t available, std::uint32_t remaining_length,
                   PublishView& view) noexcept {
  if ((fixed_header & 0xF0U) != kPacketPublish || body == nullptr ||
      available < 2U || available > remaining_length) {
    return false;
  }
  const std::uint8_t qos = static_cast<std::uint8_t>((fixed_header >> 1U) & 0x03U);
  if (qos == 3U) {
    return false;
  }
  const std::uint16_t topic_length = read_u16(body);
  const std::size_t header_bytes = 2U + topic_length + (qos != 0U ? 2U : 0U);
  if (topic_length == 0U || header_bytes > remaining_length ||
      header_bytes > available) {
    return false;
  }
  PublishView result{};
  result.topic = body + 2U;
  result.topic_length = topic_length;
  result.qos = qos;
  result.retain = (fixed_header & 0x01U) != 0U;
  if (qos != 0U) {
    result.packet_id = read_u16(body + 2U + topic_length);
    if (result.packet_id == 0U) {
      return false;
    }
  }
  result.payload = body + header_bytes;
  result.payload_total = remaining_length - static_cast<std::uint32_t>(header_bytes);
  result.payload_available = available - header_bytes;
  view = result;
  return true;
}

}  // namespace hmi::platform::windows::mqtt
