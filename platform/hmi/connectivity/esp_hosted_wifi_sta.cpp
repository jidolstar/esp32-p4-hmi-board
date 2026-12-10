#include "connectivity/esp_hosted_wifi_sta.hpp"

#include <Arduino.h>
#include <WiFi.h>
#include <esp32-hal-hosted.h>
#include <esp_heap_caps.h>
#include <esp_hosted_host_fw_ver.h>
#include <esp_wifi.h>
#include <esp_wifi_remote_version.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <limits>
#include <new>

#include "connectivity/esp_hosted_wifi_common.hpp"

namespace hmi::platform::connectivity {
namespace {

using hmi::connectivity::WifiLinkState;
using hmi::connectivity::WifiScanBatch;
using hmi::connectivity::WifiScanEntry;
using hmi::connectivity::WifiSecurity;
using hmi::connectivity::WifiSignalSample;
using hmi::connectivity::WifiStationCredential;

bool ensure_station() {
  if (!detail::ensure_esp_hosted_pins()) {
    Serial.println("[wifi] station SDIO setup failed");
    return false;
  }
  // Arduino STA의 자체 저장을 끄고 IP 확인 후 프로필 저장소만 기록한다.
  // https://github.com/espressif/arduino-esp32/blob/3.3.9/libraries/WiFi/src/WiFiGeneric.cpp
  WiFi.persistent(false);
  // AP가 먼저 시작된 경우에도 STA 비트만 설정해 휴대폰 연결을 유지한다.
  if (!WiFi.enableSTA(true)) {
    Serial.println("[wifi] station mode start failed");
    return false;
  }
  WiFi.setAutoReconnect(false);
  const bool started = WiFi.STA.begin(false);
  if (!started) {
    Serial.println("[wifi] station begin failed");
  }
  return started;
}

WifiSecurity security_of(const wifi_auth_mode_t mode) noexcept {
  switch (mode) {
    case WIFI_AUTH_OPEN:
      return WifiSecurity::open;
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK:
      return WifiSecurity::personal;
    case WIFI_AUTH_WPA3_PSK:
      return WifiSecurity::wpa3_personal;
    default:
      return WifiSecurity::unsupported;
  }
}

/** worker가 자신의 참조를 가져 화면 취소 뒤에도 batch 정리까지 안전하게 끝난다. */
struct ScanWork {
  std::atomic<unsigned> references{1U};
  std::atomic<bool> running{true};
  std::atomic<bool> cancelled{false};
  std::atomic<unsigned> attempt{0U};
  WifiScanBatch result{};

  void release() noexcept {
    if (references.fetch_sub(1U, std::memory_order_acq_rel) == 1U) {
      delete this;
    }
  }

  static void entry(void* context) {
    auto* self = static_cast<ScanWork*>(context);
    const auto started = millis();
    self->run();
    // SDK 초기화가 조회해 둔 C6 버전을 읽어 추가 RPC 없이 검색 기준값을 남긴다.
    // https://github.com/espressif/arduino-esp32/blob/3.3.9/cores/esp32/esp32-hal-hosted.c
    std::uint32_t major = 0, minor = 0, patch = 0;
    hostedGetSlaveVersion(&major, &minor, &patch);
    const char* outcome = "failed";
    if (self->cancelled.load()) {
      outcome = "cancelled";
    } else if (self->result.succeeded) {
      outcome = self->result.count == 0U ? "empty" : "ok";
    }
    Serial.printf("[wifi] scan %s in %lu ms, attempts=%u, results=%u, min internal heap=%u, host=%u.%u.%u, C6=%u.%u.%u\n",
                  outcome,
                  millis() - started, self->attempt.load(),
                  static_cast<unsigned>(self->result.count),
                  static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                  static_cast<unsigned>(ESP_HOSTED_VERSION_MAJOR_1),
                  static_cast<unsigned>(ESP_HOSTED_VERSION_MINOR_1),
                  static_cast<unsigned>(ESP_HOSTED_VERSION_PATCH_1),
                  static_cast<unsigned>(major), static_cast<unsigned>(minor), static_cast<unsigned>(patch));
    self->running.store(false, std::memory_order_release);
    self->release();
    vTaskDeleteWithCaps(nullptr);
  }

