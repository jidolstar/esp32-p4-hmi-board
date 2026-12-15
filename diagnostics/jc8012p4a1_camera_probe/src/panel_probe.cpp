#include "panel_probe.h"

#include <algorithm>
#include <cstdint>
#include <optional>

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "mipi_dsi_display.hpp"
#include "touch_controller.hpp"

namespace {

using namespace hmi::boards::jc8012p4a1::internal;

constexpr char kTag[] = "panel_probe";
constexpr int kMarkerSize = 96;
constexpr int kMarkerPixels = kMarkerSize * kMarkerSize;

// 진단만 보드 내부 드라이버를 직접 사용한다. CSI가 빌리는 PHY 전원은 LCD가 소유한다.
std::optional<MipiDsiDisplay> display;
std::optional<TouchController> touch;
std::uint16_t *marker = nullptr;
unsigned frame_count = 0;

esp_err_t draw_marker(std::uint16_t color) {
  std::fill_n(marker, kMarkerPixels, color);
  display->begin_frame(true);
  ESP_RETURN_ON_ERROR(display->stage_landscape(20, 20, 20 + kMarkerSize, 20 + kMarkerSize,
                                               marker, false), kTag, "LCD marker");
  return display->present();
}

}  // namespace

esp_err_t panel_probe_start(i2c_master_bus_handle_t bus) {
  display.emplace();
  touch.emplace();
  ESP_RETURN_ON_ERROR(display->begin(), kTag, "LCD start");
  ESP_RETURN_ON_ERROR(touch->begin(bus), kTag, "touch start");
  marker = static_cast<std::uint16_t *>(heap_caps_aligned_alloc(64,
      kMarkerPixels * sizeof(*marker), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  ESP_RETURN_ON_FALSE(marker, ESP_ERR_NO_MEM, kTag, "LCD marker buffer");
  ESP_RETURN_ON_ERROR(draw_marker(0x001f), kTag, "initial marker");
  return display->backlight_on();
}

esp_err_t panel_probe_frame(bool *touch_seen) {
  Point point{};
  if (!*touch_seen && touch->read(point)) {
    *touch_seen = true;
    ESP_LOGI(kTag, "touch during capture x=%d y=%d", point.x, point.y);
    return draw_marker(0x07e0);
  }
  if (!*touch_seen && ++frame_count % 15U == 0U) {
    return draw_marker(frame_count % 30U == 0U ? 0x001f : 0xffe0);
  }
  return ESP_OK;
}

void panel_probe_stop(void) {
  touch.reset();
  display.reset();
  heap_caps_free(marker);
  marker = nullptr;
}
