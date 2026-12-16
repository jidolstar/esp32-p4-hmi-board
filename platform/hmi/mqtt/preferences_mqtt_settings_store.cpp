#include "mqtt/preferences_mqtt_settings_store.hpp"

#include <Preferences.h>

namespace hmi::platform::hmi_host::mqtt {
namespace {
constexpr char kSettingsKey[] = "mqtt_cfg";
}

hmi::mqtt::MqttSettingsStore preferences_mqtt_settings_store(const char* nvs_namespace) noexcept {
  using hmi::mqtt::MqttBrokerSettings;
  // Preferences는 putBytes를 하나의 NVS blob 쓰기 및 commit으로 처리한다.
  // https://github.com/espressif/arduino-esp32/blob/3.3.9/libraries/Preferences/src/Preferences.cpp
  return {nvs_namespace,
      [](const void* context, MqttBrokerSettings& output) noexcept {
        Preferences prefs;
        if (!prefs.begin(static_cast<const char*>(context), true)) return false;
        MqttBrokerSettings value;
        const bool loaded = prefs.getBytesLength(kSettingsKey) == sizeof(value) &&
            prefs.getBytes(kSettingsKey, &value, sizeof(value)) == sizeof(value) && value.valid();
        prefs.end();
        if (loaded) output = value;
        return loaded;
      },
      [](const void* context, const MqttBrokerSettings& value) noexcept {
        Preferences prefs;
        if (!value.valid() || !prefs.begin(static_cast<const char*>(context), false)) return false;
        const bool saved = prefs.putBytes(kSettingsKey, &value, sizeof(value)) == sizeof(value);
        prefs.end();
        return saved;
      }};
}

}  // namespace hmi::platform::hmi_host::mqtt
