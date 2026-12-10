#pragma once

#include <cstddef>
#include <driver/i2c_master.h>

#include "hmi/time/rtc_time_port.hpp"

namespace hmi::boards::jc8012p4a1::internal {

/** Board의 제어 버스를 빌려 RTC 장치 핸들을 소유한다. Board 태스크에서만 호출한다. */
class Rx8025t {
 public:
  Rx8025t() = default;
  Rx8025t(const Rx8025t &) = delete;
  Rx8025t &operator=(const Rx8025t &) = delete;
  ~Rx8025t();

  hmi::time::RtcStatus read(i2c_master_bus_handle_t bus, hmi::time::DateTimeValue &value) noexcept;
  hmi::time::RtcStatus write(i2c_master_bus_handle_t bus,
                            const hmi::time::DateTimeValue &value) noexcept;

 private:
  esp_err_t ensure_device(i2c_master_bus_handle_t bus) noexcept;
  bool read_registers(std::uint8_t address, std::uint8_t *data, std::size_t size) noexcept;
  bool write_register(std::uint8_t address, std::uint8_t value) noexcept;

  i2c_master_dev_handle_t device_ = nullptr;
};

}  // namespace hmi::boards::jc8012p4a1::internal
