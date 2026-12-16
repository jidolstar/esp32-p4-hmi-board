#pragma once

#include "hmi/mqtt/mqtt_broker_settings.hpp"

namespace hmi::platform::windows::mqtt {

/** Windows 사용자 레지스트리에서 선택 프로필의 MQTT 설정 한 건을 보존한다. */
[[nodiscard]] hmi::mqtt::MqttSettingsStore registry_mqtt_settings_store(const char* profile_id) noexcept;

}  // namespace hmi::platform::windows::mqtt
