#include "hmi/mqtt/mqtt_message_history.hpp"

#include <cstring>

namespace hmi::mqtt {

void MqttMessageHistory::clear() noexcept {
  head_ = 0U;
  count_ = 0U;
}

bool MqttMessageHistory::append(std::uint32_t sequence, const std::uint8_t* data,
                                std::size_t length, std::uint32_t total_bytes,
                                std::uint32_t received_ms) noexcept {
  return append(sequence, nullptr, data, length, total_bytes, received_ms);
}

bool MqttMessageHistory::append(std::uint32_t sequence, const char* topic,
                                const std::uint8_t* data, std::size_t length,
                                std::uint32_t total_bytes,
                                std::uint32_t received_ms) noexcept {
  if (length > kMqttPayloadCapacity || (data == nullptr && length != 0U)) {
    return false;
  }
  std::size_t topic_length = 0U;
  while (topic != nullptr && topic_length + 1U < kMqttTopicCapacity &&
         topic[topic_length] != '\0') {
    ++topic_length;
  }
  const std::size_t record = topic_length + length;
  // 가장 최근 항목 바로 뒤에 쓰고, 끝에 공간이 없으면 arena 처음으로 돌아간다.
  std::size_t position = 0U;
  if (count_ != 0U) {
    const Slot& newest = slot(count_ - 1U);
    position = static_cast<std::size_t>(newest.offset) + newest.topic_length +
               newest.length;
    if (position + record > kMqttHistoryBytes) {
      position = 0U;
    }
  }
  if (count_ == kMqttHistoryEntries) {
    drop_oldest();
  }
  // ring에서 새 영역을 차지한 항목은 항상 가장 오래된 쪽이므로 앞에서부터 버린다.
  while (count_ != 0U && overlaps_any(position, record)) {
    drop_oldest();
  }

  Slot& target = slots_[(head_ + count_) % kMqttHistoryEntries];
  target.sequence = sequence;
  target.total_bytes = total_bytes < length ? static_cast<std::uint32_t>(length)
                                            : total_bytes;
  target.received_ms = received_ms;
  target.offset = static_cast<std::uint16_t>(position);
  target.length = static_cast<std::uint16_t>(length);
  target.topic_length = static_cast<std::uint8_t>(topic_length);
  if (topic_length != 0U) {
    std::memcpy(arena_ + position, topic, topic_length);
  }
  if (length != 0U) {
    std::memcpy(arena_ + position + topic_length, data, length);
  }
  ++count_;
  return true;
}

MqttHistoryEntry MqttMessageHistory::at(std::size_t index) const noexcept {
  if (index >= count_) {
    return {};
  }
  const Slot& value = slot(index);
  MqttHistoryEntry entry{};
  entry.sequence = value.sequence;
  entry.total_bytes = value.total_bytes;
  entry.topic = reinterpret_cast<const char*>(arena_ + value.offset);
  entry.topic_length = value.topic_length;
  entry.data = arena_ + value.offset + value.topic_length;
  entry.length = value.length;
  entry.received_ms = value.received_ms;
  return entry;
}

const MqttMessageHistory::Slot& MqttMessageHistory::slot(
    std::size_t index) const noexcept {
  return slots_[(head_ + index) % kMqttHistoryEntries];
}

bool MqttMessageHistory::overlaps_any(std::size_t start,
                                      std::size_t length) const noexcept {
  if (length == 0U) {
    return false;
  }
  for (std::size_t index = 0U; index < count_; ++index) {
    const Slot& value = slot(index);
    const std::size_t used = static_cast<std::size_t>(value.topic_length) + value.length;
    if (used != 0U && start < static_cast<std::size_t>(value.offset) + used &&
        value.offset < start + length) {
      return true;
    }
  }
  return false;
}

void MqttMessageHistory::drop_oldest() noexcept {
  if (count_ == 0U) {
    return;
  }
  head_ = static_cast<std::uint16_t>((head_ + 1U) % kMqttHistoryEntries);
  --count_;
}

}  // namespace hmi::mqtt
