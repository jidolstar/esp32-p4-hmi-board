#include "camera/board_camera_preview.hpp"

#include <utility>

#include <esp_heap_caps.h>
#include <esp_log.h>

#include "camera.hpp"

namespace hmi::platform::embedded {
namespace {

using hmi::camera::CameraError;
using hmi::platform::board_target::CameraStartResult;
constexpr char kTag[] = "camera-preview";
constexpr std::uint32_t kTaskStackBytes = 6144;

void report_memory(const char *event) {
  ESP_LOGI(kTag, "%s psram=%zu internal=%zu dma_largest=%zu stack_free=%u", event,
           heap_caps_get_free_size(MALLOC_CAP_SPIRAM), heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
           static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
}

}  // namespace

BoardCameraPreview::~BoardCameraPreview() { drain(Command::shutdown); }

bool BoardCameraPreview::begin() noexcept {
  // ESP-IDF 인터럽트를 등록한 코어에서 해제하기 위해 카메라 작업자를 고정한다.
  return task_ || xTaskCreatePinnedToCore(entry, "camera", kTaskStackBytes, this, 2, &task_,
                                         xPortGetCoreID()) == pdPASS;
}

bool BoardCameraPreview::request_start(std::uint32_t token) noexcept {
  return !preview_ready_.load(std::memory_order_acquire) && post(Command::start, token);
}

bool BoardCameraPreview::request_capture(std::uint32_t token) noexcept {
  return preview_ready_.load(std::memory_order_acquire) && post(Command::capture, token);
}

bool BoardCameraPreview::post(Command command, std::uint32_t token) noexcept {
  if (!task_ || token == 0U || request_pending_) return false;
  request_pending_ = true;
  token_ = token;
  command_.store(command, std::memory_order_release);
  xTaskNotifyGive(task_);
  return true;
}

bool BoardCameraPreview::take_completion(hmi::camera::CameraCompletion &output) noexcept {
  if (!completion_ready_.exchange(false, std::memory_order_acq_rel)) return false;
  output = {token_, result_, std::move(completed_frame_)};
  request_pending_ = false;
  return true;
}

hmi::camera::CameraFrameLease BoardCameraPreview::acquire_preview() noexcept {
  if (!preview_ready_.load(std::memory_order_acquire)) return {};
  auto frame = borrow_frame();
  if (frame) {
    const auto now = xTaskGetTickCount();
    if (preview_count_++ == 0) preview_since_ = now;
    const auto elapsed = now - preview_since_;
    if (elapsed >= pdMS_TO_TICKS(10000)) {
      ESP_LOGI(kTag, "preview fps=%u", static_cast<unsigned>(preview_count_ * configTICK_RATE_HZ / elapsed));
      preview_count_ = 0;
    }
  }
  return frame;
}

hmi::camera::CameraFrameLease BoardCameraPreview::borrow_frame() noexcept {
  const auto frame = camera_.borrow_frame();
  if (!frame.pixels) return {};
  return {{frame.pixels, frame.bytes, frame.id, frame.width, frame.height, frame.stride_bytes},
          &camera_, [](void *owner, std::uint32_t id) noexcept {
            static_cast<board_target::Camera *>(owner)->return_frame(id);
          }};
}

void BoardCameraPreview::stop() noexcept {
  preview_count_ = 0;
  drain(Command::stop);
}

void BoardCameraPreview::drain(Command command) noexcept {
  if (!task_) return;
  draining_.store(true, std::memory_order_relaxed);
  command_.store(command, std::memory_order_release);
  xTaskNotifyGive(task_);
  // controller가 모든 대여를 돌려준 뒤 호출한다. 이미 시작 중이면 작업자가 정리까지 이어서 수행한다.
  while (draining_.load(std::memory_order_acquire)) vTaskDelay(1);
  request_pending_ = false;
  if (command == Command::shutdown) task_ = nullptr;
}

void BoardCameraPreview::entry(void *context) {
  static_cast<BoardCameraPreview *>(context)->run();
  vTaskDelete(nullptr);
}

void BoardCameraPreview::run() noexcept {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const auto command = command_.exchange(Command::idle, std::memory_order_acq_rel);
    switch (command) {
      case Command::start:
        result_ = start_stream();
        preview_ready_.store(result_ == CameraError::none, std::memory_order_release);
        completion_ready_.store(true, std::memory_order_release);
        break;
      case Command::capture:
        completed_frame_ = wait_for_frame();
        result_ = completed_frame_ ? CameraError::none : CameraError::frame_timeout;
        completion_ready_.store(true, std::memory_order_release);
        break;
      case Command::stop:
      case Command::shutdown:
        stop_stream();
        draining_.store(false, std::memory_order_release);
        if (command == Command::shutdown) return;
        break;
      case Command::idle:
        break;
    }
  }
}

CameraError BoardCameraPreview::start_stream() noexcept {
  switch (camera_.start()) {
    case CameraStartResult::probe_failed: return CameraError::probe_failed;
    case CameraStartResult::stream_failed: return CameraError::stream_failed;
    case CameraStartResult::out_of_memory: return CameraError::out_of_memory;
    case CameraStartResult::ready: break;
  }
  auto frame = wait_for_frame();
  if (frame) {
    const auto view = frame.view();
    frame.reset();
    ESP_LOGI(kTag, "first frame %u x %u stride=%zu", view.width, view.height, view.stride_bytes);
    report_memory("started");
    return CameraError::none;
  }
  ESP_LOGW(kTag, "first frame unavailable");
  if (!camera_.stop()) ESP_LOGE(kTag, "camera stop after timeout failed");
  return CameraError::frame_timeout;
}

hmi::camera::CameraFrameLease BoardCameraPreview::wait_for_frame() noexcept {
  const auto started = xTaskGetTickCount();
  while (xTaskGetTickCount() - started < pdMS_TO_TICKS(700)) {
    if (draining_.load(std::memory_order_relaxed)) break;
    auto frame = borrow_frame();
    if (frame) return frame;
    vTaskDelay(1);
  }
  return {};
}

void BoardCameraPreview::stop_stream() noexcept {
  preview_ready_.store(false, std::memory_order_release);
  completion_ready_.store(false, std::memory_order_release);
  completed_frame_.reset();
  if (!camera_.active()) return;
  if (!camera_.stop()) ESP_LOGE(kTag, "camera stop failed");
  report_memory("stopped");
}

}  // namespace hmi::platform::embedded
