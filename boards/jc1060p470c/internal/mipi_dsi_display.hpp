#pragma once

#include <cstdint>

#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_ldo_regulator.h>

#include "backlight_power_mode.hpp"

namespace hmi::boards::jc1060p470c::internal {

/**
 * JC1060P470C-I-W-Y의 JD9165 MIPI-DSI panel과 framebuffer lifetime을 소유한다.
 *
 * ESP LCD driver가 PSRAM에 할당한 RGB565 framebuffer 두 장만 사용한다. 별도
 * frame array를 만들지 않으며 UI 객체 생성은 이 객체의 책임이 아니다. light sleep
 * 동안에는 DSI bus·DPI panel을 지웠다가 다시 만들므로 framebuffer 주소가 바뀔 수 있다.
 */
class MipiDsiDisplay {
 public:
  bool begin();
  /**
   * 패널을 재운 뒤 DPI panel, DBI io, DSI bus를 지우고 패널을 reset에 둔다. framebuffer도
   * 해제되므로 호출자는 `resume_output` 전까지 그리기를 멈춰야 한다. 백라이트는 바꾸지 않는다.
   */
  bool suspend_output();
  /** 부팅과 같은 순서로 출력을 다시 만든다. 새 framebuffer 내용은 비어 있다. */
  bool resume_output();
  [[nodiscard]] bool output_ready() const noexcept { return panel_ != nullptr; }
  void set_backlight(bool on);
  /**
   * 밝기 단계 1~10을 기억하고 체감 보정된 PWM duty로 적용한다. 절전 mode가 `normal`이
   * 아니면 단계만 기억하고 출력은 절전 mode를 유지한다.
   */
  bool set_backlight_level(std::uint8_t level);
  /** 사용자 밝기 단계를 바꾸지 않고 정상·어둡게·꺼짐 출력을 선택한다. */
  bool set_backlight_power_mode(BacklightPowerMode mode);

  esp_lcd_panel_handle_t panel_handle() const;
  void *framebuffer_a() const;
  void *framebuffer_b() const;

 private:
  // bus, io, DPI panel을 만들고 패널을 reset·초기화한다. LDO와 reset GPIO는 begin이 준비한다.
  bool start_output();
  void stop_output();
  bool ensure_backlight_pwm();
  bool write_backlight_duty(std::uint8_t duty);

  esp_ldo_channel_handle_t phy_power_ = nullptr;
  esp_lcd_dsi_bus_handle_t dsi_bus_ = nullptr;
  esp_lcd_panel_io_handle_t command_io_ = nullptr;
  esp_lcd_panel_handle_t panel_ = nullptr;
  void *framebuffer_a_ = nullptr;
  void *framebuffer_b_ = nullptr;
  bool backlight_pwm_attached_ = false;
  std::uint8_t backlight_duty_ = 255U;
  // 부팅 직후 GPIO HIGH 출력과 같은 최대 밝기에서 시작한다.
  std::uint8_t backlight_level_ = 10U;
  BacklightPowerMode backlight_mode_ = BacklightPowerMode::normal;
};

}  // namespace hmi::boards::jc1060p470c::internal
