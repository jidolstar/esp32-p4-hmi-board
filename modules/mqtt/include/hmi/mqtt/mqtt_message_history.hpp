#pragma once

#include <cstddef>
#include <cstdint>

#include "hmi/mqtt/mqtt_client_port.hpp"

namespace hmi::mqtt {

// 보관하는 최근 메시지의 최대 건수와 topic·payload byte 총량이다. 둘 중 먼저 찬 한도를 따른다.
// 항목별 하위 topic(d1~d4)을 쓰는 장치도 항목당 48건을 남기도록 192건·8 KiB로 둔다.
inline constexpr std::size_t kMqttHistoryEntries = 192U;
inline constexpr std::size_t kMqttHistoryBytes = 8192U;

/** 기록 한 건이다. `topic`과 `data`는 다음 `append` 또는 `clear` 전까지만 유효하다. */
struct MqttHistoryEntry {
  // 현재 구독에서 몇 번째로 받은 메시지인지 나타낸다. 1부터 시작하며 놓친 메시지만큼 건너뛴다.
  std::uint32_t sequence = 0U;
  // broker가 보낸 전체 크기다. `length`보다 크면 표시 상한에서 잘린 메시지다.
  std::uint32_t total_bytes = 0U;
  const std::uint8_t* data = nullptr;
  std::uint16_t length = 0U;
  // 메시지를 받은 topic이다. NUL로 끝나지 않으므로 `topic_length`만큼만 읽는다.
  const char* topic = nullptr;
  std::uint8_t topic_length = 0U;
  // 기록을 남긴 소유자의 단조 시각(ms)이다. 경과 시간은 같은 시계의 현재 시각과 빼서 구한다.
  std::uint32_t received_ms = 0U;
};

/**
 * 최근 수신 payload를 고정 크기 byte arena에 받은 순서대로 보관하는 ring이다.
 *
 * 길이가 다른 payload를 연속 공간에 쓰고, 끝에 자리가 없으면 처음으로 돌아간다. 새 항목과
 * 겹치는 공간이나 건수 한도가 부족하면 가장 오래된 항목부터 버린다. heap을 사용하지 않으며
 * 소유자 한 곳에서만 호출한다. 동시 접근 보호는 하지 않는다.
 */
class MqttMessageHistory {
 public:
  void clear() noexcept;
  // 표시 상한(`kMqttPayloadCapacity`)보다 긴 data는 거부한다. topic 없이 보관한다.
  bool append(std::uint32_t sequence, const std::uint8_t* data, std::size_t length,
              std::uint32_t total_bytes, std::uint32_t received_ms = 0U) noexcept;
  // topic을 payload 바로 앞에 함께 보관한다. topic은 `kMqttTopicCapacity - 1` byte까지 쓴다.
  bool append(std::uint32_t sequence, const char* topic, const std::uint8_t* data,
              std::size_t length, std::uint32_t total_bytes,
              std::uint32_t received_ms = 0U) noexcept;
  [[nodiscard]] std::size_t size() const noexcept { return count_; }
  // 0이 가장 오래된 항목이다. 범위를 벗어나면 빈 항목을 반환한다.
  [[nodiscard]] MqttHistoryEntry at(std::size_t index) const noexcept;

 private:
  // arena의 한 기록은 [topic][payload] 순서다. offset은 topic 시작 위치다.
  struct Slot {
    std::uint32_t sequence = 0U;
    std::uint32_t total_bytes = 0U;
    std::uint32_t received_ms = 0U;
    std::uint16_t offset = 0U;
    std::uint16_t length = 0U;
    std::uint8_t topic_length = 0U;
  };

  [[nodiscard]] const Slot& slot(std::size_t index) const noexcept;
  [[nodiscard]] bool overlaps_any(std::size_t start, std::size_t length) const noexcept;
  void drop_oldest() noexcept;

  std::uint8_t arena_[kMqttHistoryBytes]{};
  Slot slots_[kMqttHistoryEntries]{};
  // 가장 오래된 항목의 slot 위치다.
  std::uint16_t head_ = 0U;
  std::uint16_t count_ = 0U;
};

static_assert(kMqttPayloadCapacity <= kMqttHistoryBytes,
              "기록 arena는 표시 상한 payload 한 건을 담을 수 있어야 한다");
// slot은 수신 시각과 topic 길이를 더해 정렬 뒤 20 byte다(192건 3.75 KiB).
static_assert(sizeof(MqttMessageHistory) <= kMqttHistoryBytes + 3872U,
              "MQTT 기록은 arena와 작은 index만 보관해야 한다");

}  // namespace hmi::mqtt
