#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <esp_mac.h>

namespace hmi::platform::hmi_host {

/** 공장 MAC을 서버에서 쓰는 12자리 소문자 16진수로 돌려준다. 실패하면 빈 문자열이다. */
inline std::array<char, 13> esp_hardware_id() noexcept {
  std::array<char, 13> id{};
  // ESP-IDF v5.5.4의 공장 eFuse MAC을 사용한다. Wi-Fi 인터페이스의 MAC에 의존하지 않는다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_hw_support/include/esp_mac.h
  std::array<std::uint8_t, 6> mac{};
  if (esp_efuse_mac_get_default(mac.data()) != ESP_OK) return id;
  constexpr char digits[] = "0123456789abcdef";
  for (std::size_t index = 0; index < mac.size(); ++index) {
    id[2 * index] = digits[mac[index] >> 4];
    id[2 * index + 1] = digits[mac[index] & 0x0f];
  }
  return id;
}

}  // namespace hmi::platform::hmi_host