  void run() {
    if (cancelled.load() || !ensure_station()) {
      return;
    }
    wifi_scan_config_t config{};
    // ESP-IDF 검색 목록은 레코드를 소비하거나 목록을 해제할 때 드라이버가 반환한다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_wifi/include/esp_wifi.h
    config.show_hidden = true;
    config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    config.scan_time.active.min = 120U;
    config.scan_time.active.max = 300U;
    bool saw_empty_scan = false;
    for (unsigned pass = 0U; pass < 2U && !cancelled.load(); ++pass) {
      attempt.store(pass + 1U);
      // 무응답·빈 목록이면 같은 블로킹 API로 SDK 기본 옵션을 비교한다.
      const bool use_default_config = pass != 0U;
      const auto started_at = millis();
      constexpr auto kCountUnset = std::numeric_limits<std::uint16_t>::max();
      std::uint16_t found = kCountUnset;
      const esp_err_t started = esp_wifi_scan_start(use_default_config ? nullptr : &config, true);
      const esp_err_t counted =
          started == ESP_OK ? esp_wifi_scan_get_ap_num(&found) : started;
      const bool count_available = counted == ESP_OK && found != kCountUnset;
      Serial.printf("[wifi] scan pass=%u config=%s ms=%lu start=%s count=%s aps=%d\n",
                    pass + 1U, use_default_config ? "default" : "custom",
                    millis() - started_at, esp_err_to_name(started),
                    started == ESP_OK ? esp_err_to_name(counted) : "skipped",
                    count_available ? static_cast<int>(found) : -1);
      if (cancelled.load()) {
        esp_wifi_clear_ap_list();
        return;
      }
      if (count_available && found != 0U) {
        const std::uint16_t count = std::min<std::uint16_t>(
            found, hmi::connectivity::kMaximumWifiScanEntries);
        result.entries.reset(new (std::nothrow) WifiScanEntry[count]{});
        if (!result.entries) {
          Serial.printf("[wifi] scan record allocation failed count=%u\n", static_cast<unsigned>(count));
          esp_wifi_clear_ap_list();
          return;
        }
        for (std::uint16_t index = 0U; index < count; ++index) {
          wifi_ap_record_t record{};
          const esp_err_t fetched = cancelled.load() ? ESP_ERR_INVALID_STATE : esp_wifi_scan_get_ap_record(&record);
          if (fetched != ESP_OK) {
            if (!cancelled.load()) {
              Serial.printf("[wifi] scan record index=%u error=%s\n",
                            static_cast<unsigned>(index), esp_err_to_name(fetched));
            }
            esp_wifi_clear_ap_list();
            result.entries.reset();
            return;
          }
          WifiScanEntry& item = result.entries[index];
          item.ssid_length = static_cast<std::uint8_t>(strnlen(
              reinterpret_cast<const char*>(record.ssid),
              hmi::connectivity::kMaximumSsidBytes));
          std::memcpy(item.ssid, record.ssid, item.ssid_length);
          std::memcpy(item.bssid, record.bssid, sizeof(item.bssid));
          item.rssi = record.rssi;
          item.channel = record.primary;
          item.security = security_of(record.authmode);
        }
        esp_wifi_clear_ap_list();
        result.count = count;
        result.truncated = found > count;
        result.succeeded = true;
        return;
      }
      saw_empty_scan |= count_available;
      esp_wifi_clear_ap_list();
      if (!use_default_config) {
        for (unsigned pause = 0U; pause < 25U && !cancelled.load(); ++pause) {
          delay(20U);
        }
      }
    }
    result.succeeded = saw_empty_scan;
  }
};

static_assert(sizeof(ScanWork) <= 64U,
              "RF work must not keep a scan catalog on task stack");
static_assert(sizeof(wifi_ap_record_t) <= 512U,
              "worker keeps one SDK AP record on stack at a time");

/** RSSI 조회 worker는 generation을 포함한 작은 결과 하나만 보관한다. */
struct SignalWork {
  std::atomic<unsigned> references{1U};
  std::atomic<bool> running{true};
  WifiSignalSample result{};

