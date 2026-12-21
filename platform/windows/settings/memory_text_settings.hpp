#pragma once

#include <array>
#include <cstddef>
#include <string>

#include "hmi/settings/text_settings_port.hpp"

namespace hmi::platform::settings {

/**
 * Windows 시뮬레이터용 문자열 설정 저장소다. 밝기·절전 설정과 같이 실행 중 메모리에만 둔다.
 *
 * host가 앱보다 오래 소유한다. 키 수는 작은 고정 상한이며 값은 std::string으로 복사한다.
 */
class MemoryTextSettings {
 public:
  [[nodiscard]] hmi::settings::TextSettingsPort port() noexcept;

 private:
  static constexpr std::size_t kCapacity = 8U;
  struct Entry {
    std::string key;
    std::string value;
    bool used = false;
  };

  static bool load(void* context, const char* key, char* output,
                   std::size_t capacity) noexcept;
  static bool save(void* context, const char* key, const char* value) noexcept;

  std::array<Entry, kCapacity> entries_{};
};

}  // namespace hmi::platform::settings
