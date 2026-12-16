#include <cassert>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "mqtt/mqtt_packet_codec.hpp"

namespace {

using hmi::mqtt::MqttConnectionSettings;
using namespace hmi::platform::windows::mqtt;

bool equals(const std::uint8_t* actual, std::size_t length,
            std::initializer_list<std::uint8_t> expected) {
  return length == expected.size() &&
         std::memcmp(actual, expected.begin(), length) == 0;
}

MqttConnectionSettings settings(const char* client, const char* username,
                                const char* password) {
  MqttConnectionSettings value{};
  std::strcpy(value.client_id, client);
  std::strcpy(value.username, username);
  std::strcpy(value.password, password);
  std::strcpy(value.host, "broker.example");
  std::strcpy(value.topic, "a/b");
  value.keepalive_seconds = 30U;
  return value;
}

void test_remaining_length_round_trip() {
  const std::uint32_t values[] = {0U,       127U,     128U,      16383U,
                                  16384U,   2097151U, 2097152U,  268435455U};
  const std::size_t sizes[] = {1U, 1U, 2U, 2U, 3U, 3U, 4U, 4U};
  for (std::size_t index = 0U; index < 8U; ++index) {
    std::uint8_t bytes[4]{};
    const std::size_t written = encode_remaining_length(values[index], bytes);
    assert(written == sizes[index]);
    std::uint32_t decoded = 0U;
    std::size_t used = 0U;
    assert(decode_remaining_length(bytes, written, decoded, used) ==
           LengthDecode::complete);
    assert(decoded == values[index]);
    assert(used == written);
  }
  std::uint8_t bytes[4]{};
  assert(encode_remaining_length(268435456U, bytes) == 0U);

  const std::uint8_t partial[] = {0x80U};
  std::uint32_t value = 0U;
  std::size_t used = 0U;
  assert(decode_remaining_length(partial, 1U, value, used) ==
         LengthDecode::need_more);
  const std::uint8_t too_long[] = {0xFFU, 0xFFU, 0xFFU, 0xFFU};
  assert(decode_remaining_length(too_long, 4U, value, used) ==
         LengthDecode::malformed);
}

void test_connect_matches_probe_layout() {
  std::uint8_t output[64]{};
  // 2026-11-12 broker probe와 같은 flag 0xC2(username, password, clean session)이다.
  std::size_t length = encode_connect(settings("c1", "u", "p"), output, sizeof(output));
  assert(equals(output, length,
                {0x10, 0x14, 0x00, 0x04, 'M', 'Q', 'T', 'T', 0x04, 0xC2, 0x00,
                 0x1E, 0x00, 0x02, 'c', '1', 0x00, 0x01, 'u', 0x00, 0x01, 'p'}));

  length = encode_connect(settings("c1", "", ""), output, sizeof(output));
  assert(equals(output, length,
                {0x10, 0x0E, 0x00, 0x04, 'M', 'Q', 'T', 'T', 0x04, 0x02, 0x00,
                 0x1E, 0x00, 0x02, 'c', '1'}));

  assert(encode_connect(settings("c1", "", "p"), output, sizeof(output)) == 0U);
  assert(encode_connect(settings("", "u", "p"), output, sizeof(output)) == 0U);
  assert(encode_connect(settings("c1", "u", "p"), output, 10U) == 0U);
}

void test_control_packets() {
  std::uint8_t output[32]{};
  std::size_t length = encode_subscribe(1U, "a/b", output, sizeof(output));
  assert(equals(output, length,
                {0x82, 0x08, 0x00, 0x01, 0x00, 0x03, 'a', '/', 'b', 0x00}));
  assert(encode_subscribe(0U, "a/b", output, sizeof(output)) == 0U);
  assert(encode_subscribe(1U, "", output, sizeof(output)) == 0U);
  assert(encode_subscribe(1U, "a/b", output, 5U) == 0U);

  length = encode_puback(7U, output, sizeof(output));
  assert(equals(output, length, {0x40, 0x02, 0x00, 0x07}));
  length = encode_pingreq(output, sizeof(output));
  assert(equals(output, length, {0xC0, 0x00}));
  length = encode_disconnect(output, sizeof(output));
  assert(equals(output, length, {0xE0, 0x00}));
}

void test_connack_and_suback() {
  std::uint8_t code = 0xFFU;
  const std::uint8_t accepted[] = {0x00U, 0x00U};
  assert(parse_connack(accepted, 2U, code) && code == 0U);
  const std::uint8_t present[] = {0x01U, 0x00U};
  assert(parse_connack(present, 2U, code) && code == 0U);
  const std::uint8_t rejected[] = {0x00U, 0x05U};
  assert(parse_connack(rejected, 2U, code) && code == 5U);
  const std::uint8_t reserved[] = {0x02U, 0x00U};
  assert(!parse_connack(reserved, 2U, code));
  assert(!parse_connack(accepted, 3U, code));

  std::uint8_t granted = 0xFFU;
  const std::uint8_t ok[] = {0x00U, 0x01U, 0x00U};
  assert(parse_suback(ok, 3U, 1U, granted) && granted == 0U);
  const std::uint8_t failure[] = {0x00U, 0x01U, 0x80U};
  assert(parse_suback(failure, 3U, 1U, granted) && granted == kSubackFailure);
  assert(!parse_suback(ok, 3U, 2U, granted));
  const std::uint8_t invalid[] = {0x00U, 0x01U, 0x03U};
  assert(!parse_suback(invalid, 3U, 1U, granted));
}

void test_publish_views() {
  PublishView view{};
  const std::uint8_t qos0[] = {0x00U, 0x03U, 'a', '/', 'b', 'h', 'i'};
  assert(parse_publish(0x31U, qos0, sizeof(qos0), sizeof(qos0), view));
  assert(view.qos == 0U && view.retain);
  assert(view.topic_length == 3U && std::memcmp(view.topic, "a/b", 3U) == 0);
  assert(view.payload_available == 2U && view.payload_total == 2U);
  assert(std::memcmp(view.payload, "hi", 2U) == 0);

  const std::uint8_t qos1[] = {0x00U, 0x03U, 'a', '/', 'b', 0x00U, 0x0AU, 'x'};
  assert(parse_publish(0x32U, qos1, sizeof(qos1), sizeof(qos1), view));
  assert(view.qos == 1U && view.packet_id == 10U);
  assert(view.payload_available == 1U && view.payload[0] == 'x');

  // buffer에는 앞부분만 있고 전체 remaining length가 더 긴 경우다.
  std::vector<std::uint8_t> partial(600U, 'z');
  partial[0] = 0x00U;
  partial[1] = 0x03U;
  assert(parse_publish(0x30U, partial.data(), partial.size(), 1000U, view));
  assert(view.payload_available == 595U);
  assert(view.payload_total == 995U);

  const std::uint8_t short_topic[] = {0x00U, 0x09U, 'a'};
  assert(!parse_publish(0x30U, short_topic, sizeof(short_topic), 3U, view));
  assert(!parse_publish(0x36U, qos0, sizeof(qos0), sizeof(qos0), view));
  const std::uint8_t zero_id[] = {0x00U, 0x01U, 'a', 0x00U, 0x00U};
  assert(!parse_publish(0x32U, zero_id, sizeof(zero_id), sizeof(zero_id), view));
  assert(!parse_publish(0x30U, qos0, sizeof(qos0), 3U, view));
  assert(!parse_publish(0x20U, qos0, sizeof(qos0), sizeof(qos0), view));
}

void test_publish_queue_and_wire_encoding() {
  using namespace hmi::mqtt;
  MqttPublishQueue queue;
  std::uint8_t data[]{0, 255};
  assert(queue.push("a/+", data, sizeof(data), true) == MqttPublishResult::invalid_topic);
  assert(queue.push("a", nullptr, 1, true) == MqttPublishResult::invalid_payload);
  assert(queue.push("a", data, kMqttPayloadCapacity + 1, true) == MqttPublishResult::payload_too_large);
  assert(queue.push("a", data, sizeof(data), false) == MqttPublishResult::disconnected);
  assert(queue.push("a", data, sizeof(data), true) == MqttPublishResult::queued);
  data[1] = 1;
  for (std::size_t i = 1; i < kMqttPublishQueueCapacity; ++i) {
    assert(queue.push("b", data, sizeof(data), true) == MqttPublishResult::queued);
  }
  assert(queue.push("c", nullptr, 0, true) == MqttPublishResult::queue_full);
  MqttPublication message{};
  assert(queue.pop(message));
  std::uint8_t output[32]{};
  const auto length = encode_publish(message, output, sizeof(output));
  assert(equals(output, length, {0x30, 5, 0, 1, 'a', 0, 255}));
  assert(encode_publish(message, output, 2) == 0);
  assert(queue.pop(message) && std::strcmp(message.topic, "b") == 0);
  queue.clear();
  assert(!queue.pop(message));
  assert(queue.push("c", nullptr, 0, true) == MqttPublishResult::queued);
  assert(queue.pop(message) && message.size == 0);
}

}  // namespace

int main() {
  test_remaining_length_round_trip();
  test_connect_matches_probe_layout();
  test_control_packets();
  test_connack_and_suback();
  test_publish_views();
  test_publish_queue_and_wire_encoding();
  return 0;
}