  void release() noexcept {
    if (references.fetch_sub(1U, std::memory_order_acq_rel) == 1U) {
      delete this;
    }
  }

  static void entry(void* context) {
    auto* self = static_cast<SignalWork*>(context);
    wifi_ap_record_t record{};
    self->result.valid = esp_wifi_sta_get_ap_info(&record) == ESP_OK;
    if (self->result.valid) {
      self->result.rssi = record.rssi;
    }
    self->running.store(false, std::memory_order_release);
    self->release();
    vTaskDeleteWithCaps(nullptr);
  }
};

static_assert(sizeof(SignalWork) <= 24U,
              "RF signal worker keeps only one sample");

}  // namespace

class EspHostedWifiSta::Impl {
 public:
  ~Impl() {
    if (event_handler_ != 0U) {
      WiFi.removeEvent(event_handler_);
    }
    if (scan_ != nullptr) {
      scan_->cancelled.store(true);
      scan_->release();
    }
    if (signal_ != nullptr) {
      signal_->release();
    }
  }

  bool begin_scan(const std::uint32_t generation) {
    if (radio_stopped_ || connection_active_.load() || scan_running()) {
      return false;
    }
    if (scan_ != nullptr) {
      scan_->release();
      scan_ = nullptr;
    }
    scan_ = new (std::nothrow) ScanWork();
    if (scan_ == nullptr) {
      return false;
    }
    scan_->result.generation = generation;
    scan_->references.fetch_add(1U);
    if (xTaskCreateWithCaps(ScanWork::entry, "wifi-scan", 4096U, scan_, 1U,
                            nullptr, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) !=
        pdPASS) {
      scan_->running.store(false);
      scan_->release();
      scan_->release();
      scan_ = nullptr;
      return false;
    }
    return true;
  }

  [[nodiscard]] bool scan_running() const {
    return scan_ != nullptr &&
           scan_->running.load(std::memory_order_acquire);
  }

  WifiScanBatch take_scan_result() {
    return scan_ != nullptr && !scan_running() ? std::move(scan_->result)
                                               : WifiScanBatch{};
  }

  void cancel_scan() {
    if (scan_ != nullptr) {
      scan_->cancelled.store(true);
    }
  }

  [[nodiscard]] unsigned scan_attempt() const {
    return scan_ == nullptr ? 0U : scan_->attempt.load();
  }

  bool begin_signal_sample(const std::uint32_t generation) {
    if (signal_sample_running() || scan_running() ||
        connection_active_.load() || !has_ip()) {
      return false;
    }
    if (signal_ != nullptr) {
      signal_->release();
      signal_ = nullptr;
    }
    signal_ = new (std::nothrow) SignalWork();
    if (signal_ == nullptr) {
      return false;
    }
    signal_->result.generation = generation;
    signal_->references.fetch_add(1U);
    if (xTaskCreateWithCaps(SignalWork::entry, "wifi-signal", 4096U, signal_,
                            1U, nullptr,
                            MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) != pdPASS) {
      signal_->running.store(false);
      signal_->release();
      signal_->release();
      signal_ = nullptr;
      return false;
    }
    return true;
  }

  [[nodiscard]] bool signal_sample_running() const {
    return signal_ != nullptr &&
           signal_->running.load(std::memory_order_acquire);
  }

  WifiSignalSample take_signal_sample() {
    if (signal_ == nullptr || signal_sample_running()) {
      return {};
    }
    const WifiSignalSample result = signal_->result;
    signal_->release();
    signal_ = nullptr;
    return result;
  }

  bool connect(const WifiStationCredential& credential) {
    if (radio_stopped_ || scan_running()) {
      Serial.println("[wifi] connect not started: radio stopped or scan active");
      return false;
    }
    if (!ensure_station()) {
      return false;
    }
    if (!ensure_event_handler()) {
      Serial.println("[wifi] connect event registration failed");
      return false;
    }
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setMinSecurity(credential.password_length != 0U ? WIFI_AUTH_WPA2_PSK
                                                         : WIFI_AUTH_OPEN);
    connection_started_ms_ = millis();
    connection_active_.store(true);
    retry_requested_.store(false);
    no_ap_retries_.store(0U);
    retry_not_before_ms_.store(connection_started_ms_);
    Serial.println("[wifi] connect requested");
    const bool started = WiFi.STA.connect(
        credential.ssid,
        credential.password_length != 0U ? credential.password : nullptr);
    if (!started) {
      Serial.println("[wifi] connect request rejected");
      connection_active_.store(false);
    }
    return started;
  }

