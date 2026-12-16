#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "hmi/mqtt/mqtt_message_history.hpp"

namespace {

using hmi::mqtt::kMqttHistoryBytes;
using hmi::mqtt::kMqttHistoryEntries;
using hmi::mqtt::kMqttPayloadCapacity;
using hmi::mqtt::MqttMessageHistory;

std::vector<std::uint8_t> payload_for(std::uint32_t sequence, std::size_t length) {
  std::vector<std::uint8_t> bytes(length);
  for (std::size_t index = 0U; index < length; ++index) {
    bytes[index] = static_cast<std::uint8_t>((sequence * 31U + index) & 0xFFU);
  }
  return bytes;
}

bool append(MqttMessageHistory& history, std::uint32_t sequence,
            std::size_t length) {
  const auto bytes = payload_for(sequence, length);
  return history.append(sequence, bytes.data(), bytes.size(),
                        static_cast<std::uint32_t>(length));
}

// 남은 항목이 오름차순 sequence이고 data가 원본과 같은지 확인한다.
void verify_contents(const MqttMessageHistory& history,
                     const std::map<std::uint32_t, std::size_t>& lengths) {
  std::uint32_t previous = 0U;
  std::size_t total = 0U;
  for (std::size_t index = 0U; index < history.size(); ++index) {
    const auto entry = history.at(index);
    assert(entry.sequence > previous);
    previous = entry.sequence;
    const auto expected = payload_for(entry.sequence, lengths.at(entry.sequence));
    assert(entry.length == expected.size());
    assert(entry.length == 0U ||
           std::memcmp(entry.data, expected.data(), expected.size()) == 0);
    total += entry.length;
  }
  assert(total <= kMqttHistoryBytes);
  assert(history.size() <= kMqttHistoryEntries);
}

void test_keeps_order_and_data() {
  MqttMessageHistory history;
  assert(history.size() == 0U);
  assert(history.at(0U).data == nullptr);
  assert(append(history, 1U, 83U));
  assert(append(history, 2U, 80U));
  assert(append(history, 5U, 83U));
  assert(history.size() == 3U);
  assert(history.at(0U).sequence == 1U);
  assert(history.at(2U).sequence == 5U);
  verify_contents(history, {{1U, 83U}, {2U, 80U}, {5U, 83U}});
  assert(history.at(3U).data == nullptr);
}

void test_entry_limit_drops_oldest() {
  MqttMessageHistory history;
  std::map<std::uint32_t, std::size_t> lengths;
  constexpr std::uint32_t kLast = kMqttHistoryEntries + 12U;
  for (std::uint32_t sequence = 1U; sequence <= kLast; ++sequence) {
    assert(append(history, sequence, 10U));
    lengths[sequence] = 10U;
  }
  assert(history.size() == kMqttHistoryEntries);
  assert(history.at(0U).sequence == kLast - kMqttHistoryEntries + 1U);
  assert(history.at(kMqttHistoryEntries - 1U).sequence == kLast);
  verify_contents(history, lengths);
}

void test_keeps_topic_with_payload() {
  MqttMessageHistory history;
  const std::uint8_t value[] = {'2', '7', '.', '6'};
  assert(history.append(1U, "go/safe1/value/30103325/d1", value, sizeof(value), 4U,
                        1500U));
  assert(history.append(2U, nullptr, value, sizeof(value), 4U));
  auto entry = history.at(0U);
  assert(std::string(entry.topic, entry.topic_length) == "go/safe1/value/30103325/d1");
  assert(entry.length == 4U && std::memcmp(entry.data, value, 4U) == 0);
  // 수신 시각은 항목마다 보관하고, 주지 않으면 0이다.
  assert(entry.received_ms == 1500U);
  entry = history.at(1U);
  assert(entry.topic_length == 0U && entry.length == 4U && entry.received_ms == 0U);
  // 긴 topic은 용량 - 1 byte까지 자르고, 짧은 메시지가 많아도 arena를 넘지 않는다.
  const std::string long_topic(hmi::mqtt::kMqttTopicCapacity + 20U, 't');
  assert(history.append(3U, long_topic.c_str(), value, sizeof(value), 4U));
  assert(history.at(2U).topic_length == hmi::mqtt::kMqttTopicCapacity - 1U);
  for (std::uint32_t sequence = 4U; sequence <= 400U; ++sequence) {
    assert(history.append(sequence, long_topic.c_str(), value, sizeof(value), 4U));
    const auto newest = history.at(history.size() - 1U);
    assert(newest.sequence == sequence && std::memcmp(newest.data, value, 4U) == 0);
  }
  assert(history.size() * (hmi::mqtt::kMqttTopicCapacity - 1U + 4U) <= kMqttHistoryBytes);
}

void test_byte_limit_drops_oldest() {
  MqttMessageHistory history;
  std::map<std::uint32_t, std::size_t> lengths;
  constexpr std::uint32_t kFits = kMqttHistoryBytes / kMqttPayloadCapacity;
  for (std::uint32_t sequence = 1U; sequence <= kFits + 2U; ++sequence) {
    assert(append(history, sequence, kMqttPayloadCapacity));
    lengths[sequence] = kMqttPayloadCapacity;
  }
  // arena에는 512 byte payload가 `kFits`건 들어가므로 가장 오래된 두 건이 빠진다.
  assert(history.size() == kFits);
  assert(history.at(0U).sequence == 3U);
  verify_contents(history, lengths);
}

void test_mixed_sizes_wrap_without_corruption() {
  MqttMessageHistory history;
  std::map<std::uint32_t, std::size_t> lengths;
  std::uint32_t state = 0x1234567U;
  for (std::uint32_t sequence = 1U; sequence <= 2000U; ++sequence) {
    state = state * 1103515245U + 12345U;
    // 대부분 실제 payload처럼 짧고, 가끔 표시 상한까지 긴 메시지를 섞는다.
    const std::size_t length = (state >> 16U) % 7U == 0U
                                   ? kMqttPayloadCapacity
                                   : 60U + ((state >> 8U) % 40U);
    assert(append(history, sequence, length));
    lengths[sequence] = length;
    verify_contents(history, lengths);
    assert(history.at(history.size() - 1U).sequence == sequence);
  }
}

void test_rejects_invalid_input_and_accepts_empty_payload() {
  MqttMessageHistory history;
  std::vector<std::uint8_t> too_long(kMqttPayloadCapacity + 1U, 0x41U);
  assert(!history.append(1U, too_long.data(), too_long.size(), 700U));
  assert(!history.append(1U, nullptr, 3U, 3U));
  assert(history.size() == 0U);
  assert(history.append(1U, nullptr, 0U, 0U));
  assert(history.size() == 1U && history.at(0U).length == 0U);

  // 잘린 payload는 전체 크기를 그대로 보관한다.
  const auto bytes = payload_for(2U, kMqttPayloadCapacity);
  assert(history.append(2U, bytes.data(), bytes.size(), 700U));
  assert(history.at(1U).total_bytes == 700U);
  history.clear();
  assert(history.size() == 0U);
}

}  // namespace

int main() {
  test_keeps_order_and_data();
  test_entry_limit_drops_oldest();
  test_keeps_topic_with_payload();
  test_byte_limit_drops_oldest();
  test_mixed_sizes_wrap_without_corruption();
  test_rejects_invalid_input_and_accepts_empty_payload();
  return 0;
}
