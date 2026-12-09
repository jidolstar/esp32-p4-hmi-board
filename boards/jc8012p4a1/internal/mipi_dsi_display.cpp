#include "mipi_dsi_display.hpp"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <driver/ledc.h>
#include <esp_attr.h>
#include <esp_check.h>
#include <esp_lcd_panel_ops.h>

#include "jd9365_v3_init.hpp"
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
// ESP-IDF의 DMA 완료 콜백이 다음 프레임의 주소를 고른다. 제출과 경계가 겹칠 수 있어 두 갱신 신호를 기다린다.
// https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_lcd/dsi/esp_lcd_panel_dpi.c#L65-L108
constexpr unsigned kRefreshesBeforeReuse = 2;
constexpr TickType_t kRefreshTimeout = pdMS_TO_TICKS(100);

bool IRAM_ATTR on_refresh_done(esp_lcd_panel_handle_t,
                               esp_lcd_dpi_panel_event_data_t *, void *context) {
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
  // LVGL의 회전 결과는 CPU로 뒤 버퍼에 모으고 DPI에는 완성된 버퍼의 주소를 전달한다.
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

  refresh_events_ = xSemaphoreCreateCounting(kRefreshesBeforeReuse, 0);
  ESP_RETURN_ON_FALSE(refresh_events_ != nullptr, ESP_ERR_NO_MEM, kTag, "DPI refresh events");
  esp_lcd_dpi_panel_event_callbacks_t callbacks{};
  callbacks.on_refresh_done = on_refresh_done;
  return esp_lcd_dpi_panel_register_event_callbacks(panel_, &callbacks, refresh_events_);
}

MipiDsiDisplay::~MipiDsiDisplay() {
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
}

esp_err_t MipiDsiDisplay::backlight_on() {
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
  channel.duty = kMaxDuty;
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
  if (!pwm_ready_ || level < 1 || level > 10) {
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

void MipiDsiDisplay::Region::include(const Region &other) {
  x1 = std::min(x1, other.x1);
  y1 = std::min(y1, other.y1);
  x_end = std::max(x_end, other.x_end);
  y_end = std::max(y_end, other.y_end);
}

esp_err_t MipiDsiDisplay::reclaim_back_buffer() {
  if (refreshes_to_wait_ == 0) {
    return ESP_OK;
  }
  while (refreshes_to_wait_ != 0) {
    if (xSemaphoreTake(refresh_events_, kRefreshTimeout) != pdTRUE) {
      return ESP_ERR_TIMEOUT;
    }
    --refreshes_to_wait_;
  }

  // 두 버퍼의 나머지 픽셀은 이미 같다. 직전 갱신 영역만 복제해 부분 그리기를 이어 간다.
  const int offset = last_presented_.y1 * kPanelWidth + last_presented_.x1;
  auto *destination = static_cast<std::uint16_t *>(frames_[back_]) + offset;
  const auto *source = static_cast<const std::uint16_t *>(frames_[1 - back_]) + offset;
  copy_region(destination, source, last_presented_.x_end - last_presented_.x1,
              last_presented_.y_end - last_presented_.y1, kPanelWidth);
  return ESP_OK;
}

esp_err_t MipiDsiDisplay::stage(int x1, int y1, int x_end, int y_end, const void *pixels) {
  if (!pixels || x1 < 0 || y1 < 0 || x_end > kPanelWidth || y_end > kPanelHeight ||
      x1 >= x_end || y1 >= y_end) {
    return ESP_ERR_INVALID_ARG;
  }
  const esp_err_t result = reclaim_back_buffer();
  if (result != ESP_OK) {
    return result;
  }

  auto *destination = static_cast<std::uint16_t *>(frames_[back_]) + y1 * kPanelWidth + x1;
  copy_region(destination, static_cast<const std::uint16_t *>(pixels),
              x_end - x1, y_end - y1, x_end - x1);
  staged_.include({x1, y1, x_end, y_end});
  return ESP_OK;
}

esp_err_t MipiDsiDisplay::present() {
  Region cache_region = staged_;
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
  last_presented_ = staged_;
  staged_ = {};
  back_ = 1 - back_;
  return ESP_OK;
}

}  // namespace hmi::boards::jc8012p4a1::internal
