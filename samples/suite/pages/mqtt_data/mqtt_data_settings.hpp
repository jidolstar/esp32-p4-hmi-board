#pragma once

#include <cstdlib>
#include <cstring>

#include "hmi/mqtt/mqtt_broker_settings.hpp"
#include "hmi/mqtt/mqtt_monitor.hpp"
#include "hmi/text/utf8.hpp"

#if __has_include("mqtt_data_settings.local.hpp")
#include "mqtt_data_settings.local.hpp"
#else
#include "mqtt_data_settings.example.hpp"
#endif

namespace hmi::samples::suite::mqtt_data {

/** 테스트 브로커와 토픽은 샘플이 선택한다. 공통 포트는 설정 내용을 복사한다. */
struct Configuration {
  hmi::mqtt::MqttSubscriptionRequest subscription{};
  const char* publish_topic = "";

  bool configured() const noexcept { return subscription.host != nullptr && subscription.host[0] != '\0'; }
};

inline Configuration configuration() noexcept {
  Configuration value;
  const auto setting = [](const char* name, const char* fallback) noexcept {
    const char* override_value = std::getenv(name);
    return override_value != nullptr ? override_value : fallback;
  };
  value.subscription.host = setting("HMI_MQTT_HOST", local::kHost);
  value.subscription.port = local::kPort;
  if (const char* port = std::getenv("HMI_MQTT_PORT")) {
    char* end = nullptr;
    const auto number = std::strtoul(port, &end, 10);
    value.subscription.port = end != port && *end == '\0' && number <= 65535UL
        ? static_cast<std::uint16_t>(number) : 0;
  }
  value.subscription.topic = setting("HMI_MQTT_SUBSCRIBE_TOPIC", local::kSubscribeTopic);
  value.subscription.username = setting("HMI_MQTT_USERNAME", local::kUsername);
  value.subscription.password = setting("HMI_MQTT_PASSWORD", local::kPassword);
  value.subscription.client_id_prefix = "hmi-";
  value.publish_topic = setting("HMI_MQTT_PUBLISH_TOPIC", local::kPublishTopic);
  return value;
}

inline bool topics_are_utf8(const hmi::mqtt::MqttBrokerSettings& value) noexcept {
  using namespace hmi::text::utf8;
  return validate(value.subscription.data()).status == DecodeStatus::ok &&
         validate(value.publication.data()).status == DecodeStatus::ok;
}

inline Configuration with_broker(Configuration value, const hmi::mqtt::MqttBrokerSettings& broker) noexcept {
  if (std::strcmp(value.subscription.host, broker.host.data()) != 0 || value.subscription.port != broker.port()) {
    value.subscription.username = nullptr;
    value.subscription.password = nullptr;
  }
  value.subscription.host = broker.host.data();
  value.subscription.port = broker.port();
  value.subscription.topic = broker.subscription.data();
  value.publish_topic = broker.publication.data();
  return value;
}

}  // namespace hmi::samples::suite::mqtt_data
