#pragma once

#include <array>
#include <cstring>

#include "hmi/mqtt/mqtt_client_port.hpp"

namespace hmi::mqtt {

struct MqttPublication {
  char topic[kMqttTopicCapacity]{};
  std::uint8_t payload[kMqttPayloadCapacity]{};
  std::size_t size = 0;
};

/** 어댑터가 소유하는 송신 FIFO다. 동시 접근과 연결 해제 시 정리는 호출자가 관리한다. */
class MqttPublishQueue {
 public:
  MqttPublishResult push(std::string_view topic, const std::uint8_t* payload,
                         std::size_t size, bool connected) noexcept {
    if (topic.empty() || topic.size() >= kMqttTopicCapacity ||
        topic.find_first_of(std::string_view("+#\0", 3)) != std::string_view::npos) {
      return MqttPublishResult::invalid_topic;
    }
    if (size > kMqttPayloadCapacity) return MqttPublishResult::payload_too_large;
    if (size != 0 && payload == nullptr) return MqttPublishResult::invalid_payload;
    if (!connected) return MqttPublishResult::disconnected;
    if (count_ == entries_.size()) return MqttPublishResult::queue_full;

    auto& entry = entries_[(head_ + count_) % entries_.size()];
    std::memcpy(entry.topic, topic.data(), topic.size());
    entry.topic[topic.size()] = '\0';
    if (size != 0) std::memcpy(entry.payload, payload, size);
    entry.size = size;
    ++count_;
    return MqttPublishResult::queued;
  }

  bool pop(MqttPublication& entry) noexcept {
    if (count_ == 0) return false;
    entry = entries_[head_];
    head_ = (head_ + 1) % entries_.size();
    --count_;
    return true;
  }

  void clear() noexcept { count_ = 0; }

 private:
  std::array<MqttPublication, kMqttPublishQueueCapacity> entries_{};
  std::size_t head_ = 0;
  std::size_t count_ = 0;
};

static_assert(sizeof(MqttPublishQueue) <= 2640U);

}  // namespace hmi::mqtt
