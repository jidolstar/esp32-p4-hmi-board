#pragma once

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string_view>

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/sha256.h>

#include "hmi/goapi/ota_install.hpp"
#if HMI_LCD_CACHE_SAFE && HMI_BOARD_JC8012P4A1
#include <cinttypes>
#include <esp_timer.h>
#include "../display/flash_scanout.h"
#endif

namespace hmi::platform::hmi_host::ota {

/** 설치 작업자는 HTTPS 스트림과 플래시 핸들을 소유한다. UI에는 진행 스냅샷만 공유한다. */
class EspOtaInstaller {
 public:
  [[nodiscard]] const goapi::OtaInstallPort& port() const noexcept { return port_; }

 private:
  using Request = goapi::OtaInstallRequest;
  using Progress = goapi::OtaProgress;
  using Phase = goapi::OtaPhase;
  using Error = goapi::OtaError;

  /** 한 설치 시도의 자원이다. 중간에 돌아오면 부팅 대상을 수정하지 않고 핸들을 정리한다. */
  class Attempt {
   public:
    explicit Attempt(EspOtaInstaller& owner) noexcept : owner_(owner) {
#if HMI_LCD_CACHE_SAFE && HMI_BOARD_JC8012P4A1
      hmi_scanout_trace(true);
      window_started_ = esp_timer_get_time();
#endif
    }
    ~Attempt() {
      if (write_open_) esp_ota_abort(handle_);
      close_download();
#if HMI_LCD_CACHE_SAFE && HMI_BOARD_JC8012P4A1
      log_window();
      hmi_scanout_trace(false);
#endif
    }

    bool select_inactive_slot(std::uint32_t bytes) noexcept {
      // 실행 슬롯과 지정 슬롯이 다르면 비활성 슬롯의 안전한 기록을 보장할 수 없다.
      // https://github.com/espressif/esp-idf/blob/v5.5.4/components/app_update/esp_ota_ops.c
      const auto *running = esp_ota_get_running_partition();
      const auto *boot = esp_ota_get_boot_partition();
      if (!running || !boot || running->address != boot->address) return false;
      if (running->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
          running->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_1) return false;
      const auto other = running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 ?
          ESP_PARTITION_SUBTYPE_APP_OTA_1 : ESP_PARTITION_SUBTYPE_APP_OTA_0;
      target_ = esp_partition_find_first(ESP_PARTITION_TYPE_APP, other, nullptr);
      return target_ && target_->address != running->address && bytes <= target_->size;
    }

    bool open_download(const Request& request) noexcept {
      // POST는 파일 크기 확인 뒤 스트리밍하고, 다른 호스트로의 redirect는 따라가지 않는다.
      // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_http_client/esp_http_client.c
      esp_http_client_config_t config{};
      config.url = request.url;
      config.method = HTTP_METHOD_POST;
      config.crt_bundle_attach = esp_crt_bundle_attach;
      config.timeout_ms = kSocketTimeoutMs;
      config.buffer_size = 4096;
      config.disable_auto_redirect = true;
      client_ = esp_http_client_init(&config);
      if (!client_ || esp_http_client_set_header(client_, "Content-Type", "application/json") != ESP_OK ||
          esp_http_client_set_header(client_, "Accept", "application/octet-stream") != ESP_OK) return false;
      const auto length = static_cast<int>(std::strlen(request.body));
      return esp_http_client_open(client_, length) == ESP_OK &&
          esp_http_client_write(client_, request.body, length) == length &&
          esp_http_client_fetch_headers(client_) == request.size &&
          esp_http_client_get_status_code(client_) == 200;
    }

    int read_download(std::span<std::uint8_t> bytes) noexcept {
      const auto now = xTaskGetTickCount();
      if (now - started_ >= pdMS_TO_TICKS(kDownloadTimeoutMs)) return -1;
      return esp_http_client_read(client_, reinterpret_cast<char*>(bytes.data()), static_cast<int>(bytes.size()));
    }

    bool download_complete() noexcept {
      const bool complete = esp_http_client_is_complete_data_received(client_);
      close_download();
      return complete;
    }

