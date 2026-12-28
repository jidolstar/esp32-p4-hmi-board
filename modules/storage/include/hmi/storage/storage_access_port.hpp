#pragma once

#include <cstdint>

#include "hmi/storage/wav_stream.hpp"

namespace hmi::storage {

enum class StorageOperation : std::uint8_t { inspect, verify_file, expose_usb, reclaim_usb };
enum class StorageOwner : std::uint8_t { none, hmi, usb_msc };
enum class StorageResult : std::uint8_t {
  idle, busy, ready, verified, mount_failed, io_failed, unavailable,
  usb_shared, usb_failed, usb_waiting, usb_not_connected, no_media
};

inline constexpr std::uint32_t kUsbHostWaitMs = 5000;

/** 최근 작업 결과와 독립적인 매체 상태다. 파일 작업 중에도 확인된 매체 세대를 유지한다. */
struct StorageSnapshot {
  std::uint64_t total_bytes = 0;
  std::uint64_t free_bytes = 0;
  StorageResult result = StorageResult::idle;
  bool usb_active = false;
  bool usb_can_release = false;
  bool usb_io_failed = false;
  std::uint32_t media_generation = 0U;
  bool media_ready = false;

  [[nodiscard]] StorageOwner owner() const noexcept {
    if (usb_active) return StorageOwner::usb_msc;
    return media_ready ? StorageOwner::hmi : StorageOwner::none;
  }

  /** LVGL에서 본 요청 가능 상태다. USB 회수 시 드라이버가 실제 호스트 상태를 다시 확인한다. */
  [[nodiscard]] bool accepts(StorageOperation operation) const noexcept {
    if (result == StorageResult::busy) return false;
    const auto current = owner();
    switch (operation) {
      case StorageOperation::inspect:
      case StorageOperation::verify_file:
        return current != StorageOwner::usb_msc;
      case StorageOperation::expose_usb:
        return current == StorageOwner::hmi;
      case StorageOperation::reclaim_usb:
        return current == StorageOwner::usb_msc && usb_can_release;
    }
    return false;
  }
};

static_assert(sizeof(StorageSnapshot) <= 32);

/** 호스트가 소유한다. 페이지는 LVGL 태스크에서 작업을 제출하고 결과를 조회한다. */
class StorageAccessPort {
 public:
  virtual ~StorageAccessPort() = default;
  /** true이면 요청을 받았다. 결과는 snapshot에서 읽는다. 거절 시 기존 작업은 유지한다. */
  virtual bool request(StorageOperation operation) noexcept = 0;
  [[nodiscard]] virtual StorageSnapshot snapshot() const noexcept = 0;
  /** 취소·새 요청 전에는 소비자가 먼저 오디오 출력을 정지한다. */
  virtual WavStatus request_wav(const char *) noexcept { return WavStatus::no_card; }
  virtual void cancel_wav() noexcept {}
  virtual WavStatus wav_status() noexcept { return WavStatus::idle; }
  virtual hmi::audio::PcmStream wav_stream() noexcept { return {}; }
};

}  // namespace hmi::storage
