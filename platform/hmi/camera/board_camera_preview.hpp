#pragma once

#include <atomic>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "hmi/camera/camera_gallery_ports.hpp"

#include "board_target.hpp"

namespace hmi::platform::embedded {

/** Board 카메라의 시작·정지를 고정 코어의 작업자에서 실행한다. UI는 읽기용 프레임을 잠시 빌린다. */
class BoardCameraPreview final : public hmi::camera::CameraPort {
 public:
  explicit BoardCameraPreview(board_target::Camera &camera) noexcept : camera_(camera) {}
  ~BoardCameraPreview() override;

  bool begin() noexcept;
  bool request_start(std::uint32_t token) noexcept override;
  bool request_capture(std::uint32_t token) noexcept override;
  bool take_completion(hmi::camera::CameraCompletion &output) noexcept override;
  hmi::camera::CameraFrameLease acquire_preview() noexcept override;
  void stop() noexcept override;

 private:
  enum class Command : std::uint8_t { idle, start, capture, stop, shutdown };
  static void entry(void *context);
  bool post(Command command, std::uint32_t token) noexcept;
  void run() noexcept;
  hmi::camera::CameraError start_stream() noexcept;
  hmi::camera::CameraFrameLease wait_for_frame() noexcept;
  hmi::camera::CameraFrameLease borrow_frame() noexcept;
  void stop_stream() noexcept;
  void drain(Command command) noexcept;

  board_target::Camera &camera_;
  TaskHandle_t task_ = nullptr;
  std::atomic<Command> command_{Command::idle};
  std::atomic<bool> draining_{false};
  std::atomic<bool> completion_ready_{false};
  std::atomic<bool> preview_ready_{false};
  // LVGL 전용이다. 제출부터 완료 수거 또는 정지까지 작업 슬롯을 점유한다.
  bool request_pending_ = false;
  std::uint32_t token_ = 0;
  hmi::camera::CameraError result_ = hmi::camera::CameraError::none;
  hmi::camera::CameraFrameLease completed_frame_{};
  TickType_t preview_since_ = 0;
  unsigned preview_count_ = 0;
};

}  // namespace hmi::platform::embedded
