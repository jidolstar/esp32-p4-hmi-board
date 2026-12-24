#include "mipi_dsi_display.hpp"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <driver/ledc.h>
#include <esp_attr.h>
#include <esp_check.h>
#include <esp_lcd_panel_ops.h>
#if HMI_LCD_SCROLL_PROBE
#include <esp_timer.h>
#endif

#include "jd9365_v3_init.hpp"
#include "rgb565_rotation.hpp"
#include "vendor/lcd/esp_lcd_jd9365.h"

namespace hmi::boards::jc8012p4a1::internal {
namespace {

constexpr char kTag[] = "jd9365-board";
constexpr gpio_num_t kReset = GPIO_NUM_27;
constexpr gpio_num_t kBacklight = GPIO_NUM_23;
constexpr auto kPwmMode = LEDC_LOW_SPEED_MODE;
constexpr auto kPwmTimer = LEDC_TIMER_0;
constexpr auto kPwmChannel = LEDC_CHANNEL_0;
constexpr unsigned kMaxDuty = (1U << 10) - 1U;
constexpr auto kFrameBytes = kPanelWidth * kPanelHeight * sizeof(std::uint16_t);
// ESP-IDF의 DMA 완료 콜백이 다음 프레임의 주소를 고른다. 제출과 경계가 겹칠 수 있어 두 갱신 신호를 기다린다.
// https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_lcd/dsi/esp_lcd_panel_dpi.c#L65-L108
constexpr unsigned kRefreshesBeforeReuse = 2;
constexpr TickType_t kRefreshTimeout = pdMS_TO_TICKS(100);

#if HMI_LCD_CACHE_SAFE
// DSI 인터럽트에서 쓰는 세마포어는 플래시 캐시가 꺼진 동안에도 읽을 수 있어야 한다.
DRAM_ATTR StaticSemaphore_t refresh_events_buffer;
#endif

bool IRAM_ATTR on_refresh_done(esp_lcd_panel_handle_t,
                               esp_lcd_dpi_panel_event_data_t *, void *context) {
  BaseType_t awakened = pdFALSE;
  xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(context), &awakened);
  return awakened == pdTRUE;
}

bool IRAM_ATTR on_rotation_done(ppa_client_handle_t, ppa_event_data_t *, void *context) {
  if (context == nullptr) {
    return false;
  }
  BaseType_t awakened = pdFALSE;
  xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(context), &awakened);
  return awakened == pdTRUE;
}

// 영역 픽셀은 연속 배열이지만 프레임에는 패널 전체 너비의 행 간격이 있다.
void copy_region(std::uint16_t *destination, const std::uint16_t *source,
                 int width, int height, int source_stride) {
  for (int row = 0; row < height; ++row) {
    std::memcpy(destination + row * kPanelWidth, source + row * source_stride,
                width * sizeof(*source));
  }
}

}  // namespace