  void disconnect() {
    const bool was_active = connection_active_.exchange(false);
    retry_requested_.store(false);
    // 화면 이탈을 막지 않도록 대기형 Arduino 호출 대신 driver에 요청만 보낸다.
    if (was_active || WiFi.STA.connected()) {
      esp_wifi_disconnect();
    }
  }

  void poll() {
    if (connection_active_.load() && retry_requested_.load() &&
        static_cast<std::int32_t>(millis() - retry_not_before_ms_.load()) >=
            0 &&
        retry_requested_.exchange(false)) {
      const esp_err_t status = esp_wifi_connect();
      Serial.printf("[wifi] connect retry=%s\n", esp_err_to_name(status));
      if (status != ESP_OK) {
        connection_active_.store(false);
      }
    }
    if (connection_active_.load() &&
        millis() - connection_started_ms_ >= 20000U) {
      Serial.println("[wifi] connect timed out before association");
      connection_active_.store(false);
    }
  }

  [[nodiscard]] WifiLinkState link_state() const {
    if (connection_active_.load()) {
      return WifiLinkState::connecting;
    }
    switch (WiFi.status()) {
      case WL_CONNECTED:
        return WifiLinkState::connected;
      case WL_NO_SSID_AVAIL:
        return WifiLinkState::no_access_point;
      case WL_CONNECT_FAILED:
        return WifiLinkState::authentication_failed;
      case WL_CONNECTION_LOST:
        return WifiLinkState::failed;
      default:
        return WifiLinkState::connecting;
    }
  }

  [[nodiscard]] bool has_ip() const {
    return WiFi.status() == WL_CONNECTED && WiFi.STA.connected() &&
           WiFi.STA.hasIP() && static_cast<std::uint32_t>(WiFi.localIP()) != 0U;
  }

  void copy_ipv4(char* output, const std::size_t capacity) const {
    if (output == nullptr || capacity == 0U) {
      return;
    }
    const auto address = WiFi.localIP();
    std::snprintf(output, capacity, "%u.%u.%u.%u", address[0], address[1],
                  address[2], address[3]);
  }

  [[nodiscard]] bool ready() const noexcept { return true; }

  bool set_radio_enabled(const bool enabled) {
    if (enabled) {
      if (!radio_stopped_) {
        return true;
      }
      // STA_START event가 Arduino STA의 started bit를 다시 세워 이후 connect가 동작한다.
      if (esp_wifi_start() != ESP_OK) {
        return false;
      }
      radio_stopped_ = false;
      return true;
    }
    if (radio_stopped_) {
      return true;
    }
    if (scan_running() || signal_sample_running()) {
      return false;
    }
    // 한 번도 시작하지 않은 무선은 이미 꺼져 있다. 초기화 전 transport에 RPC를 보내지 않는다.
    if (WiFi.getMode() == WIFI_MODE_NULL) {
      return true;
    }
    connection_active_.store(false);
    retry_requested_.store(false);
    // WiFi.mode(WIFI_OFF)는 esp_wifi_deinit와 ESP-Hosted transport 해제까지 해 매번 C6를
    // 다시 초기화해야 한다. 절전에서는 C6 무선만 멈추고 transport는 유지한다.
    if (esp_wifi_stop() != ESP_OK) {
      return false;
    }
    radio_stopped_ = true;
    return true;
  }

