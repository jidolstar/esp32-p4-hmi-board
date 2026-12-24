#pragma once

#include <cstdint>

#include <driver/gpio.h>
#include <driver/ppa.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_io.h>
#include <esp_ldo_regulator.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "geometry.hpp"

namespace hmi::boards::jc8012p4a1::internal {

#if HMI_LCD_SCROLL_PROBE
/** 현재 프레임의 LCD 버퍼 준비 및 회전 시간이다. 단위는 마이크로초다. */
struct DisplayFrameTiming {
  std::uint32_t wait_us = 0;
  std::uint32_t copy_us = 0;
  std::uint32_t scroll_copy_us = 0;
  std::uint32_t rotate_us = 0;
  std::uint32_t rotation_wait_us = 0;
  std::uint32_t ppa_ops = 0;
  std::uint32_t async_ops = 0;
  bool copy_skipped = false;
};
#endif

/** JD9365 전원과 DSI 핸들을 소유하고, 완성된 네이티브 프레임만 화면에 제출한다. */
class MipiDsiDisplay {
 public:
  MipiDsiDisplay() = default;
  MipiDsiDisplay(const MipiDsiDisplay &) = delete;
  MipiDsiDisplay &operator=(const MipiDsiDisplay &) = delete;
  ~MipiDsiDisplay();

  esp_err_t begin();
  esp_err_t backlight_on(std::uint8_t initial_level = 10);
  /** 마지막 프레임을 제출한 뒤 PHY와 DMA 자원을 회수한다. */
  bool suspend_output();
  esp_err_t set_backlight_level(std::uint8_t level);
  // 이번 프레임이 기존 변경 영역을 전부 다시 쓰는지 판단할 때 사용한다.
  [[nodiscard]] bool redraw_covers_previous(int x1, int y1, int x_end, int y_end) const;
  void begin_frame(bool full_overwrite) { overwrite_previous_ = full_overwrite; }
#if HMI_LCD_SCROLL_REUSE
  /** 현재 앞 버퍼의 일부를 뒤 버퍼의 지정 위치에 옮긴다. 두 영역은 패널 좌표다. */
  esp_err_t stage_scroll_copy(const PanelRegion &source, const PanelRegion &destination);
#endif
  /** 끝 좌표를 제외한 영역을 회전한다. 비동기 회전 동안 입력 픽셀을 빌린다. */
  esp_err_t stage_landscape(int x1, int y1, int x_end, int y_end, const void *pixels,
                            bool allow_async);
  [[nodiscard]] bool supports_async_rotation() const noexcept {
    return ppa_ != nullptr && rotation_done_ != nullptr;
  }
  [[nodiscard]] bool rotation_pending() const noexcept { return rotation_pending_; }
  /** PPA가 입력과 출력 버퍼를 반환할 때까지 기다린다. */
  void wait_for_rotation();
  esp_err_t present();
  /** LCD 갱신 경계를 기다린다. 뒤 버퍼 동기화는 다음 프레임을 그릴 때 처리한다. */
  esp_err_t wait_for_presented_frame();
#if HMI_LCD_SCROLL_PROBE
  DisplayFrameTiming take_frame_timing() noexcept;
#endif

 private:
  bool pwm_ready_ = false;
  void release_output() noexcept;
  esp_err_t reclaim_back_buffer();
  bool transfer_with_ppa(const void *source, int source_width, int source_height,
                         const PanelRegion &input, const PanelRegion &output,
                         ppa_srm_rotation_angle_t rotation, bool asynchronous);

  esp_ldo_channel_handle_t ldo_ = nullptr;
  esp_lcd_dsi_bus_handle_t bus_ = nullptr;
  esp_lcd_panel_io_handle_t io_ = nullptr;
  esp_lcd_panel_handle_t panel_ = nullptr;
  SemaphoreHandle_t refresh_events_ = nullptr;
  SemaphoreHandle_t rotation_done_ = nullptr;
  ppa_client_handle_t ppa_ = nullptr;
  void *frames_[2]{};
  PanelRegion staged_{};
  PanelRegion last_presented_{};
  unsigned back_ = 1;
  unsigned refreshes_to_wait_ = 0;
  bool back_buffer_needs_sync_ = false;
  bool overwrite_previous_ = false;
  bool rotation_pending_ = false;
#if HMI_LCD_SCROLL_PROBE
  DisplayFrameTiming frame_timing_{};
#endif
};

}  // namespace hmi::boards::jc8012p4a1::internal
