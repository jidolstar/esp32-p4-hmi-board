#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "hmi/mqtt/mqtt_client_port.hpp"

namespace hmi::mqtt {

/**
 * adapter가 받은 최근 메시지를 generation 순서로 보관하는 고정 크기 ring이다.
 *
 * 메시지마다 generation을 1씩 늘리고 `generation % 용량` 자리에 topic과 payload를 복사한다.
 * 가득 차면 가장 오래된 메시지를 덮어쓴다. 소비 위치는 호출자가 `after_generation`으로 기억하므로
 * 이 객체는 읽은 위치를 갖지 않는다. heap을 쓰지 않으며 동시 접근 보호는 소유 adapter가 한다.
 */
class MqttReceiveQueue {
 public:
  // 새 메시지를 넣고 그 generation을 반환한다. topic과 payload는 용량에서 자른다.
  std::uint32_t push(const char* topic, std::size_t topic_length,
                     const std::uint8_t* payload, std::size_t available,
                     std::uint32_t total) noexcept {
    ++generation_;
    Slot& slot = slots_[generation_ % slots_.size()];
    slot.generation = generation_;
    const std::size_t topic_copy =
        topic == nullptr ? 0U
                         : (topic_length < slot.topic.size() ? topic_length
                                                             : slot.topic.size() - 1U);
    if (topic_copy != 0U) {
      std::memcpy(slot.topic.data(), topic, topic_copy);
    }
    slot.topic[topic_copy] = '\0';
    const std::size_t copied =
        payload == nullptr ? 0U
                           : (available < slot.payload.size() ? available
                                                               : slot.payload.size());
    if (copied != 0U) {
      std::memcpy(slot.payload.data(), payload, copied);
    }
    slot.copied = static_cast<std::uint16_t>(copied);
    slot.total = total < copied ? static_cast<std::uint32_t>(copied) : total;
    return generation_;
  }

  /**
   * `after_generation`보다 새 메시지 중 남아 있는 가장 오래된 것을 복사한다. 없으면 false다.
   * 덮어써진 메시지는 건너뛰므로 반환한 generation과 `after_generation`의 차이가 1보다 클 수 있다.
   */
  bool copy_after(std::uint32_t after_generation, std::uint8_t* output,
                  std::size_t capacity, MqttMessageInfo& info) const noexcept {
    if (output == nullptr || after_generation >= generation_) {
      return false;
    }
    const std::uint32_t oldest =
        generation_ >= slots_.size()
            ? generation_ - static_cast<std::uint32_t>(slots_.size()) + 1U
            : 1U;
    const std::uint32_t next = after_generation + 1U > oldest ? after_generation + 1U : oldest;
    const Slot& slot = slots_[next % slots_.size()];
    if (slot.generation != next) {
      return false;
    }
    const std::size_t copied = slot.copied < capacity ? slot.copied : capacity;
    if (copied != 0U) {
      std::memcpy(output, slot.payload.data(), copied);
    }
    info.generation = slot.generation;
    info.total_bytes = slot.total;
    info.copied_bytes = static_cast<std::uint16_t>(copied);
    std::memcpy(info.topic, slot.topic.data(), sizeof(info.topic));
    return true;
  }

  [[nodiscard]] std::uint32_t latest_generation() const noexcept { return generation_; }

 private:
  struct Slot {
    std::uint32_t generation = 0U;
    std::uint32_t total = 0U;
    std::uint16_t copied = 0U;
    std::array<char, kMqttTopicCapacity> topic{};
    std::array<std::uint8_t, kMqttPayloadCapacity> payload{};
  };

  std::array<Slot, kMqttReceiveQueueCapacity> slots_{};
  std::uint32_t generation_ = 0U;
};

static_assert(sizeof(MqttReceiveQueue) <=
                  kMqttReceiveQueueCapacity * (kMqttTopicCapacity + kMqttPayloadCapacity + 16U) +
                      8U,
              "수신 queue는 고정 slot과 generation만 보관해야 한다");

}  // namespace hmi::mqtt