esp_err_t MipiDsiDisplay::begin() {
  esp_ldo_channel_config_t power{};
  power.chan_id = 3;
  power.voltage_mv = 2500;
  ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&power, &ldo_), kTag, "DSI PHY power");
  ESP_RETURN_ON_ERROR(gpio_set_direction(kBacklight, GPIO_MODE_OUTPUT), kTag, "backlight GPIO");
  ESP_RETURN_ON_ERROR(gpio_set_level(kBacklight, 0), kTag, "backlight disable");

  esp_lcd_dsi_bus_config_t bus{};
  bus.num_data_lanes = 2;
  bus.phy_clk_src = MIPI_DSI_PHY_PLLREF_CLK_SRC_XTAL;
  bus.lane_bit_rate_mbps = 840;
  ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bus, &bus_), kTag, "DSI bus");
  const esp_lcd_dbi_io_config_t io = JD9365_PANEL_IO_DBI_CONFIG();
  ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(bus_, &io, &io_), kTag, "DBI IO");

  esp_lcd_dpi_panel_config_t dpi = JD9365_800_1280_PANEL_60HZ_DPI_CONFIG(
      LCD_COLOR_PIXEL_FORMAT_RGB565);
  // 240 MHz PLL의 3분주인 80 MHz를 쓰고, 70 MHz에서 880픽셀이던 행 주기를 유지한다.
  dpi.dpi_clock_freq_mhz = 80;
  dpi.video_timing.hsync_front_porch = 166;
  dpi.video_timing.vsync_back_porch = 10;
  dpi.video_timing.vsync_front_porch = 30;
  // PPA로 가로 렌더링 조각을 뒤 버퍼에 모으고 DPI에는 완성된 버퍼 주소를 전달한다.
  dpi.num_fbs = 2;
  dpi.flags.use_dma2d = false;
  jd9365_vendor_config_t vendor{};
  vendor.init_cmds = kJd9365V3Init.data();
  vendor.init_cmds_size = std::size(kJd9365V3Init);
  vendor.mipi_config.dsi_bus = bus_;
  vendor.mipi_config.dpi_config = &dpi;
  vendor.mipi_config.lane_num = bus.num_data_lanes;
  esp_lcd_panel_dev_config_t device{};
  device.reset_gpio_num = kReset;
  device.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  device.bits_per_pixel = 16;
  device.vendor_config = &vendor;

  ESP_RETURN_ON_ERROR(esp_lcd_new_panel_jd9365(io_, &device, &panel_), kTag, "panel create");
  ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel_), kTag, "panel reset");
  ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel_), kTag, "panel init");
  ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_get_frame_buffer(panel_, 2, &frames_[0], &frames_[1]),
                      kTag, "DPI frame buffers");

#if HMI_LCD_CACHE_SAFE
  refresh_events_ = xSemaphoreCreateCountingStatic(kRefreshesBeforeReuse, 0, &refresh_events_buffer);
#else
  refresh_events_ = xSemaphoreCreateCounting(kRefreshesBeforeReuse, 0);
#endif
  ESP_RETURN_ON_FALSE(refresh_events_ != nullptr, ESP_ERR_NO_MEM, kTag, "DPI refresh events");
  esp_lcd_dpi_panel_event_callbacks_t callbacks{};
  callbacks.on_refresh_done = on_refresh_done;
  ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_register_event_callbacks(panel_, &callbacks, refresh_events_),
                      kTag, "DPI refresh callback");
  // LCD 스캔아웃이 PSRAM 대역폭을 함께 쓰므로 최대 버스트보다 작은 64바이트를 사용한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_driver_ppa/include/driver/ppa.h
  ppa_client_config_t ppa_config{};
  ppa_config.oper_type = PPA_OPERATION_SRM;
  ppa_config.max_pending_trans_num = 1;
  ppa_config.data_burst_length = PPA_DATA_BURST_LENGTH_64;
  if (const auto result = ppa_register_client(&ppa_config, &ppa_); result != ESP_OK) {
    ppa_ = nullptr;
    ESP_LOGW(kTag, "PPA unavailable, using CPU: %s", esp_err_to_name(result));
  }
  if (ppa_ != nullptr) {
    rotation_done_ = xSemaphoreCreateBinary();
    if (rotation_done_ != nullptr) {
      const ppa_event_callbacks_t ppa_callbacks{on_rotation_done};
      if (ppa_client_register_event_callbacks(ppa_, &ppa_callbacks) != ESP_OK) {
        vSemaphoreDelete(rotation_done_);
        rotation_done_ = nullptr;
      }
    }
  }
  return ESP_OK;
}

MipiDsiDisplay::~MipiDsiDisplay() { release_output(); }