    bool begin_write(std::uint32_t) noexcept {
      write_open_ = flash_call("begin", [&] {
        return esp_ota_begin(target_, OTA_WITH_SEQUENTIAL_WRITES, &handle_);
      }) == ESP_OK;
      return write_open_;
    }

    bool write(std::span<std::uint8_t> bytes) noexcept {
      const auto result = flash_call("write", [&] { return esp_ota_write(handle_, bytes.data(), bytes.size()); });
#if HMI_LCD_CACHE_SAFE && HMI_BOARD_JC8012P4A1
      // 연속 기록 시 LCD 태스크가 다음 진행률 프레임을 제출할 시간을 준다.
      bytes_since_yield_ += bytes.size();
      if (bytes_since_yield_ >= 32U * 1024U) {
        bytes_since_yield_ = 0;
        vTaskDelay(1);
      }
#endif
      return result == ESP_OK;
    }

    bool finish_write() noexcept {
      write_open_ = false;
      return flash_call("end", [&] { return esp_ota_end(handle_); }) == ESP_OK;
    }

    bool verify_written(const Request& request, std::span<std::uint8_t> buffer) noexcept {
      // 이미지 전체의 파일 SHA-256과 GO 제품 식별자를 실제 기록된 바이트에서 확인한다.
      mbedtls_sha256_context hash;
      mbedtls_sha256_init(&hash);
      bool ok = mbedtls_sha256_starts(&hash, 0) == 0;
      const std::string_view marker(request.image_marker);
      std::size_t matched = 0;
      for (std::size_t offset = 0; ok && offset < request.size;) {
        const auto length = std::min<std::size_t>(buffer.size(), request.size - offset);
        ok = flash_call("readback", [&] { return esp_partition_read(target_, offset, buffer.data(), length); }) == ESP_OK &&
            mbedtls_sha256_update(&hash, buffer.data(), length) == 0;
        if (!ok) break;
        for (std::size_t i = 0; i < length && matched < marker.size(); ++i) {
          const char ch = static_cast<char>(buffer[i]);
          // HMI_RELEASE 식별자 안에는 시작 문자와 같은 H가 반복되지 않는다.
          matched = ch == marker[matched] ? matched + 1 : ch == marker.front() ? 1 : 0;
        }
        offset += length;
      }
      goapi::OtaDigest digest{};
      ok = ok && mbedtls_sha256_finish(&hash, digest.data()) == 0;
      mbedtls_sha256_free(&hash);
      return ok && !marker.empty() && matched == marker.size() && digest == request.sha256;
    }

    bool select_boot_slot() noexcept {
      return flash_call("select", [&] { return esp_ota_set_boot_partition(target_); }) == ESP_OK;
    }
    void report(Progress value) noexcept { owner_.publish(value); }

   private:
    template <typename Operation>
    esp_err_t flash_call(const char *phase, Operation operation) noexcept {
#if HMI_LCD_CACHE_SAFE && HMI_BOARD_JC8012P4A1
      // 각 ESP-IDF 플래시 호출 동안만 화면 전송 준비를 막고, LCD 스캔아웃은 계속 동작한다.
      if (phase_ != phase && std::strcmp(phase_, phase) != 0) {
        log_window();
        phase_ = phase;
      }
      hmi_scanout_lock();
      const auto started = esp_timer_get_time();
      hmi_scanout_flash_busy(true);
      const auto result = operation();
      hmi_scanout_flash_busy(false);
      const auto finished = esp_timer_get_time();
      hmi_scanout_unlock();
      if (flash_calls_++ == 0) first_flash_us_ = started;
      last_flash_us_ = finished;
      const auto elapsed = finished - started;
      flash_total_us_ += elapsed;
      flash_max_us_ = std::max(flash_max_us_, elapsed);
      if (finished - window_started_ >= 1000000) log_window();
      return result;
#else
      (void)phase;
      return operation();
#endif
    }

#if HMI_LCD_CACHE_SAFE && HMI_BOARD_JC8012P4A1
    void log_window() noexcept {
      const auto now = esp_timer_get_time();
      const auto lcd = hmi_scanout_take_timing();
      if (flash_calls_ || lcd.frames || lcd.underruns) {
        std::printf("[ota-lcd] phase=%s window_us=%" PRId64 "..%" PRId64
                    " flash_us=%" PRId64 "..%" PRId64 " flash_calls=%" PRIu32
                    " flash_total_us=%" PRId64 " flash_max_us=%" PRId64
                    " frames=%" PRIu32 " frame_gap_max_us=%" PRIu32 " dma_gap_max_us=%" PRIu32
                    " transfer_max_us=%" PRIu32 " underruns=%" PRIu32 " underruns_in_flash=%" PRIu32 "\n",
                    phase_, window_started_, now, first_flash_us_, last_flash_us_, flash_calls_, flash_total_us_,
                    flash_max_us_, lcd.frames, lcd.max_frame_gap_us, lcd.max_dma_gap_us, lcd.max_transfer_us,
                    lcd.underruns, lcd.underruns_in_flash);
      }
      window_started_ = now;
      first_flash_us_ = last_flash_us_ = flash_total_us_ = flash_max_us_ = 0;
      flash_calls_ = 0;
    }

