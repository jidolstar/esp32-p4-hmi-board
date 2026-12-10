#include "rx8025t.hpp"

#include <algorithm>

#include "rx8025t_calendar.hpp"

namespace hmi::boards::jc8012p4a1::internal {
namespace {

using hmi::time::DateTimeValue;
using hmi::time::RtcStatus;

constexpr std::uint8_t kAddress = 0x32;
constexpr std::uint8_t kSeconds = 0x00;
constexpr std::uint8_t kFlags = 0x0E;
constexpr std::uint8_t kControl = 0x0F;
constexpr std::uint8_t kReset = 0x01;
constexpr std::uint8_t kDefaultControl = 0x40;
constexpr std::uint8_t kVoltageFlags = rx8025t::kVoltageLow | 0x01U;
constexpr int kTimeoutMs = 20;

}  // namespace

Rx8025t::~Rx8025t() {
  if (device_) {
    i2c_master_bus_rm_device(device_);
  }
}

esp_err_t Rx8025t::ensure_device(i2c_master_bus_handle_t bus) noexcept {
  if (device_) {
    return ESP_OK;
  }
  const esp_err_t probe = i2c_master_probe(bus, kAddress, kTimeoutMs);
  if (probe != ESP_OK) {
    return probe;
  }
  i2c_device_config_t config{};
  config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  config.device_address = kAddress;
  config.scl_speed_hz = 100000;
  return i2c_master_bus_add_device(bus, &config, &device_);
}

bool Rx8025t::read_registers(std::uint8_t address, std::uint8_t *data, std::size_t size) noexcept {
  // ESP-IDF 5.5.4 I2C 예제의 결합 전송으로 RTC 주소 지정 뒤 repeated START를 발생시킨다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/examples/peripherals/i2c/i2c_basic/main/i2c_basic_example_main.c
  return i2c_master_transmit_receive(device_, &address, 1, data, size, kTimeoutMs) == ESP_OK;
}

bool Rx8025t::write_register(std::uint8_t address, std::uint8_t value) noexcept {
  const std::uint8_t bytes[]{address, value};
  return i2c_master_transmit(device_, bytes, sizeof(bytes), kTimeoutMs) == ESP_OK;
}

RtcStatus Rx8025t::read(i2c_master_bus_handle_t bus, DateTimeValue &value) noexcept {
  const auto error = ensure_device(bus);
  if (error != ESP_OK) {
    return error == ESP_ERR_NOT_FOUND ? RtcStatus::not_detected : RtcStatus::read_error;
  }
  // 초 경계를 가로지른 읽기는 버리고 한 번 더 확인한다. 부팅 때는 RTC에 쓰지 않는다.
  for (unsigned attempt = 0; attempt < 2; ++attempt) {
    std::array<std::uint8_t, kFlags + 1> data{};
    if (!read_registers(kSeconds, data.data(), data.size())) {
      return RtcStatus::read_error;
    }
    if ((data[kFlags] & rx8025t::kVoltageLow) != 0) {
      return RtcStatus::invalid;
    }
    std::uint8_t second = 0;
    if (!read_registers(kSeconds, &second, 1)) {
      return RtcStatus::read_error;
    }
    if (second == data[kSeconds]) {
      rx8025t::Calendar calendar{};
      std::copy_n(data.begin(), calendar.size(), calendar.begin());
      return rx8025t::decode(calendar, data[kFlags], value) ? RtcStatus::ready : RtcStatus::invalid;
    }
  }
  return RtcStatus::read_error;
}

RtcStatus Rx8025t::write(i2c_master_bus_handle_t bus, const DateTimeValue &value) noexcept {
  if (!hmi::time::is_valid(value)) {
    return RtcStatus::invalid;
  }
  const auto error = ensure_device(bus);
  if (error != ESP_OK) {
    return error == ESP_ERR_NOT_FOUND ? RtcStatus::not_detected : RtcStatus::write_error;
  }
  std::uint8_t flags = 0;
  if (!read_registers(kFlags, &flags, 1)) {
    return RtcStatus::write_error;
  }
  std::uint8_t control = kDefaultControl;
  if ((flags & rx8025t::kVoltageLow) != 0) {
    // 전원 손실 뒤에는 RAM, 알람, 타이머 설정도 초기화한다. VLF는 아직 유지한다.
    // 0x07부터 RAM, 분/시/요일 알람, 타이머 카운터, 확장 레지스터 순서다.
    const std::uint8_t defaults[]{0x07, 0, 0, 0, 0x01, 0, 0, 0};
    if (i2c_master_transmit(device_, defaults, sizeof(defaults), kTimeoutMs) != ESP_OK) {
      return RtcStatus::write_error;
    }
  } else if (!read_registers(kControl, &control, 1)) {
    return RtcStatus::write_error;
  }

  // RESET으로 초 미만 분주기를 초기화한다. ETM25E-01 §8.2.2에 따라 STOP 뒤 자동 해제된다.
  if (!write_register(kControl, static_cast<std::uint8_t>((control & 0xF8U) | kReset))) {
    return RtcStatus::write_error;
  }
  const auto calendar = rx8025t::encode(value);
  std::array<std::uint8_t, 1 + calendar.size()> bytes{};
  bytes[0] = kSeconds;
  std::copy(calendar.begin(), calendar.end(), bytes.begin() + 1);
  rx8025t::Calendar saved{};
  if (i2c_master_transmit(device_, bytes.data(), bytes.size(), kTimeoutMs) != ESP_OK ||
      !read_registers(kSeconds, saved.data(), saved.size()) || saved != calendar) {
    return RtcStatus::write_error;
  }
  // 달력 기록과 읽기 검증이 끝난 뒤에만 VLF와 VDET를 해제한다.
  if ((flags & kVoltageFlags) != 0 &&
      (!write_register(kFlags, 0) || !read_registers(kFlags, &flags, 1) ||
       (flags & kVoltageFlags) != 0)) {
    return RtcStatus::write_error;
  }
  return RtcStatus::ready;
}

}  // namespace hmi::boards::jc8012p4a1::internal