bool MipiDsiDisplay::suspend_output() {
  if (!panel_ || reclaim_back_buffer() != ESP_OK) return false;
  wait_for_rotation();
  // JD9365는 DCS display off 뒤 sleep-in을 받는다. 복귀 시 V3 초기화 표로 다시 연다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_lcd/include/esp_lcd_panel_commands.h
  if (esp_lcd_panel_io_tx_param(io_, 0x28, nullptr, 0) != ESP_OK) return false;
  if (esp_lcd_panel_io_tx_param(io_, 0x10, nullptr, 0) != ESP_OK) {
    esp_lcd_panel_io_tx_param(io_, 0x29, nullptr, 0);
    return false;
  }
  vTaskDelay(pdMS_TO_TICKS(120));
  release_output();
  // 패널 삭제 시 reset GPIO가 초기화되므로 출력 모드를 다시 설정한다.
  if (gpio_set_direction(kReset, GPIO_MODE_OUTPUT) != ESP_OK ||
      gpio_set_level(kReset, 0) != ESP_OK) {
    ESP_LOGW(kTag, "panel reset could not be held low during sleep");
  }
  return true;
}

void MipiDsiDisplay::release_output() noexcept {
  wait_for_rotation();
  if (ppa_ != nullptr) {
    ppa_unregister_client(ppa_);
  }
  if (rotation_done_ != nullptr) {
    vSemaphoreDelete(rotation_done_);
  }
  if (pwm_ready_) {
    ledc_stop(kPwmMode, kPwmChannel, 0);
    ledc_timer_pause(kPwmMode, kPwmTimer);
    ledc_timer_config_t timer{};
    timer.speed_mode = kPwmMode;
    timer.timer_num = kPwmTimer;
    timer.deconfigure = true;
    ledc_timer_config(&timer);
  }
  gpio_set_level(kBacklight, 0);
  if (panel_ != nullptr) {
    esp_lcd_panel_del(panel_);
  }
  if (refresh_events_ != nullptr) {
    vSemaphoreDelete(refresh_events_);
  }
  if (io_ != nullptr) {
    esp_lcd_panel_io_del(io_);
  }
  if (bus_ != nullptr) {
    esp_lcd_del_dsi_bus(bus_);
  }
  if (ldo_ != nullptr) {
    esp_ldo_release_channel(ldo_);
  }
  ppa_ = nullptr;
  rotation_done_ = nullptr;
  refresh_events_ = nullptr;
  pwm_ready_ = false;
  panel_ = nullptr;
  io_ = nullptr;
  bus_ = nullptr;
  ldo_ = nullptr;
  frames_[0] = frames_[1] = nullptr;
  staged_ = {};
  last_presented_ = {};
  back_ = 1;
  refreshes_to_wait_ = 0;
  back_buffer_needs_sync_ = false;
  overwrite_previous_ = false;
}

esp_err_t MipiDsiDisplay::backlight_on(std::uint8_t initial_level) {
  // ESP32-P4 저속 LEDC와 10비트 PWM을 구성하고 패널 준비 뒤 점등한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/examples/peripherals/ledc/ledc_basic/main/ledc_basic_example_main.c
  ledc_timer_config_t timer{};
  timer.speed_mode = kPwmMode;
  timer.duty_resolution = LEDC_TIMER_10_BIT;
  timer.timer_num = kPwmTimer;
  timer.freq_hz = 5000;
  timer.clk_cfg = LEDC_AUTO_CLK;
  ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), kTag, "backlight timer");
  ledc_channel_config_t channel{};
  channel.gpio_num = kBacklight;
  channel.speed_mode = kPwmMode;
  channel.channel = kPwmChannel;
  channel.timer_sel = kPwmTimer;
  channel.duty = kMaxDuty * initial_level / 10;
  const esp_err_t result = ledc_channel_config(&channel);
  pwm_ready_ = result == ESP_OK;
  if (!pwm_ready_) {
    ledc_timer_pause(kPwmMode, kPwmTimer);
    timer.deconfigure = true;
    ledc_timer_config(&timer);
  }
  return result;
}

