#pragma once

#include <WiFi.h>
#include <esp_hosted_host_fw_ver.h>
#include <esp_wifi_remote_version.h>

#include <cstdint>

namespace hmi::platform::connectivity::detail {

// JC8012P4A1의 C6 SDIO 배선을 SDK 설정과 대조한다.
// https://github.com/profi-max/JC8012P4A1_BSP_ESP32P4/blob/864d486942f45dc5c4858dcdb4acd5d36cdb49b1/README.md#sdio-4-bit-transport-host---slave
inline constexpr std::int8_t kEspHostedClock = 18;
inline constexpr std::int8_t kEspHostedCommand = 19;
inline constexpr std::int8_t kEspHostedD0 = 14;
inline constexpr std::int8_t kEspHostedD1 = 15;
inline constexpr std::int8_t kEspHostedD2 = 16;
inline constexpr std::int8_t kEspHostedD3 = 17;
inline constexpr std::int8_t kEspHostedReset = 54;

static_assert(ESP_HOSTED_VERSION_MAJOR_1 == 2 &&
                  ESP_HOSTED_VERSION_MINOR_1 == 12 &&
                  ESP_HOSTED_VERSION_PATCH_1 == 8,
              "Review C6 companion firmware before changing ESP-Hosted");
static_assert(ESP_WIFI_REMOTE_VERSION == ESP_WIFI_REMOTE_VERSION_VAL(1, 6, 0),
              "Review Wi-Fi remote API before changing its version");
static_assert(CONFIG_ESP_HOSTED_SDIO_HOST_INTERFACE == 1 &&
                  CONFIG_ESP_HOSTED_SDIO_SLOT == 1 &&
                  CONFIG_ESP_HOSTED_SDIO_BUS_WIDTH == 4 &&
                  CONFIG_ESP_HOSTED_SDIO_CLOCK_FREQ_KHZ == 40000 &&
                  CONFIG_ESP_HOSTED_SDIO_PIN_CLK == kEspHostedClock &&
                  CONFIG_ESP_HOSTED_SDIO_PIN_CMD == kEspHostedCommand &&
                  CONFIG_ESP_HOSTED_SDIO_PIN_D0 == kEspHostedD0 &&
                  CONFIG_ESP_HOSTED_SDIO_PIN_D1 == kEspHostedD1 &&
                  CONFIG_ESP_HOSTED_SDIO_PIN_D2 == kEspHostedD2 &&
                  CONFIG_ESP_HOSTED_SDIO_PIN_D3 == kEspHostedD3 &&
                  CONFIG_ESP_HOSTED_SDIO_GPIO_RESET_SLAVE == kEspHostedReset,
              "ESP-Hosted SDIO setup must match the JC8012P4A1 wiring");

/** Wi-Fi 초기화 전에 ESP-Hosted SDIO 핀을 한 번 설정한다. */
inline bool ensure_esp_hosted_pins() noexcept {
  static bool pins_ready = false;
  if (pins_ready) {
    return true;
  }
  pins_ready = WiFi.setPins(kEspHostedClock, kEspHostedCommand, kEspHostedD0,
                            kEspHostedD1, kEspHostedD2, kEspHostedD3,
                            kEspHostedReset);
  return pins_ready;
}

}  // namespace hmi::platform::connectivity::detail
