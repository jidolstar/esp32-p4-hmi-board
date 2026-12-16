#pragma once

#include <array>
#include "hmi/mqtt/mqtt_client_port.hpp"

namespace hmi::mqtt {

/** 플랫폼 간 저장 형식이다. 모든 필드는 고정된 바이트 배열이며 포트는 little endian이다. */
struct MqttBrokerSettings {
  static constexpr std::uint8_t version = 1;
  std::uint8_t schema = version;
  std::uint8_t port_low = 0;
  std::uint8_t port_high = 0;
  std::array<char, kMqttHostCapacity> host{};
  std::array<char, kMqttTopicCapacity> subscription{};
  std::array<char, kMqttTopicCapacity> publication{};

  [[nodiscard]] std::uint16_t port() const noexcept { return port_low | (port_high << 8U); }
  [[nodiscard]] bool valid() const noexcept;
  [[nodiscard]] bool equals(const MqttBrokerSettings& other) const noexcept;
  bool assign(std::string_view address, std::uint16_t broker_port,
              std::string_view filter, std::string_view publish_topic) noexcept;
};

static_assert(sizeof(MqttBrokerSettings) == 3 + kMqttHostCapacity + 2 * kMqttTopicCapacity);

/** 연결 설정 한 건을 읽고 교체한다. context는 포트를 빌려 쓰는 앱보다 오래 유지된다. */
struct MqttSettingsStore {
  const void* context = nullptr;
  bool (*load)(const void*, MqttBrokerSettings&) noexcept = nullptr;
  bool (*save)(const void*, const MqttBrokerSettings&) noexcept = nullptr;
};

}  // namespace hmi::mqtt
