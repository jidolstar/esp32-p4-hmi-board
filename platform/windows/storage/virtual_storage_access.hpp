#pragma once

#include <cerrno>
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
    if (wav_.reading()) {
      return false;
    }
    if (snapshot_.usb_active) {
      if (operation != StorageOperation::reclaim_usb || !snapshot_.usb_can_release) {
        return false;
      }
      operation = StorageOperation::inspect;
    } else if (operation == StorageOperation::reclaim_usb) {
      return false;
    }
    if (!inserted_) {
      snapshot_ = {0, 0, StorageResult::mount_failed};
    } else if (operation == StorageOperation::expose_usb) {
      snapshot_ = {0, 0, StorageResult::usb_shared, true, !host_connected_};
    } else {
      constexpr std::uint64_t gib = 1024ULL * 1024 * 1024;
      snapshot_ = {32 * gib, 24 * gib,
                   operation == storage::StorageOperation::inspect
                       ? StorageResult::ready : StorageResult::verified};
    }
    return true;
  }
  [[nodiscard]] storage::StorageSnapshot snapshot() const noexcept override {
    if (wav_.reading()) {
      return {0, 0, storage::StorageResult::busy};
    }
    return snapshot_;
  }

  storage::WavStatus request_wav(const char *path) noexcept override {
    using storage::WavStatus;
    if (snapshot_.usb_active || wav_.reading()) {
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
  /** 다음 요청부터 모의 카드 유무를 적용한다. */
  void set_inserted(bool inserted) noexcept { inserted_ = inserted; }
  void set_usb_host_connected(bool connected) noexcept {
    host_connected_ = connected;
    if (snapshot_.usb_active) {
      snapshot_.usb_can_release = !connected;
    }
  }

 private:
  std::string root_;
  storage::WavStream wav_;
  bool inserted_ = true;
  bool host_connected_ = false;
  storage::StorageSnapshot snapshot_{};
};

}  // namespace hmi::platform::windows
