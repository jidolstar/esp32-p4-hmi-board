#pragma once

#include <cstdint>

#include "hmi/storage/wav_stream.hpp"

namespace hmi::storage {

enum class StorageOperation : std::uint8_t { inspect, verify_file, expose_usb, reclaim_usb };
enum class StorageResult : std::uint8_t {
  idle, busy, ready, verified, mount_failed, io_failed, unavailable,
  usb_shared, usb_failed, usb_waiting, usb_not_connected
};

inline constexpr std::uint32_t kUsbHostWaitMs = 5000;

/** 호스트의 최근 카드 작업 결과다. 용량은 그 작업에서 읽은 FAT 정보다. */
struct StorageSnapshot {
  std::uint64_t total_bytes = 0;
  std::uint64_t free_bytes = 0;
  StorageResult result = StorageResult::idle;
  bool usb_active = false;
  bool usb_can_release = false;
  bool usb_io_failed = false;
};

static_assert(sizeof(StorageSnapshot) <= 24);

/** 호스트가 소유한다. 페이지는 LVGL 태스크에서 작업을 제출하고 결과를 조회한다. */
class StorageAccessPort {
 public:
  virtual ~StorageAccessPort() = default;
  virtual bool request(StorageOperation operation) noexcept = 0;
  [[nodiscard]] virtual StorageSnapshot snapshot() const noexcept = 0;
  /** 취소·새 요청 전에는 소비자가 먼저 오디오 출력을 정지한다. */
  virtual WavStatus request_wav(const char *) noexcept { return WavStatus::no_card; }
  virtual void cancel_wav() noexcept {}
  virtual WavStatus wav_status() noexcept { return WavStatus::idle; }
  virtual hmi::audio::PcmStream wav_stream() noexcept { return {}; }
};

}  // namespace hmi::storage
