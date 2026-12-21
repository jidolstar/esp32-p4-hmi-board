#pragma once

#include <cstddef>

#include "hmi/settings/text_settings_port.hpp"

namespace hmi::platform::windows {

/** 프로필별 Windows 사용자 레지스트리에서 장치 설정을 읽고 쓴다. */
class RegistrySettings {
 public:
  explicit RegistrySettings(const char *profile_id) noexcept;
  hmi::settings::TextSettingsPort text_port() noexcept;
  bool load_binary(const char *key, void *output, std::size_t size) const noexcept;
  bool save_binary(const char *key, const void *value, std::size_t size) const noexcept;

 private:
  char path_[96]{};
};

}  // namespace hmi::platform::windows
