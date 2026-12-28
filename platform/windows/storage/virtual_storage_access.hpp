#pragma once

#include <cerrno>
#include <chrono>
#include <cstring>
#include <string>
#include <utility>

#include "hmi/storage/storage_access_port.hpp"

namespace hmi::platform::windows {

/** SD 카드 유무와 작업 결과를 재현하는 Windows 시뮬레이터 어댑터다. */
class VirtualStorageAccess final : public storage::StorageAccessPort {
 public:
  explicit VirtualStorageAccess(std::string root = ".") : root_(std::move(root)) {}

  bool request(storage::StorageOperation operation) noexcept override {
    using storage::StorageOperation;
    using storage::StorageResult;
    if (!snapshot().accepts(operation)) return false;
    if (operation == StorageOperation::reclaim_usb) {
      operation = StorageOperation::inspect;
    }
    auto generation = snapshot_.media_generation;
    if (!inserted_) {
      snapshot_ = {0, 0, StorageResult::no_media, false, false, false, generation};
    } else if (mount_failure_) {
      snapshot_ = {0, 0, StorageResult::mount_failed, false, false, false, generation};
    } else if (operation == StorageOperation::expose_usb) {
      snapshot_ = {0, 0, StorageResult::usb_shared, true, !host_connected_, false, ++generation};
      usb_wait_started_ = std::chrono::steady_clock::now();
    } else {
      constexpr std::uint64_t gib = 1024ULL * 1024 * 1024;
      const bool inspecting = operation == StorageOperation::inspect;
      if (inspecting || !snapshot_.media_ready) ++generation;
      snapshot_ = {32 * gib, 24 * gib,
                   inspecting ? StorageResult::ready : StorageResult::verified,
                   false, false, false, generation, true};
    }
    return true;
  }
  [[nodiscard]] storage::StorageSnapshot snapshot() const noexcept override {
    auto value = snapshot_;
    if (file_work_ || wav_.reading()) {
      value.result = storage::StorageResult::busy;
      return value;
    }
    if (value.usb_active && !host_connected_) {
      const auto waited = std::chrono::steady_clock::now() - usb_wait_started_;
      value.result = waited < std::chrono::milliseconds(storage::kUsbHostWaitMs)
                         ? storage::StorageResult::usb_waiting
                         : storage::StorageResult::usb_not_connected;
    }
    return value;
  }

  storage::WavStatus request_wav(const char *path) noexcept override {
    using storage::WavStatus;
    if (snapshot_.usb_active || file_work_ || wav_.reading()) {
      return WavStatus::busy;
    }
    if (!inserted_) {
      return WavStatus::no_card;
    }
    // 모의 SD 루트는 실행 작업 폴더다. 카드의 루트 파일명만 받는다.
    if (!path || std::strpbrk(path, "/\\:")) {
      return WavStatus::missing;
    }
    wav_.reset();
    errno = 0;
    auto *file = std::fopen((root_ + "/" + path).c_str(), "rb");
    if (!file && errno != ENOENT) {
      wav_.fail(WavStatus::read_failed);
    } else {
      wav_.open(file);
    }
    return wav_.status();
  }

  void cancel_wav() noexcept override { wav_.close(); }

  storage::WavStatus wav_status() noexcept override {
    if (wav_.reading() && !inserted_) {
      wav_.fail(storage::WavStatus::read_failed);
    }
    // LVGL 타이머 한 주기마다 128 ms 분량을 준비하고, 큐가 차면 읽기를 생략한다.
    wav_.fill();
    wav_.fill();
    return wav_.status();
  }

  hmi::audio::PcmStream wav_stream() noexcept override { return wav_.stream(); }
  /** 갤러리 작업이 모의 카드의 실제 파일 작업을 배타적으로 사용한다. */
  bool begin_file_work() noexcept {
    if (!snapshot_.media_ready || snapshot_.usb_active || file_work_ || wav_.reading()) return false;
    file_work_ = true;
    return true;
  }
  void end_file_work() noexcept { file_work_ = false; }

  /** 재삽입은 같은 카드, 교체는 다른 카드로 모사한다. */
  void set_inserted(bool inserted) noexcept {
    if (inserted_ == inserted) return;
    inserted_ = inserted;
    ++snapshot_.media_generation;
    snapshot_.media_ready = false;
    snapshot_.total_bytes = 0U;
    snapshot_.free_bytes = 0U;
    if (!snapshot_.usb_active)
      snapshot_.result = inserted ? storage::StorageResult::idle : storage::StorageResult::no_media;
  }
  /** 삽입된 카드의 FAT 마운트 실패를 다음 상태 조회에서 재현한다. */
  void set_mount_failure(bool failed) noexcept { mount_failure_ = failed; }
  void replace_media() noexcept {
    set_inserted(false);
    ++card_id_;
    set_inserted(true);
  }
  [[nodiscard]] std::uint32_t card_id() const noexcept { return card_id_; }
  void set_usb_host_connected(bool connected) noexcept {
    if (host_connected_ && !connected) usb_wait_started_ = std::chrono::steady_clock::now();
    host_connected_ = connected;
    if (snapshot_.usb_active) {
      snapshot_.usb_can_release = !connected;
    }
  }

 private:
  std::string root_;
  storage::WavStream wav_;
  bool inserted_ = true;
  bool mount_failure_ = false;
  bool host_connected_ = false;
  bool file_work_ = false;
  std::uint32_t card_id_ = 1U;
  std::chrono::steady_clock::time_point usb_wait_started_{};
  storage::StorageSnapshot snapshot_{};
};

}  // namespace hmi::platform::windows