 private:
  bool ensure_event_handler() {
    if (event_handler_ != 0U) {
      return true;
    }
    // AP 연결과 DHCP 완료를 별도로 기록한다. 이벤트의 SSID와 주소는 기록하지 않는다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/examples/wifi/getting_started/station/main/station_example_main.c
    event_handler_ = WiFi.onEvent(
        [this](const arduino_event_id_t event,
               const arduino_event_info_t info) {
          if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
            Serial.printf("[wifi] connect associated channel=%u\n",
                          static_cast<unsigned>(info.wifi_sta_connected.channel));
            connection_active_.store(false);
            retry_requested_.store(false);
            return;
          }
          if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            Serial.println("[wifi] connect got IPv4");
            return;
          }
          if (event != ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            return;
          }
          const auto reason = info.wifi_sta_disconnected.reason;
          Serial.printf("[wifi] connect disconnected reason=%u\n", static_cast<unsigned>(reason));
          if (!connection_active_.load()) {
            return;
          }
          if (reason == WIFI_REASON_ASSOC_LEAVE) {
            retry_requested_.store(true);
          } else if (reason == WIFI_REASON_NO_AP_FOUND &&
                     no_ap_retries_.fetch_add(1U) == 0U) {
            retry_not_before_ms_.store(millis() + 1000U);
            retry_requested_.store(true);
          } else {
            retry_requested_.store(false);
            connection_active_.store(false);
          }
        });
    return event_handler_ != 0U;
  }

  ScanWork* scan_ = nullptr;
  SignalWork* signal_ = nullptr;
  wifi_event_id_t event_handler_ = 0U;
  std::atomic<bool> connection_active_{false};
  std::atomic<bool> retry_requested_{false};
  std::atomic<unsigned> no_ap_retries_{0U};
  std::atomic<std::uint32_t> retry_not_before_ms_{0U};
  std::uint32_t connection_started_ms_ = 0U;
  // 절전 정책이 esp_wifi_stop으로 무선을 멈춘 상태다. UI loop에서만 읽고 쓴다.
  bool radio_stopped_ = false;
};

EspHostedWifiSta::EspHostedWifiSta()
    : impl_(new (std::nothrow) Impl()) {}

EspHostedWifiSta::~EspHostedWifiSta() = default;

bool EspHostedWifiSta::begin_scan(const std::uint32_t generation) {
  return impl_ != nullptr && impl_->begin_scan(generation);
}

bool EspHostedWifiSta::scan_running() const {
  return impl_ != nullptr && impl_->scan_running();
}

WifiScanBatch EspHostedWifiSta::take_scan_result() {
  return impl_ != nullptr ? impl_->take_scan_result() : WifiScanBatch{};
}

void EspHostedWifiSta::cancel_scan() {
  if (impl_ != nullptr) {
    impl_->cancel_scan();
  }
}

unsigned EspHostedWifiSta::scan_attempt() const {
  return impl_ != nullptr ? impl_->scan_attempt() : 0U;
}

void EspHostedWifiSta::poll() {
  if (impl_ != nullptr) {
    impl_->poll();
  }
}

bool EspHostedWifiSta::connect(const WifiStationCredential& credential) {
  return impl_ != nullptr && impl_->connect(credential);
}

void EspHostedWifiSta::disconnect() {
  if (impl_ != nullptr) {
    impl_->disconnect();
  }
}

WifiLinkState EspHostedWifiSta::link_state() const {
  return impl_ != nullptr ? impl_->link_state() : WifiLinkState::failed;
}

bool EspHostedWifiSta::has_ip() const {
  return impl_ != nullptr && impl_->has_ip();
}

void EspHostedWifiSta::copy_ipv4(char* output,
                                 const std::size_t capacity) const {
  if (impl_ != nullptr) {
    impl_->copy_ipv4(output, capacity);
  } else if (output != nullptr && capacity != 0U) {
    output[0] = '\0';
  }
}

bool EspHostedWifiSta::begin_signal_sample(const std::uint32_t generation) {
  return impl_ != nullptr && impl_->begin_signal_sample(generation);
}

bool EspHostedWifiSta::signal_sample_running() const {
  return impl_ != nullptr && impl_->signal_sample_running();
}

WifiSignalSample EspHostedWifiSta::take_signal_sample() {
  return impl_ != nullptr ? impl_->take_signal_sample() : WifiSignalSample{};
}

bool EspHostedWifiSta::set_radio_enabled(const bool enabled) {
  return impl_ != nullptr && impl_->set_radio_enabled(enabled);
}

bool EspHostedWifiSta::ready() const noexcept { return impl_ != nullptr; }

}  // namespace hmi::platform::connectivity
