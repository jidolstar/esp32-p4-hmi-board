#pragma once

#include "hmi/mqtt/mqtt_broker_settings.hpp"

namespace hmi::platform::hmi_host::mqtt {

/** 선택 프로필의 NVS 네임스페이스에서 MQTT 설정 blob을 읽고 쓴다. */
[[nodiscard]] hmi::mqtt::MqttSettingsStore preferences_mqtt_settings_store(const char* nvs_namespace) noexcept;

}  // namespace hmi::platform::hmi_host::mqtt
