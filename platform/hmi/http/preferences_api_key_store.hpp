#pragma once

#include <Preferences.h>

#include "hmi/goapi/api_key_store.hpp"

namespace hmi::platform::hmi_host::http {

inline hmi::goapi::ApiKeyStore preferences_api_key_store(const char *nvs_namespace) noexcept {
  using namespace hmi::goapi;
  static constexpr char field[] = "go_api_key";
  // putBytes는 단일 NVS blob을 기록하고 commit 결과를 반환한다.
  // https://github.com/espressif/arduino-esp32/blob/3.3.9/libraries/Preferences/src/Preferences.cpp
  return {nvs_namespace,
      [](const char *scope, ApiKey &key) noexcept {
        Preferences prefs;
        if (!scope || !prefs.begin(scope, true)) return false;
        const auto size = prefs.getBytesLength(field);
        const bool loaded = size > 0 && size < key.bytes.size() &&
            prefs.getBytes(field, key.bytes.data(), size) == size;
        prefs.end();
        if (!loaded) return false;
        key.bytes[size] = '\0';
        return valid_api_key({key.bytes.data(), size});
      },
      [](const char *scope, std::string_view key) noexcept {
        Preferences prefs;
        if (!scope || !valid_api_key(key) || !prefs.begin(scope, false)) return false;
        const bool saved = prefs.putBytes(field, key.data(), key.size()) == key.size();
        prefs.end();
        return saved;
      }};
}

}  // namespace hmi::platform::hmi_host::http
