#include "mqtt/registry_mqtt_settings_store.hpp"

#include <windows.h>
#include <cstdio>

namespace hmi::platform::windows::mqtt {
namespace {

constexpr char kSettingsValue[] = "mqtt_cfg";

bool profile_key(const void* profile, char (&key)[96]) noexcept {
  if (!profile) return false;
  const int size = std::snprintf(key, sizeof(key), "Software\\HmiSample\\%s", static_cast<const char*>(profile));
  return size > 0 && static_cast<std::size_t>(size) < sizeof(key);
}

}  // namespace

hmi::mqtt::MqttSettingsStore registry_mqtt_settings_store(const char* profile_id) noexcept {
  using hmi::mqtt::MqttBrokerSettings;
  return {profile_id,
      [](const void* profile, MqttBrokerSettings& output) noexcept {
        char path[96];
        if (!profile_key(profile, path)) return false;
        MqttBrokerSettings value;
        DWORD size = sizeof(value);
        if (RegGetValueA(HKEY_CURRENT_USER, path, kSettingsValue, RRF_RT_REG_BINARY,
                         nullptr, &value, &size) != ERROR_SUCCESS || size != sizeof(value) || !value.valid()) {
          return false;
        }
        output = value;
        return true;
      },
      [](const void* profile, const MqttBrokerSettings& value) noexcept {
        char path[96];
        return value.valid() && profile_key(profile, path) &&
            RegSetKeyValueA(HKEY_CURRENT_USER, path, kSettingsValue, REG_BINARY, &value, sizeof(value)) == ERROR_SUCCESS;
      }};
}

}  // namespace hmi::platform::windows::mqtt
