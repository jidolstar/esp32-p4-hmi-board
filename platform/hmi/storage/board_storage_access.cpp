#include "board_storage_access.hpp"

#include <array>
#include <cstdio>

#include <esp_log.h>

#include "board.hpp"

namespace hmi::platform::embedded {
namespace {
using boards::jc8012p4a1::CreateFileResult;
using storage::StorageOperation;
using storage::StorageResult;
using storage::StorageSnapshot;

bool verify_file(boards::jc8012p4a1::Storage &card) noexcept {
  constexpr std::array<std::uint8_t, 8> payload{'H', 'M', 'I', 0, 'S', 'D', 0xA5, 0x5A};
  for (unsigned slot = 0; slot < 16; ++slot) {
    // 다른 프로그램의 파일과 충돌하면 FAT 8.3 이름의 다음 후보를 사용한다.
    char name[13];
    std::snprintf(name, sizeof(name), "HMISD%02u.TMP", slot);
    const auto created = card.write_new_file(name, payload.data(), payload.size());
    if (created == CreateFileResult::exists) {
      continue;
    }
    if (created != CreateFileResult::created) {
      return false;
    }
    std::array<std::uint8_t, payload.size()> readback{};
    std::size_t count = 0;
    const bool verified = card.read_file_at(name, 0, readback.data(), readback.size(), count) &&
                          count == payload.size() && readback == payload;
    const bool removed = card.remove_file(name);
    return verified && removed;
  }
  return false;
}
}  // namespace

bool BoardStorageAccess::begin() noexcept {
  if (task_) {
    return true;
  }
  // 같은 코어에서 SDMMC 인터럽트를 할당하고 해제한다. 스택은 FatFs의 LFN과 마운트 경로를 포함한다.
  if (xTaskCreatePinnedToCore(worker_entry, "sd_storage", 6144, this, 2, &task_,
                              xPortGetCoreID()) != pdPASS) {
    publish({0, 0, StorageResult::unavailable});
    return false;
  }
  return true;
}

bool BoardStorageAccess::request(StorageOperation operation) noexcept {
  if (!task_ || snapshot().result == StorageResult::busy) {
    return false;
  }
  publish({0, 0, StorageResult::busy});
  // 제출자는 LVGL 태스크 하나다. 완료 전에는 새 요청을 받지 않는다.
  xTaskNotify(task_, static_cast<std::uint32_t>(operation), eSetValueWithOverwrite);
  return true;
}

StorageSnapshot BoardStorageAccess::snapshot() const noexcept {
  taskENTER_CRITICAL(&snapshot_lock_);
  const auto value = snapshot_;
  taskEXIT_CRITICAL(&snapshot_lock_);
  return value;
}

void BoardStorageAccess::publish(StorageSnapshot value) noexcept {
  taskENTER_CRITICAL(&snapshot_lock_);
  snapshot_ = value;
  taskEXIT_CRITICAL(&snapshot_lock_);
}

void BoardStorageAccess::worker_entry(void *context) {
  static_cast<BoardStorageAccess *>(context)->worker();
}

void BoardStorageAccess::worker() noexcept {
  for (;;) {
    std::uint32_t command = 0;
    if (xTaskNotifyWait(0, 0, &command, portMAX_DELAY) == pdTRUE) {
      publish(run(static_cast<StorageOperation>(command)));
    }
  }
}

StorageSnapshot BoardStorageAccess::run(StorageOperation operation) noexcept {
  if (!board_.begin_storage()) {
    return {0, 0, StorageResult::mount_failed};
  }
  auto &card = board_.storage();
  const auto status = card.status();
  StorageResult result = status.mounted ? StorageResult::ready : StorageResult::io_failed;
  if (status.mounted && operation == StorageOperation::verify_file) {
    result = verify_file(card) ? StorageResult::verified : StorageResult::io_failed;
  }
  if (!board_.end_storage()) {
    result = StorageResult::io_failed;
  }
  ESP_LOGI("sd", "%s result=%u total=%llu free=%llu",
           operation == StorageOperation::inspect ? "inspect" : "verify",
           static_cast<unsigned>(result),
           static_cast<unsigned long long>(status.total_bytes),
           static_cast<unsigned long long>(status.free_bytes));
  return {status.total_bytes, status.free_bytes, result};
}

}  // namespace hmi::platform::embedded