esp_err_t MipiDsiDisplay::set_backlight_level(std::uint8_t level) {
  if (!pwm_ready_ || level > 10) {
    return ESP_ERR_INVALID_ARG;
  }
  // Board 초기화와 LVGL 이벤트는 같은 태스크에서 실행된다. LEDC의 소프트웨어
  // 갱신 경로로 듀티를 설정한 뒤 다음 PWM 주기부터 반영한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/docs/en/api-reference/peripherals/ledc.rst
  ESP_RETURN_ON_ERROR(ledc_set_duty(kPwmMode, kPwmChannel, kMaxDuty * level / 10),
                      kTag, "set backlight duty");
  ESP_RETURN_ON_ERROR(ledc_update_duty(kPwmMode, kPwmChannel), kTag, "update backlight duty");
  return ESP_OK;
}

bool MipiDsiDisplay::redraw_covers_previous(int x1, int y1, int x_end, int y_end) const {
  return landscape_to_panel(x1, y1, x_end, y_end).covers(last_presented_);
}

bool MipiDsiDisplay::transfer_with_ppa(const void *source, int source_width, int source_height,
                                       const PanelRegion &input, const PanelRegion &output,
                                       ppa_srm_rotation_angle_t rotation, bool asynchronous) {
  if (ppa_ == nullptr) {
    return false;
  }
  // SRM은 입력을 write-back하고 출력 행의 캐시를 무효화한다. PPA 경로에서 뒤 버퍼는
  // DMA로만 쓴다. 실패 후에는 CPU로만 써서 다음 DMA가 더티 캐시를 지우지 않게 한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_driver_ppa/src/ppa_srm.c#L237-L251
  ppa_srm_oper_config_t config{};
  config.in.buffer = source;
  config.in.pic_w = source_width;
  config.in.pic_h = source_height;
  config.in.block_w = input.x_end - input.x1;
  config.in.block_h = input.y_end - input.y1;
  config.in.block_offset_x = input.x1;
  config.in.block_offset_y = input.y1;
  config.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
  config.out.buffer = frames_[back_];
  config.out.buffer_size = kFrameBytes;
  config.out.pic_w = kPanelWidth;
  config.out.pic_h = kPanelHeight;
  config.out.block_offset_x = output.x1;
  config.out.block_offset_y = output.y1;
  config.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
  config.rotation_angle = rotation;
  config.scale_x = 1.0F;
  config.scale_y = 1.0F;
  // 완료 콜백은 드라이버가 전송 슬롯을 반환한 뒤 호출된다. 동기 작업에는 신호를 보내지 않는다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_driver_ppa/src/ppa_core.c#L429-L471
  config.mode = asynchronous ? PPA_TRANS_MODE_NON_BLOCKING : PPA_TRANS_MODE_BLOCKING;
  config.user_data = asynchronous ? rotation_done_ : nullptr;

  const auto result = ppa_do_scale_rotate_mirror(ppa_, &config);
  if (result == ESP_OK) {
#if HMI_LCD_SCROLL_PROBE
    ++frame_timing_.ppa_ops;
#endif
    return true;
  }
  ESP_LOGW(kTag, "PPA transfer failed, using CPU: %s", esp_err_to_name(result));
  ppa_unregister_client(ppa_);
  ppa_ = nullptr;
  return false;
}

esp_err_t MipiDsiDisplay::wait_for_presented_frame() {
  while (refreshes_to_wait_ != 0) {
    if (xSemaphoreTake(refresh_events_, kRefreshTimeout) != pdTRUE) {
      return ESP_ERR_TIMEOUT;
    }
    --refreshes_to_wait_;
  }
  return ESP_OK;
}

