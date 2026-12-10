#pragma once

#include "hmi/storage/storage_access_port.hpp"

namespace hmi::platform::windows {

/** SD 카드 유무와 작업 결과를 재현하는 Windows 시뮬레이터 어댑터다. */
class VirtualStorageAccess final : public storage::StorageAccessPort {
 public:
  bool request(storage::StorageOperation operation) noexcept override {
    using storage::StorageResult;
    if (!inserted_) {
      snapshot_ = {0, 0, StorageResult::mount_failed};
    } else {
      constexpr std::uint64_t gib = 1024ULL * 1024 * 1024;
      snapshot_ = {32 * gib, 24 * gib,
                   operation == storage::StorageOperation::inspect
                       ? StorageResult::ready : StorageResult::verified};
    }
    return true;
  }
  [[nodiscard]] storage::StorageSnapshot snapshot() const noexcept override { return snapshot_; }
  /** 다음 요청부터 모의 카드 유무를 적용한다. */
  void set_inserted(bool inserted) noexcept { inserted_ = inserted; }

 private:
  bool inserted_ = true;
  storage::StorageSnapshot snapshot_{};
};

}  // namespace hmi::platform::windows
