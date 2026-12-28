#include "board_storage_access.hpp"

#include <array>
#include <cstdio>
#include <cerrno>
#include <cstring>

#include <esp_log.h>

#include "storage/board_storage.hpp"
#if HMI_SD_WIFI_PROBE
#include <Arduino.h>
#include "diagnostics/sd_wifi/probe.hpp"
#endif

namespace hmi::platform::embedded {
namespace {
using board_storage::CreateFileResult;
using storage::StorageOperation;
using storage::StorageResult;
using storage::StorageSnapshot;
using storage::WavStatus;
constexpr std::uint32_t kStreamWav = 0x102;
constexpr std::uint32_t kFileWork = 0x103;

StorageResult mount_failure(const board_target::Storage &card) noexcept {
  return card.card_not_detected() ? StorageResult::no_media : StorageResult::mount_failed;
}

#if HMI_SD_WIFI_PROBE
constexpr std::uint32_t kProbeBaseline = 0x100;
constexpr std::uint32_t kProbeMatrix = 0x101;
#endif

bool verify_file(board_target::Storage &card) noexcept {
  constexpr std::array<std::uint8_t, 8> payload{'H', 'M', 'I', 0, 'S', 'D', 0xA5, 0x5A};
  for (unsigned slot = 0; slot < 16; ++slot) {
    // 다른 프로그램의 파일과 충돌하면 FAT 8.3 이름의 다음 후보를 사용한다.
    char name[13];
    std::snprintf(name, sizeof(name), "HMISD%02u.TMP", slot);
    const auto created = board_storage::create_file(card, name, payload.data(), payload.size());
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
  const auto current = snapshot();
  if (!task_ || !current.accepts(operation)) {
    return false;
  }
  publish_busy(current);
  // 제출자는 LVGL 태스크 하나다. 완료 전에는 새 요청을 받지 않는다.
  xTaskNotify(task_, static_cast<std::uint32_t>(operation), eSetValueWithOverwrite);
  return true;
}

bool BoardStorageAccess::request_file_work(void *context, FileWork work) noexcept {
  const auto current = snapshot();
  if (!task_ || !work || current.owner() != storage::StorageOwner::hmi ||
      current.result == StorageResult::busy) return false;
  file_context_ = context;
  file_work_ = work;
  publish_busy(current);
  xTaskNotify(task_, kFileWork, eSetValueWithOverwrite);
  return true;
}

WavStatus BoardStorageAccess::request_wav(const char *path) noexcept {
  const auto current = snapshot();
  if (!task_) {
    return WavStatus::no_card;
  }
  if (current.result == StorageResult::busy || current.usb_active) {
    return WavStatus::busy;
  }
  if (!path || std::strlen(path) >= sizeof(wav_path_)) {
    return WavStatus::missing;
  }
  std::strcpy(wav_path_, path);
  wav_.reset();
  cancel_wav_.store(false, std::memory_order_relaxed);
  publish_busy(current);
  xTaskNotify(task_, kStreamWav, eSetValueWithOverwrite);
  return WavStatus::loading;
}

void BoardStorageAccess::cancel_wav() noexcept {
  cancel_wav_.store(true, std::memory_order_release);
}

void BoardStorageAccess::stream_wav(StorageSnapshot& current) noexcept {
  if (cancel_wav_.load(std::memory_order_acquire)) {
    return;
  }
  if (!board_storage::prepare_files(board_)) {
    wav_.fail(WavStatus::no_card);
    observe_media(current, 0U);
    current.result = mount_failure(board_.storage());
    return;
  }
  const auto mounted_id = board_storage::media_id(board_.storage());
#if HMI_BOARD_JC1060P470C
  observe_media(current, mounted_id);
#endif
  errno = 0;
#if HMI_BOARD_JC1060P470C
  auto lease = board_.storage().acquire_exclusive_lease();
  auto *file = lease.open_read(wav_path_);
#else
  auto *file = board_.storage().open_read_file(wav_path_);
#endif
  if (!file && errno != ENOENT) {
    wav_.fail(WavStatus::read_failed);
  } else {
    wav_.open(file);
  }
  while (wav_.reading() && !cancel_wav_.load(std::memory_order_acquire)) {
    wav_.fill();
    // SD와 Wi-Fi가 같은 컨트롤러를 쓰므로 연속 읽기 사이에 다른 작업에 실행을 넘긴다.
    vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
  }
  wav_.close();
  const bool ended = board_storage::finish_files(board_);
  observe_media(current, ended ? mounted_id : 0U);
  if (!ended) {
    current.result = StorageResult::io_failed;
    if (!cancel_wav_.load(std::memory_order_acquire)) wav_.fail(WavStatus::read_failed);
  } else if (current.result == StorageResult::idle || current.result == StorageResult::mount_failed ||
             current.result == StorageResult::no_media) {
    current.result = StorageResult::ready;
  }
}

#if HMI_SD_WIFI_PROBE
bool BoardStorageAccess::request_probe(bool matrix) noexcept {
  const auto current = snapshot();
  if (!task_ || current.result == StorageResult::busy || current.usb_active) {
    return false;
  }
  publish_busy(current);
  xTaskNotify(task_, matrix ? kProbeMatrix : kProbeBaseline, eSetValueWithOverwrite);
  return true;
}

void BoardStorageAccess::run_probe(bool matrix) noexcept {
  using namespace hmi::diagnostics::sd_wifi;
  const struct {
    const char *name;
    CardOptions options;
  } cases[] = {
      {"normal", {20000, 4, false, true}},
      {"fat-guard", {20000, 4, true, true}},
      {"slow", {10000, 4, false, true}},
      {"one-bit", {10000, 1, false, true}},
  };
  const unsigned case_count = matrix ? std::size(cases) : 1;
  const unsigned repeats = matrix ? 2 : 3;
  unsigned successes[std::size(cases)]{};
  unsigned cutoffs[std::size(cases)]{};
  // 회차마다 조건을 바꿔 온도·트래픽 변화가 한 조건에만 집중되는 것을 줄인다.
  for (unsigned round = 1; round <= repeats; ++round) {
    for (unsigned index = 0; index < case_count; ++index) {
      const auto &test = cases[index];
      card_options = test.options;
      Serial.printf("[sd-probe] case=%s round=%u width=%u max_khz=%lu\n", test.name, round,
                    static_cast<unsigned>(card_options.width),
                    static_cast<unsigned long>(card_options.max_khz));
      const auto started = millis();
      begin_bus_sample();
      const auto result = run(StorageOperation::inspect);
      const auto stats = end_bus_sample();
      const char *outcome = result.result == StorageResult::ready ? "ok" :
                            result.result == StorageResult::no_media ? "no-media" :
                            result.result == StorageResult::mount_failed ? "mount-failed" : "io-failed";
      if (stats.guard_budget_exceeded) {
        outcome = "guard-budget";
        ++cutoffs[index];
      } else if (result.result == StorageResult::ready) {
        ++successes[index];
      }
      Serial.printf("[sd-probe] case=%s round=%u result=%s ms=%lu sd_cmds=%lu "
                    "hosted_slot=%u hosted_cmds=%lu switches=%lu total=%llu free=%llu\n",
                    test.name, round, outcome, millis() - started,
                    static_cast<unsigned long>(stats.sd_commands), static_cast<unsigned>(stats.hosted_slot),
                    static_cast<unsigned long>(stats.hosted_commands),
                    static_cast<unsigned long>(stats.slot_switches),
                    static_cast<unsigned long long>(result.total_bytes),
                    static_cast<unsigned long long>(result.free_bytes));
      if (stats.data_errors) {
        Serial.printf("[sd-probe] sd_errors=%lu first_cmd=%lu err=0x%x response=0x%08lx elapsed_us=%lu\n",
                      static_cast<unsigned long>(stats.data_errors),
                      static_cast<unsigned long>(stats.first_opcode), stats.first_error,
                      static_cast<unsigned long>(stats.first_response),
                      static_cast<unsigned long>(stats.first_elapsed_us));
      }
    }
  }
  card_options = {};
  for (unsigned index = 0; index < case_count; ++index) {
    Serial.printf("[sd-probe] summary case=%s ok=%u/%u guard_budget=%u\n", cases[index].name,
                  successes[index], repeats, cutoffs[index]);
  }
}
#endif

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

void BoardStorageAccess::publish_busy(StorageSnapshot current) noexcept {
  current.result = StorageResult::busy;
  publish(current);
}

void BoardStorageAccess::observe_media(StorageSnapshot& current, std::uint64_t id,
                                        bool rescan) noexcept {
  if (id != media_id_) {
#if HMI_BOARD_JC1060P470C
    // 이전 매체의 PCM 큐는 소비자가 정지할 때까지 보존하고 새 재생만 차단한다.
    if (wav_.status() == WavStatus::ready) wav_.fail(WavStatus::no_card);
#endif
    current.total_bytes = 0U;
    current.free_bytes = 0U;
  }
  if (id != media_id_ || rescan) ++current.media_generation;
  media_id_ = id;
  current.media_ready = id != 0U;
}

void BoardStorageAccess::worker_entry(void *context) {
  static_cast<BoardStorageAccess *>(context)->worker();
}

void BoardStorageAccess::worker() noexcept {
  StorageSnapshot current{};
  TickType_t last_usb_seen = 0;
  for (;;) {
    std::uint32_t command = 0;
    const auto wait = current.usb_active ? pdMS_TO_TICKS(100) : portMAX_DELAY;
    if (xTaskNotifyWait(0, 0, &command, wait) == pdTRUE) {
#if HMI_SD_WIFI_PROBE
      if (command == kProbeBaseline || command == kProbeMatrix) {
        run_probe(command == kProbeMatrix);
        publish(current);
        continue;
      }
#endif
      if (command == kStreamWav) {
        stream_wav(current);
        publish(current);
        continue;
      }
      if (command == kFileWork) {
        const bool mounted = board_storage::prepare_files(board_);
        const auto mounted_id = mounted ? board_storage::media_id(board_.storage()) : 0U;
        file_work_(file_context_, mounted ? &board_.storage() : nullptr);
        file_work_ = nullptr;
        file_context_ = nullptr;
        const bool still_mounted = mounted && board_.storage_ready();
        const bool ended = !mounted || board_storage::finish_files(board_);
        observe_media(current, still_mounted && ended ? mounted_id : 0U);
        if (!still_mounted) {
          current.result = mount_failure(board_.storage());
        } else if (!ended) {
          current.result = StorageResult::io_failed;
        } else {
          current.result = StorageResult::ready;
        }
        publish(current);
        continue;
      }
      const bool sharing = current.usb_active;
      const auto operation = static_cast<StorageOperation>(command);
      std::uint64_t mounted_id = 0U;
      auto result = run(operation, mounted_id);
      const auto total = result.total_bytes;
      const auto free = result.free_bytes;
      result.media_generation = current.media_generation;
      observe_media(result, mounted_id, mounted_id != 0U &&
                    (operation == StorageOperation::inspect || operation == StorageOperation::reclaim_usb));
      result.total_bytes = total;
      result.free_bytes = free;
      current = result;
      if (!sharing && current.usb_active) {
        last_usb_seen = xTaskGetTickCount();
      }
      publish(current);
    } else if (current.usb_active) {
      const auto usb = board_storage::usb_status(board_);
      const auto now = xTaskGetTickCount();
      if (usb.host_detected) last_usb_seen = now;
      const bool waiting = now - last_usb_seen < pdMS_TO_TICKS(storage::kUsbHostWaitMs);
      // UI 요청을 받아 busy를 게시한 직후에는 완료 전까지 그 상태를 덮지 않는다.
      taskENTER_CRITICAL(&snapshot_lock_);
      if (snapshot_.result != StorageResult::busy) {
        current.usb_can_release = usb.can_release;
        current.usb_io_failed = usb.io_failed;
        current.result = usb.host_detected ? StorageResult::usb_shared
                        : waiting ? StorageResult::usb_waiting
                                  : StorageResult::usb_not_connected;
        snapshot_ = current;
      }
      taskEXIT_CRITICAL(&snapshot_lock_);
    }
  }
}

StorageSnapshot BoardStorageAccess::run(StorageOperation operation, std::uint64_t& mounted_id) noexcept {
  if (operation == StorageOperation::expose_usb) {
    switch (board_storage::expose_usb(board_)) {
      case board_storage::UsbStart::ready: {
        const auto usb = board_storage::usb_status(board_);
        return {0, 0, usb.host_detected ? StorageResult::usb_shared : StorageResult::usb_waiting,
                true, usb.can_release, usb.io_failed};
      }
      case board_storage::UsbStart::card_failed: return {0, 0, mount_failure(board_.storage())};
      case board_storage::UsbStart::usb_failed: return {0, 0, StorageResult::usb_failed};
    }
  }
  if (operation == StorageOperation::reclaim_usb) {
    const auto released = board_storage::reclaim_usb(board_);
    if (released == board_storage::UsbRelease::host_busy || released == board_storage::UsbRelease::draining) {
      const auto usb = board_storage::usb_status(board_);
      return {0, 0, usb.host_detected ? StorageResult::usb_shared : StorageResult::usb_waiting,
              true, usb.can_release, usb.io_failed};
    }
    if (released == board_storage::UsbRelease::release_failed) {
      return {0, 0, StorageResult::io_failed};
    }
    if (released == board_storage::UsbRelease::mount_failed) {
      return {0, 0, mount_failure(board_.storage())};
    }
    // 성공하면 새 FAT 마운트로 용량을 다시 확인하고 파일 접근을 복구한다.
    operation = StorageOperation::inspect;
  }
  if (!board_.begin_storage()) {
    return {0, 0, mount_failure(board_.storage())};
  }
  auto &card = board_.storage();
  const auto status = board_storage::capacity(card);
  // 용량 확인은 내부에서 다시 마운트할 수 있어서 최종 FAT의 카드 ID를 읽는다.
  mounted_id = status.mounted ? board_storage::media_id(card) : 0U;
  StorageResult result = status.mounted ? StorageResult::ready :
      card.card_not_detected() ? StorageResult::no_media : StorageResult::io_failed;
  if (status.mounted && operation == StorageOperation::verify_file) {
    result = verify_file(card) ? StorageResult::verified : StorageResult::io_failed;
  }
  if (!board_storage::finish_files(board_)) {
    mounted_id = 0U;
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
