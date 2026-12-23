#pragma once

#include <array>
#if HMI_LCD_CACHE_SAFE
#include <new>
#include <esp_heap_caps.h>
#endif

#include <esp_cam_ctlr.h>
#include <driver/i2c_master.h>
#include <driver/isp_core.h>
#include <freertos/FreeRTOS.h>

#include "camera.hpp"
#include "internal/csi_frame_slots.hpp"

namespace hmi::boards::jc8012p4a1::internal {

/** OV02C10 스트림과 PSRAM 슬롯 2개를 소유한다. CSI ISR과 대여자는 mux로 슬롯을 중재한다. */
class MipiCsiCamera {
 public:
  explicit MipiCsiCamera(i2c_master_bus_handle_t bus) noexcept : bus_(bus) {}
  ~MipiCsiCamera();
#if HMI_LCD_CACHE_SAFE
  // 공유 DMA 인터럽트가 플래시 기록 중에도 이 상태를 참조한다.
  static void* operator new(std::size_t bytes, const std::nothrow_t&) noexcept {
    return heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }
  static void operator delete(void* ptr) noexcept { heap_caps_free(ptr); }
  static void operator delete(void* ptr, const std::nothrow_t&) noexcept { heap_caps_free(ptr); }
#endif

  CameraStartResult start() noexcept;
  CameraFrame borrow_frame() noexcept;
  void return_frame(std::uint32_t id) noexcept;
  bool stop() noexcept;
  // 시작·정지 작업자에서만 조회한다. 정리 실패로 남은 자원도 사용 중으로 본다.
  [[nodiscard]] bool active() const noexcept { return sensor_ || csi_ || isp_; }

 private:
  static bool next_buffer(esp_cam_ctlr_handle_t, esp_cam_ctlr_trans_t* trans, void* context);
  static bool complete_buffer(esp_cam_ctlr_handle_t, esp_cam_ctlr_trans_t* trans, void* context);
  bool write_register(std::uint16_t address, std::uint8_t value) noexcept;
  bool read_register(std::uint16_t address, std::uint8_t& value) noexcept;
  bool sensor_stream(bool enabled) noexcept;
  bool start_receiver() noexcept;
  bool balance_white() noexcept;
  bool release_awb() noexcept;
  CameraStartResult fail(CameraStartResult result) noexcept;

  i2c_master_bus_handle_t bus_;
  i2c_master_dev_handle_t sensor_ = nullptr;
  esp_cam_ctlr_handle_t csi_ = nullptr;
  isp_proc_handle_t isp_ = nullptr;
  isp_awb_ctlr_t awb_ = nullptr;
  std::array<std::uint8_t*, CsiFrameSlots::kCount> buffers_{};
  CsiFrameSlots slots_{};
  portMUX_TYPE slots_mux_ = portMUX_INITIALIZER_UNLOCKED;
  bool sensor_started_ = false;
  bool csi_enabled_ = false;
  bool csi_started_ = false;
  bool isp_enabled_ = false;
  bool awb_enabled_ = false;
  bool ccm_enabled_ = false;
  bool accepting_frames_ = false;
};

static_assert(sizeof(MipiCsiCamera) <= 136U, "CSI state must remain bounded");

}  // namespace hmi::boards::jc8012p4a1::internal
