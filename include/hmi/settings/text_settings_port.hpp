#pragma once

#include <cstddef>

namespace hmi::settings {

// 키 길이 상한이다. HMI의 NVS key 상한(15자)에 맞춘다.
inline constexpr std::size_t kTextSettingKeyMaxLength = 15U;
// 값 길이 상한(종료 문자 제외)이다. NVS 문자열 한 항목에 들어가는 크기로 둔다.
inline constexpr std::size_t kTextSettingValueMaxLength = 3800U;

/**
 * 짧은 문자열 설정을 키별로 읽고 쓰는 비소유 port다(예: 표시할 포인트 목록, API 키).
 *
 * context와 callback이 참조하는 adapter는 앱보다 오래 살아야 한다. 저장 매체(NVS, 메모리)는
 * host adapter가 소유한다. load는 값이 없으면 false와 빈 문자열을 돌려준다. capacity가
 * 모자라면 false다. save는 빈 문자열을 저장할 수 있고, 길이 상한을 넘으면 false다.
 */
struct TextSettingsPort {
  void* context = nullptr;
  bool (*load)(void* context, const char* key, char* output,
               std::size_t capacity) noexcept = nullptr;
  bool (*save)(void* context, const char* key, const char* value) noexcept = nullptr;

  [[nodiscard]] bool valid() const noexcept {
    return load != nullptr && save != nullptr;
  }
};

}  // namespace hmi::settings
