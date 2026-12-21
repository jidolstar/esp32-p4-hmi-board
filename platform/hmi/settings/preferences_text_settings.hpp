#pragma once

#include "hmi/settings/text_settings_port.hpp"

namespace hmi::platform::settings {

/**
 * Arduino Preferences(NVS)에 문자열 설정을 저장한다. 재부팅 후에도 유지된다.
 *
 * namespace 문자열은 profile이 정한 정적 상수여야 하며 이 객체보다 오래 살아야 한다.
 * host가 앱보다 오래 소유한다. 호출은 UI loop 한 곳에서만 한다.
 */
class PreferencesTextSettings {
 public:
  explicit PreferencesTextSettings(const char* nvs_namespace) noexcept;
  [[nodiscard]] hmi::settings::TextSettingsPort port() noexcept;

 private:
  static bool load(void* context, const char* key, char* output,
                   std::size_t capacity) noexcept;
  static bool save(void* context, const char* key, const char* value) noexcept;

  const char* nvs_namespace_ = nullptr;
};

}  // namespace hmi::platform::settings
