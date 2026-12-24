#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace hmi::goapi {

inline constexpr std::size_t kOtaSha256Bytes = 32;
using OtaDigest = std::array<std::uint8_t, kOtaSha256Bytes>;

/** 호스트 작업자가 설치 동안 복사해 보유한다. 장치 식별값은 다운로드 요청에만 전송한다. */
struct OtaInstallRequest {
  char url[176]{};
  char body[160]{};
  char image_marker[64]{};
  std::uint32_t size = 0;
  OtaDigest sha256{};
};

enum class OtaPhase : std::uint8_t { idle, preparing, downloading, verifying, restarting, failed };
enum class OtaError : std::uint8_t { none, unavailable, download, flash, image, boot };

struct OtaProgress {
  OtaPhase phase = OtaPhase::idle;
  OtaError error = OtaError::none;
  std::uint32_t written = 0;
};

/** 앱과 호스트가 공유하는 설치 상태 계약이다. 슬롯 및 재시작 I/O는 호스트가 소유한다. */
struct OtaInstallPort {
  void* context = nullptr;
  bool (*start)(void*, const OtaInstallRequest&) noexcept = nullptr;
  OtaProgress (*poll)(void*) noexcept = nullptr;
  void (*restart)(void*) noexcept = nullptr;
  [[nodiscard]] bool valid() const noexcept { return start && poll && restart; }
};

/** 호스트 작업자에서 순서대로 실행한다. 검증을 모두 통과한 경우에만 다음 부팅 대상을 변경한다. */
template <typename Backend>
OtaError install_ota(Backend& backend, const OtaInstallRequest& request,
                     std::span<std::uint8_t> buffer) noexcept {
  if (buffer.empty() || !request.size || !backend.select_inactive_slot(request.size)) return OtaError::flash;
  if (!backend.open_download(request)) return OtaError::download;
  if (!backend.begin_write(request.size)) return OtaError::flash;
  std::uint32_t offset = 0;
  while (offset < request.size) {
    const auto left = request.size - offset;
    const auto chunk = buffer.first(left < buffer.size() ? left : buffer.size());
    const auto bytes = backend.read_download(chunk);
    if (bytes <= 0 || static_cast<std::size_t>(bytes) > chunk.size()) return OtaError::download;
    if (!backend.write(chunk.first(static_cast<std::size_t>(bytes)))) return OtaError::flash;
    offset += static_cast<std::uint32_t>(bytes);
    backend.report({OtaPhase::downloading, OtaError::none, offset});
  }
  if (!backend.download_complete()) return OtaError::download;
  backend.report({OtaPhase::verifying, OtaError::none, offset});
  if (!backend.finish_write() || !backend.verify_written(request, buffer)) return OtaError::image;
  if (!backend.select_boot_slot()) return OtaError::boot;
  return OtaError::none;
}

}  // namespace hmi::goapi
