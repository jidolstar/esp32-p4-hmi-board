#pragma once

#include <cstdint>
#include <cstdio>
#include <string_view>

#include <esp_ota_ops.h>

namespace hmi::platform::hmi_host::ota {

/** USB 설치기에 실행 중인 앱의 위치를 알려준다. HMI 루프가 수신 버퍼를 소유한다. */
class BootSlotQuery {
 public:
  template <typename SerialPort>
  void poll(SerialPort& serial, const char* board_id, const char* hardware_id) {
    constexpr int read_budget = 64;
    for (int count = 0; count < read_budget && serial.available() > 0; ++count) {
      const int byte = serial.read();
      if (byte < 0) return;
      if (byte == '\n') {
        if (!overflow_ && hardware_id) {
          reply(serial, {line_, size_}, board_id, hardware_id);
        }
        size_ = 0;
        overflow_ = false;
      } else if (size_ < sizeof(line_)) {
        line_[size_++] = static_cast<char>(byte);
      } else {
        overflow_ = true;
      }
    }
  }

 private:
  static constexpr std::string_view request_prefix = "GO_BOOT_SLOT? ";
  static constexpr std::size_t nonce_length = 16;

  template <typename SerialPort>
  static void reply(SerialPort& serial, std::string_view line, const char* board_id, const char* hardware_id) {
    if (line.size() != request_prefix.size() + nonce_length || !line.starts_with(request_prefix)) return;
    const auto nonce = line.substr(request_prefix.size());
    for (const char digit : nonce) {
      if (!((digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f'))) return;
    }

    // OTA 설정값과 실제 실행 파티션은 다를 수 있으므로 IDF의 실행 파티션 API를 사용한다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/app_update/esp_ota_ops.c
    const auto* partition = esp_ota_get_running_partition();
    if (!partition || partition->type != ESP_PARTITION_TYPE_APP) return;

    char response[80];
    const int length = std::snprintf(response, sizeof(response), "\nGO_BOOT_SLOT %.*s %s %lx %s\n",
                                     static_cast<int>(nonce.size()), nonce.data(), board_id,
                                     static_cast<unsigned long>(partition->address), hardware_id);
    if (length > 0 && length < static_cast<int>(sizeof(response)) && serial.availableForWrite() >= length) {
      serial.write(reinterpret_cast<const std::uint8_t*>(response), static_cast<std::size_t>(length));
    }
  }

  char line_[request_prefix.size() + nonce_length];
  std::size_t size_ = 0;
  bool overflow_ = false;
};

}  // namespace hmi::platform::hmi_host::ota
