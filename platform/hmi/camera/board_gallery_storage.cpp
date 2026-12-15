#include "camera/board_gallery_storage.hpp"

#include <utility>

#include <esp_log.h>

#include "storage/board_storage_access.hpp"
#include "storage/board_storage.hpp"

namespace hmi::platform::embedded {

using namespace hmi::camera;

BoardGalleryStorage::BoardGalleryStorage(BoardStorageAccess &worker,
                                         board_target::Storage &storage,
                                         const char *profile_root) noexcept
    : worker_(worker), files_(storage, profile_root) {}

BoardGalleryStorage::~BoardGalleryStorage() { cancel_and_drain(); }

bool BoardGalleryStorage::request_scan(std::uint32_t token, std::size_t page_index) noexcept {
  return post({Operation::scan, token, page_index});
}

bool BoardGalleryStorage::request_save(std::uint32_t token, CameraFrameLease frame) noexcept {
  return frame && post({Operation::save, token, 0, 0, std::move(frame)});
}

bool BoardGalleryStorage::request_open(std::uint32_t token, PhotoId id) noexcept {
  return id != 0U && post({Operation::open, token, 0, id});
}

bool BoardGalleryStorage::request_delete(std::uint32_t token, PhotoId id) noexcept {
  return id != 0U && post({Operation::erase, token, 0, id});
}

bool BoardGalleryStorage::post(Request request) noexcept {
  if (request.token == 0U || working_.load(std::memory_order_acquire) ||
      done_.load(std::memory_order_acquire)) return false;
  request_ = std::move(request);
  cancelled_.store(false, std::memory_order_relaxed);
  working_.store(true, std::memory_order_release);
  if (worker_.request_file_work(this, run)) return true;
  request_ = {};
  working_.store(false, std::memory_order_release);
  return false;
}

void BoardGalleryStorage::run(void *context, board_target::Storage *card) noexcept {
  auto &self = *static_cast<BoardGalleryStorage *>(context);
  // 작업자가 종료되기 전에는 UI가 이 슬롯이나 이동 전용 프레임을 읽지 않는다.
  if (!card) self.scanned_media_ = 0;
  self.completion_.token = self.request_.token;
  self.completion_.error = card ? self.run_request(*card) : GalleryError::not_ready;
  ESP_LOGI("camera-gallery", "op=%u result=%u sd_stack_free=%u",
           static_cast<unsigned>(self.request_.operation), static_cast<unsigned>(self.completion_.error),
           static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
  self.request_ = {};
  self.done_.store(true, std::memory_order_release);
  self.working_.store(false, std::memory_order_release);
}

GalleryError BoardGalleryStorage::run_request(board_target::Storage &card) noexcept {
  if (cancelled_.load(std::memory_order_acquire)) return GalleryError::lease_busy;
  const auto media = board_storage::media_id(card);
  // 카드가 바뀌면 이전 목록의 ID로 새 카드 파일을 열거나 지우지 않는다.
  if (request_.operation != Operation::scan && media != scanned_media_) return GalleryError::not_ready;
  switch (request_.operation) {
    case Operation::scan: {
      const auto result = files_.scan(request_.page, completion_);
      scanned_media_ = result == GalleryError::none ? media : 0;
      return result;
    }
    case Operation::save:
      return jpeg_.save(std::move(request_.frame), completion_.saved_id, cancelled_);
    case Operation::open:
      return jpeg_.open(request_.id, completion_.image);
    case Operation::erase:
      return files_.erase(request_.id);
  }
  return GalleryError::invalid_file;
}

bool BoardGalleryStorage::take_completion(GalleryCompletion &output) noexcept {
  // 최종 파일 I/O와 FAT 해제가 끝난 뒤에 다음 스캔 요청을 받는다.
  if (worker_.snapshot().result == storage::StorageResult::busy ||
      !done_.exchange(false, std::memory_order_acq_rel)) return false;
  output = std::exchange(completion_, {});
  return true;
}

void BoardGalleryStorage::cancel_and_drain() noexcept {
  const bool owns_file_work = working_.load(std::memory_order_acquire) ||
                              done_.load(std::memory_order_acquire);
  cancelled_.store(true, std::memory_order_release);
  while (working_.load(std::memory_order_acquire)) vTaskDelay(1);
  // 파일 callback 뒤 FAT 해제까지 끝나야 같은 UI 입력에서 다음 작업을 넘길 수 있다.
  while (owns_file_work && worker_.snapshot().result == storage::StorageResult::busy) vTaskDelay(1);
  done_.store(false, std::memory_order_relaxed);
  completion_ = {};
}

}  // namespace hmi::platform::embedded
