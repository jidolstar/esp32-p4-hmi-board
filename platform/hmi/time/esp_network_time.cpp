#include "time/esp_network_time.hpp"

#include <esp_netif_sntp.h>
#include <esp_sntp.h>

#include <cstdlib>
#include <ctime>
#include <sys/time.h>

namespace hmi::platform::hmi_host::time {

std::atomic<EspNetworkTime*> EspNetworkTime::active_{nullptr};

hmi::time::SystemTimePort EspNetworkTime::system_port() noexcept {
  return {this, set_local, read_local};
}

hmi::time::NetworkTimePort EspNetworkTime::network_port() noexcept {
  return {this, request_sync, sync_generation};
}

bool EspNetworkTime::set_local(void* context,
                               const hmi::time::DateTimeValue& value) {
  auto* self = static_cast<EspNetworkTime*>(context);
  if (self == nullptr || !hmi::time::is_valid(value) ||
      !self->ensure_timezone()) {
    return false;
  }
  std::tm local{};
  local.tm_year = static_cast<int>(value.year) - 1900;
  local.tm_mon = static_cast<int>(value.month) - 1;
  local.tm_mday = value.day;
  local.tm_hour = value.hour;
  local.tm_min = value.minute;
  local.tm_sec = value.second;
  local.tm_isdst = -1;
  const std::time_t epoch = std::mktime(&local);
  if (epoch == static_cast<std::time_t>(-1)) {
    return false;
  }
  timeval system_time{epoch, 0};
  return settimeofday(&system_time, nullptr) == 0;
}

bool EspNetworkTime::read_local(void* context,
                                hmi::time::DateTimeValue& value) {
  auto* self = static_cast<EspNetworkTime*>(context);
  if (self == nullptr || !self->ensure_timezone()) {
    return false;
  }
  const std::time_t epoch = std::time(nullptr);
  std::tm local{};
  if (epoch == static_cast<std::time_t>(-1) ||
      localtime_r(&epoch, &local) == nullptr) {
    return false;
  }
  const hmi::time::DateTimeValue converted{
      static_cast<std::uint16_t>(local.tm_year + 1900),
      static_cast<std::uint8_t>(local.tm_mon + 1),
      static_cast<std::uint8_t>(local.tm_mday),
      static_cast<std::uint8_t>(local.tm_hour),
      static_cast<std::uint8_t>(local.tm_min),
      static_cast<std::uint8_t>(local.tm_sec)};
  if (!hmi::time::is_valid(converted)) {
    return false;
  }
  value = converted;
  return true;
}

bool EspNetworkTime::request_sync(void* context) {
  auto* self = static_cast<EspNetworkTime*>(context);
  if (self == nullptr || self->config_.timezone == nullptr ||
      self->config_.primary_server == nullptr || !self->ensure_timezone()) {
    return false;
  }
  EspNetworkTime* expected = nullptr;
  if (!active_.compare_exchange_strong(expected, self) && expected != self) {
    return false;
  }
  if (!self->configured_) {
    // ESP-IDF 5.5.4의 esp_netif 계층에 TCP/IP 스레드 전환을 맡긴다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_netif/lwip/esp_netif_sntp.c
    // SNTP가 시작되기 전에 정책의 주기를 설정하고, 완료는 콜백으로 받는다.
    sntp_set_sync_interval(self->config_.sync_interval_ms);
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(self->config_.primary_server);
    if (self->config_.secondary_server) {
      config.servers[1] = self->config_.secondary_server;
      config.num_of_servers = 2;
    }
    config.wait_for_sync = false;
    config.start = false;
    config.sync_cb = on_time_sync;
    if (esp_netif_sntp_init(&config) != ESP_OK) {
      return false;
    }
    self->configured_ = true;
  }
  return esp_netif_sntp_start() == ESP_OK;
}

std::uint32_t EspNetworkTime::sync_generation(void* context) {
  const auto* self = static_cast<EspNetworkTime*>(context);
  return self == nullptr
             ? 0U
             : self->generation_.load(std::memory_order_acquire);
}

void EspNetworkTime::on_time_sync(timeval*) {
  if (auto* self = active_.load(std::memory_order_acquire)) {
    self->generation_.fetch_add(1U, std::memory_order_release);
  }
}

bool EspNetworkTime::ensure_timezone() noexcept {
  if (timezone_ready_) {
    return true;
  }
  if (config_.timezone == nullptr || setenv("TZ", config_.timezone, 1) != 0) {
    return false;
  }
  tzset();
  timezone_ready_ = true;
  return true;
}

}  // namespace hmi::platform::hmi_host::time
