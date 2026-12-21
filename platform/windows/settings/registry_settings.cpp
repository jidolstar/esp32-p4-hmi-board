#include "settings/registry_settings.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace hmi::platform::windows {
namespace {

bool valid_key(const char *key) noexcept {
  return key && *key && std::strlen(key) <= hmi::settings::kTextSettingKeyMaxLength;
}

}  // namespace

RegistrySettings::RegistrySettings(const char *profile_id) noexcept {
  if (!profile_id || !*profile_id) return;
  const int count = std::snprintf(path_, sizeof(path_), "Software\\HmiSample\\%s\\Settings", profile_id);
  if (count <= 0 || static_cast<std::size_t>(count) >= sizeof(path_)) path_[0] = '\0';
}

hmi::settings::TextSettingsPort RegistrySettings::text_port() noexcept {
  return {this,
      [](void *context, const char *key, char *out, std::size_t capacity) noexcept {
        if (!out || !capacity) return false;
        out[0] = '\0';
        const auto &self = *static_cast<RegistrySettings *>(context);
        if (!self.path_[0] || !valid_key(key)) return false;
        DWORD size = static_cast<DWORD>(std::min(capacity, hmi::settings::kTextSettingValueMaxLength + 1U));
        if (RegGetValueA(HKEY_CURRENT_USER, self.path_, key, RRF_RT_REG_SZ | RRF_ZEROONFAILURE,
                         nullptr, out, &size) == ERROR_SUCCESS) return true;
        out[0] = '\0';
        return false;
      },
      [](void *context, const char *key, const char *value) noexcept {
        const auto &self = *static_cast<RegistrySettings *>(context);
        if (!self.path_[0] || !valid_key(key) || !value) return false;
        const auto length = std::strlen(value);
        return length <= hmi::settings::kTextSettingValueMaxLength &&
            RegSetKeyValueA(HKEY_CURRENT_USER, self.path_, key, REG_SZ, value,
                            static_cast<DWORD>(length + 1U)) == ERROR_SUCCESS;
      }};
}

bool RegistrySettings::load_binary(const char *key, void *output, std::size_t size) const noexcept {
  if (!path_[0] || !valid_key(key) || !output || !size || size > MAXDWORD) return false;
  auto bytes = static_cast<DWORD>(size);
  return RegGetValueA(HKEY_CURRENT_USER, path_, key, RRF_RT_REG_BINARY, nullptr, output, &bytes) == ERROR_SUCCESS &&
      bytes == size;
}

bool RegistrySettings::save_binary(const char *key, const void *value, std::size_t size) const noexcept {
  return path_[0] && valid_key(key) && value && size && size <= MAXDWORD &&
      RegSetKeyValueA(HKEY_CURRENT_USER, path_, key, REG_BINARY, value,
                      static_cast<DWORD>(size)) == ERROR_SUCCESS;
}

}  // namespace hmi::platform::windows
