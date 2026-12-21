#include "settings/preferences_text_settings.hpp"

#include <Preferences.h>

#include <cstring>

namespace hmi::platform::settings {
namespace {

bool valid_key(const char* key) noexcept {
  return key != nullptr && key[0] != '\0' &&
         std::strlen(key) <= hmi::settings::kTextSettingKeyMaxLength;
}

}  // namespace

PreferencesTextSettings::PreferencesTextSettings(const char* nvs_namespace) noexcept
    : nvs_namespace_(nvs_namespace) {}

hmi::settings::TextSettingsPort PreferencesTextSettings::port() noexcept {
  if (nvs_namespace_ == nullptr || nvs_namespace_[0] == '\0') {
    return {};
  }
  return {this, &PreferencesTextSettings::load, &PreferencesTextSettings::save};
}

bool PreferencesTextSettings::load(void* context, const char* key, char* output,
                                   std::size_t capacity) noexcept {
  auto* self = static_cast<PreferencesTextSettings*>(context);
  if (self == nullptr || output == nullptr || capacity == 0U || !valid_key(key)) {
    return false;
  }
  output[0] = '\0';
  Preferences preferences;
  // 읽기 전용으로 열어 없는 namespace를 만들지 않는다.
  if (!preferences.begin(self->nvs_namespace_, true)) {
    return false;
  }
  bool loaded = false;
  if (preferences.isKey(key)) {
    const std::size_t length = preferences.getString(key, output, capacity);
    // getString은 종료 문자를 포함한 길이를 돌려주며 capacity가 모자라면 0이다.
    loaded = length > 0U;
    if (!loaded) {
      output[0] = '\0';
    }
  }
  preferences.end();
  return loaded;
}

bool PreferencesTextSettings::save(void* context, const char* key,
                                   const char* value) noexcept {
  auto* self = static_cast<PreferencesTextSettings*>(context);
  if (self == nullptr || value == nullptr || !valid_key(key)) {
    return false;
  }
  const std::size_t length = std::strlen(value);
  if (length > hmi::settings::kTextSettingValueMaxLength) {
    return false;
  }
  Preferences preferences;
  if (!preferences.begin(self->nvs_namespace_, false)) {
    return false;
  }
  // 빈 문자열도 "명시적으로 비움"으로 저장한다. putString은 쓴 byte 수를 돌려준다.
  const std::size_t written = preferences.putString(key, value);
  preferences.end();
  return written == length;
}

}  // namespace hmi::platform::settings
