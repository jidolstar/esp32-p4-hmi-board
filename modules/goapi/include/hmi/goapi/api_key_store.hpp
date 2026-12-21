#pragma once

#include <array>
#include <string_view>

#include "hmi/goapi/go_data_service.hpp"

namespace hmi::goapi {

inline constexpr std::string_view kApiKeyPrefix = "go_data_";
inline constexpr std::size_t kApiKeySuffixLength = 48U;
inline constexpr std::size_t kApiKeyLength = kApiKeyPrefix.size() + kApiKeySuffixLength;
inline constexpr char kApiKeySuffixCharacters[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
static_assert(kApiKeyLength < kApiKeyCapacity);

[[nodiscard]] constexpr bool valid_api_key_suffix_characters(std::string_view suffix) noexcept {
  return suffix.find_first_not_of(kApiKeySuffixCharacters) == std::string_view::npos;
}

/** 호출자가 소유하는 비밀 버퍼다. 복사 없이 플랫폼 저장소와 접속 설정에 전달한다. */
struct ApiKey {
  std::array<char, kApiKeyCapacity> bytes{};
  ~ApiKey() {
    // 최적화 빌드에서도 임시 키를 덮어쓴다.
    volatile char *out = bytes.data();
    for (std::size_t index = 0; index < bytes.size(); ++index) out[index] = 0;
  }
  ApiKey() = default;
  ApiKey(const ApiKey &) = delete;
  ApiKey &operator=(const ApiKey &) = delete;
};

/** GO 발급 키는 고정 접두사 뒤에 ASCII 영문·숫자 48자가 온다. */
[[nodiscard]] constexpr bool valid_api_key(std::string_view key) noexcept {
  return key.size() == kApiKeyLength && key.substr(0, kApiKeyPrefix.size()) == kApiKeyPrefix &&
      valid_api_key_suffix_characters(key.substr(kApiKeyPrefix.size()));
}

/** 호스트가 소유하는 접속 키 저장소다. 콜백은 반환 후 입력 버퍼를 참조하지 않는다. */
struct ApiKeyStore {
  const char *scope = nullptr;
  bool (*load)(const char *, ApiKey &) noexcept = nullptr;
  bool (*save)(const char *, std::string_view) noexcept = nullptr;
};

}  // namespace hmi::goapi