    const char *phase_ = "prepare";
    std::int64_t window_started_ = 0;
    std::int64_t first_flash_us_ = 0;
    std::int64_t last_flash_us_ = 0;
    std::int64_t flash_total_us_ = 0;
    std::int64_t flash_max_us_ = 0;
    std::uint32_t flash_calls_ = 0;
    std::size_t bytes_since_yield_ = 0;
#endif

    void close_download() noexcept {
      if (client_) esp_http_client_cleanup(client_);
      client_ = nullptr;
    }
    EspOtaInstaller& owner_;
    const esp_partition_t *target_ = nullptr;
    esp_http_client_handle_t client_ = nullptr;
    esp_ota_handle_t handle_{};
    bool write_open_ = false;
    TickType_t started_ = xTaskGetTickCount();
  };

  bool start(const Request& request) noexcept {
    const auto phase = snapshot().phase;
    if (phase != Phase::idle && phase != Phase::failed) return false;
    request_ = request;
    publish({Phase::preparing});
    // 플래시 동작 중에도 안전한 내부 RAM 스택을 사용하고 완료 후 해제한다.
    if (xTaskCreate(run, "go_ota", kWorkerStackBytes, this, kWorkerPriority, nullptr) == pdPASS) return true;
    publish({Phase::failed, Error::unavailable});
    return false;
  }

  static void run(void* object) {
    auto& self = *static_cast<EspOtaInstaller*>(object);
    Error error = Error::unavailable;
    {
      const std::unique_ptr<std::uint8_t[]> buffer(new (std::nothrow) std::uint8_t[kTransferBytes]);
      if (buffer) {
        Attempt attempt(self);
        error = goapi::install_ota(attempt, self.request_, {buffer.get(), kTransferBytes});
      }
    }
    self.publish(error == Error::none ? Progress{Phase::restarting, Error::none, self.request_.size}
                                      : Progress{Phase::failed, error});
    vTaskDelete(nullptr);
  }

  void publish(Progress value) noexcept {
    taskENTER_CRITICAL(&mux_);
    progress_ = value;
    taskEXIT_CRITICAL(&mux_);
  }

  Progress snapshot() noexcept {
    taskENTER_CRITICAL(&mux_);
    auto value = progress_;
    taskEXIT_CRITICAL(&mux_);
    return value;
  }

  static constexpr int kSocketTimeoutMs = 8000;
  static constexpr unsigned kDownloadTimeoutMs = 180000U;
  static constexpr std::size_t kTransferBytes = 4096U;
  static constexpr std::uint32_t kWorkerStackBytes = 12U * 1024U;
  static constexpr UBaseType_t kWorkerPriority = 3U;
  Request request_{};
  Progress progress_{};
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  const goapi::OtaInstallPort port_{this,
      [](void* self, const Request& request) noexcept { return static_cast<EspOtaInstaller*>(self)->start(request); },
      [](void* self) noexcept { return static_cast<EspOtaInstaller*>(self)->snapshot(); },
      [](void*) noexcept { esp_restart(); }};
};

}  // namespace hmi::platform::hmi_host::ota