esp_err_t MipiDsiDisplay::reclaim_back_buffer() {
  if (!back_buffer_needs_sync_) return ESP_OK;
#if HMI_LCD_SCROLL_PROBE
  const auto wait_started = esp_timer_get_time();
#endif
  const auto result = wait_for_presented_frame();
  if (result != ESP_OK) return result;
#if HMI_LCD_SCROLL_PROBE
  const auto copy_started = esp_timer_get_time();
  frame_timing_.wait_us += static_cast<std::uint32_t>(copy_started - wait_started);
#endif
  // 첫 부팅의 화면 확인이 갱신 신호를 먼저 소비할 수 있다. 복사 여부는 다음 그리기 영역으로 판단한다.
  back_buffer_needs_sync_ = false;

  // 재사용 대기는 항상 수행한다. 이미 결과가 그려질 픽셀만 앞 버퍼에서 복제하지 않는다.
  if (overwrite_previous_) {
#if HMI_LCD_SCROLL_PROBE
    frame_timing_.copy_skipped = true;
#endif
    return ESP_OK;
  }

  // 두 버퍼의 나머지 픽셀은 이미 같다. 직전 갱신 영역만 복제해 부분 그리기를 이어 간다.
  if (!transfer_with_ppa(frames_[1 - back_], kPanelWidth, kPanelHeight,
                         last_presented_, last_presented_, PPA_SRM_ROTATION_ANGLE_0, false)) {
    const int offset = last_presented_.y1 * kPanelWidth + last_presented_.x1;
    auto *destination = static_cast<std::uint16_t *>(frames_[back_]) + offset;
    const auto *source = static_cast<const std::uint16_t *>(frames_[1 - back_]) + offset;
    copy_region(destination, source, last_presented_.x_end - last_presented_.x1,
                last_presented_.y_end - last_presented_.y1, kPanelWidth);
  }
#if HMI_LCD_SCROLL_PROBE
  frame_timing_.copy_us += static_cast<std::uint32_t>(esp_timer_get_time() - copy_started);
#endif
  return ESP_OK;
}

#if HMI_LCD_SCROLL_REUSE
esp_err_t MipiDsiDisplay::stage_scroll_copy(const PanelRegion &source, const PanelRegion &destination) {
  const auto result = reclaim_back_buffer();
  if (result != ESP_OK) {
    return result;
  }
#if HMI_LCD_SCROLL_PROBE
  const auto started = esp_timer_get_time();
#endif
  // 같은 해상도의 서로 다른 DPI 버퍼 사이에서 SRM 배율 1, 회전 0으로 블록을 옮긴다.
  // 기존 회전과 같은 DMA/CPU 전환 정책을 써서 PSRAM 출력 캐시와 쓰기 순서를 지킨다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_driver_ppa/src/ppa_srm.c#L198-L251
  if (!transfer_with_ppa(frames_[1 - back_], kPanelWidth, kPanelHeight,
                         source, destination, PPA_SRM_ROTATION_ANGLE_0, false)) {
    const int from = source.y1 * kPanelWidth + source.x1;
    const int to = destination.y1 * kPanelWidth + destination.x1;
    copy_region(static_cast<std::uint16_t *>(frames_[back_]) + to,
                static_cast<const std::uint16_t *>(frames_[1 - back_]) + from,
                source.x_end - source.x1, source.y_end - source.y1, kPanelWidth);
  }
  staged_.include(destination);
#if HMI_LCD_SCROLL_PROBE
  frame_timing_.scroll_copy_us = static_cast<std::uint32_t>(esp_timer_get_time() - started);
#endif
  return ESP_OK;
}
#endif

