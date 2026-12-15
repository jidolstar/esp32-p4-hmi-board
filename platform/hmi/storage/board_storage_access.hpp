#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "hmi/storage/storage_access_port.hpp"

namespace hmi::boards::jc8012p4a1 { class Board; class Storage; }

namespace hmi::platform::embedded {

/**
 * 펌웨어 실행 동안 유지되는 작업 태스크가 Board의 SD 파일 서비스를 직렬 호출한다.
 * UI는 요청과 작은 결과 값만 공유하며 카드를 직접 접근하지 않는다.
 */
class BoardStorageAccess final : public storage::StorageAccessPort {
 public:
  explicit BoardStorageAccess(boards::jc8012p4a1::Board &board) noexcept : board_(board) {}

  /** Board 시작 뒤 한 번 호출한다. 태스크 수명은 펌웨어와 같다. */
  bool begin() noexcept;
  bool request(storage::StorageOperation operation) noexcept override;
  [[nodiscard]] storage::StorageSnapshot snapshot() const noexcept override;
  storage::WavStatus request_wav(const char *path) noexcept override;
  void cancel_wav() noexcept override;
  storage::WavStatus wav_status() noexcept override { return wav_.status(); }
  hmi::audio::PcmStream wav_stream() noexcept override { return wav_.stream(); }
  /** SD 작업자에서 mount와 unmount 사이에 호출한다. 마운트 실패 시 카드 포인터는 비어 있다. */
  using FileWork = void (*)(void *, boards::jc8012p4a1::Storage *) noexcept;
  bool request_file_work(void *context, FileWork work) noexcept;
#if HMI_SD_WIFI_PROBE
  /** UART 진단도 같은 작업 태스크와 파일·USB 배타 조건을 사용한다. */
  bool request_probe(bool matrix) noexcept;
#endif

 private:
  static void worker_entry(void *context);
  void worker() noexcept;
  void stream_wav(storage::StorageSnapshot& current) noexcept;
  storage::StorageSnapshot run(storage::StorageOperation operation,
                               std::uint64_t& mounted_id) noexcept;
  void observe_media(storage::StorageSnapshot& current, std::uint64_t id,
                     bool rescan = false) noexcept;
  void publish_busy(storage::StorageSnapshot current) noexcept;
  void publish(storage::StorageSnapshot snapshot) noexcept;
#if HMI_SD_WIFI_PROBE
  void run_probe(bool matrix) noexcept;
#endif

  boards::jc8012p4a1::Board &board_;
  TaskHandle_t task_ = nullptr;
  mutable portMUX_TYPE snapshot_lock_ = portMUX_INITIALIZER_UNLOCKED;
  storage::StorageSnapshot snapshot_{};
  // FAT에 접근하는 작업 태스크만 마지막으로 확인한 카드 식별자를 소유한다.
  std::uint64_t media_id_ = 0U;
  storage::WavStream wav_;
  std::atomic<bool> cancel_wav_{false};
  char wav_path_[128]{};
  void *file_context_ = nullptr;
  FileWork file_work_ = nullptr;
};

}  // namespace hmi::platform::embedded
