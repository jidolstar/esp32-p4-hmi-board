#include "mipi_dsi_display.hpp"

#include <iterator>
#include <esp_check.h>
#include <esp_lcd_panel_ops.h>

#include "jd9365_v3_init.hpp"
#include "vendor/lcd/esp_lcd_jd9365.h"

namespace hmi::boards::jc8012p4a1::internal {
namespace {

constexpr char kTag[] = "jd9365-board";
constexpr gpio_num_t kReset = GPIO_NUM_27;
constexpr gpio_num_t kBacklight = GPIO_NUM_23;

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
  // CPU 복사가 반환될 때 완료되므로 LVGL이 회전용 버퍼를 즉시 재사용할 수 있다.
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
  return esp_lcd_panel_init(panel_);
}

MipiDsiDisplay::~MipiDsiDisplay() {
  gpio_set_level(kBacklight, 0);
  if (panel_ != nullptr) {
    esp_lcd_panel_del(panel_);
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

esp_err_t MipiDsiDisplay::backlight_on() { return gpio_set_level(kBacklight, 1); }

esp_err_t MipiDsiDisplay::draw(int x1, int y1, int x_end, int y_end, const void *pixels) {
  return esp_lcd_panel_draw_bitmap(panel_, x1, y1, x_end, y_end, pixels);
}

}  // namespace hmi::boards::jc8012p4a1::internal