esp_err_t MipiDsiDisplay::stage_landscape(int x1, int y1, int x_end, int y_end,
                                          const void *pixels, bool allow_async) {
  if (!pixels || x1 < 0 || y1 < 0 || x_end > kPanelHeight || y_end > kPanelWidth ||
      x1 >= x_end || y1 >= y_end) {
    return ESP_ERR_INVALID_ARG;
  }
  const esp_err_t result = reclaim_back_buffer();
  if (result != ESP_OK) {
    return result;
  }

  // LVGL 270도 회전과 같은 좌표 범위를 바로 패널 버퍼에 기록한다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_refr.c#L1203-L1246
  const auto panel = landscape_to_panel(x1, y1, x_end, y_end);
  const int width = x_end - x1;
  const int height = y_end - y1;
#if HMI_LCD_SCROLL_PROBE
  const auto rotation_started = esp_timer_get_time();
#endif
  // LVGL의 270도 좌표는 픽셀 기준 시계 방향 90도다. PPA 열거형은 반시계 방향을 사용한다.
  const bool asynchronous = allow_async && supports_async_rotation();
  if (transfer_with_ppa(pixels, width, height, {0, 0, width, height}, panel,
                        PPA_SRM_ROTATION_ANGLE_270, asynchronous)) {
    rotation_pending_ = asynchronous;
#if HMI_LCD_SCROLL_PROBE
    frame_timing_.async_ops += asynchronous;
#endif
  } else {
    auto *destination = static_cast<std::uint16_t *>(frames_[back_]) +
                        panel.y1 * kPanelWidth + panel.x1;
    rotate_rgb565_to_panel(destination, pixels, width, height, kPanelWidth);
  }
#if HMI_LCD_SCROLL_PROBE
  frame_timing_.rotate_us += static_cast<std::uint32_t>(esp_timer_get_time() - rotation_started);
#endif
  staged_.include(panel);
  return ESP_OK;
}

void MipiDsiDisplay::wait_for_rotation() {
  if (!rotation_pending_) {
    return;
  }
#if HMI_LCD_SCROLL_PROBE
  const auto wait_started = esp_timer_get_time();
#endif
  // PPA 완료 신호 전에는 두 버퍼 모두 재사용할 수 없다. 동기 PPA와 같은 완료 조건을 쓴다.
  xSemaphoreTake(rotation_done_, portMAX_DELAY);
  rotation_pending_ = false;
#if HMI_LCD_SCROLL_PROBE
  const auto waited = static_cast<std::uint32_t>(esp_timer_get_time() - wait_started);
  frame_timing_.rotate_us += waited;
  frame_timing_.rotation_wait_us += waited;
#endif
}

esp_err_t MipiDsiDisplay::present() {
  if (rotation_pending_ || (overwrite_previous_ && !staged_.covers(last_presented_))) {
    return ESP_ERR_INVALID_STATE;
  }
  auto cache_region = staged_;
  cache_region.include(last_presented_);
  // ESP-IDF dpi_panel_draw_bitmap()은 내부 버퍼 포인터를 받으면 지정된 행만 캐시에 반영한다.
  // 새 픽셀을 그린 행과 이전 프레임에서 복제한 행을 함께 제출한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_lcd/dsi/esp_lcd_panel_dpi.c#L450-L489
  const esp_err_t result = esp_lcd_panel_draw_bitmap(
      panel_, cache_region.x1, cache_region.y1, cache_region.x_end,
      cache_region.y_end, frames_[back_]);
  if (result != ESP_OK) {
    return result;
  }
  // 제출 이전 신호를 버린다. 제출과 첫 경계가 겹쳐도 이전 버퍼를 일찍 쓰지 않는다.
  for (unsigned index = 0; index < kRefreshesBeforeReuse; ++index) {
    xSemaphoreTake(refresh_events_, 0);
  }
  refreshes_to_wait_ = kRefreshesBeforeReuse;
  back_buffer_needs_sync_ = true;
  last_presented_ = staged_;
  staged_ = {};
  back_ = 1 - back_;
  return ESP_OK;
}

#if HMI_LCD_SCROLL_PROBE
DisplayFrameTiming MipiDsiDisplay::take_frame_timing() noexcept {
  const auto timing = frame_timing_;
  frame_timing_ = {};
  return timing;
}
#endif

}  // namespace hmi::boards::jc8012p4a1::internal
