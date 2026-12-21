#include "http/esp_https_client.hpp"

// Arduino `IPAddress.h`의 `INADDR_NONE` 선언이 lwIP 매크로보다 먼저 와야 하므로 Arduino를 먼저 포함한다.
#include "log.hpp"

#include <algorithm>
#include <esp_crt_bundle.h>
#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_psram.h>
#include <freertos/idf_additions.h>

#if __has_include(<esp_tls_errors.h>)
#include <esp_tls_errors.h>
#endif

// Arduino와 SDK의 PSRAM 테스트 선언은 linkage가 다르므로 필요한 SDK 함수만 선언한다.
// https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_psram/include/esp_private/esp_psram_extram.h
extern "C" esp_err_t esp_psram_extram_reserve_dma_pool(std::size_t size);

namespace hmi::platform::hmi_host::http {
namespace {

using hmi::http::Error;
using hmi::http::Result;
using hmi::http::State;

// 수신 buffer다. 본문은 호출자 buffer에 바로 읽으므로 header 한 줄과 chunk 머리만 담으면 된다.
constexpr int kReceiveBufferBytes = 2048;
constexpr int kTransmitBufferBytes = 1024;
constexpr int kBackgroundConnectTimeoutMs = 3000;
constexpr int kBackgroundReadSliceMs = 500;
constexpr UBaseType_t kTaskPriority = 3U;
constexpr std::uint32_t kInternalDmaCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA;
// SDK의 16 KiB TLS 수신·송신 버퍼 두 개와 인증서 처리 및 DMA 할당 여유다.
constexpr std::size_t kDmaReserveBytes = 48U * 1024U;

bool start_hook(void* context, const hmi::http::Request& request, std::uint8_t* response,
                std::size_t capacity) noexcept {
  return static_cast<EspHttpsClient*>(context)->start(request, response, capacity);
}

Result poll_hook(void* context) noexcept {
  return static_cast<EspHttpsClient*>(context)->poll();
}

void cancel_hook(void* context) noexcept { static_cast<EspHttpsClient*>(context)->cancel(); }

// 접속 실패를 이름 해석·연결 실패, 시간 초과, TLS 실패로 나눈다.
Error connect_error(esp_http_client_handle_t client, esp_err_t error) noexcept {
#if defined(ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME)
  int tls_code = 0;
  int tls_flags = 0;
  const esp_err_t last = esp_http_client_get_and_clear_last_tls_error(client, &tls_code, &tls_flags);
  if (tls_code || tls_flags || (last != ESP_OK && last != ESP_ERR_INVALID_ARG)) {
    HMI_LOG_ERROR("[https] TLS sdk=0x%x detail=%d verify_flags=0x%x\n",
                  static_cast<unsigned>(last), tls_code, static_cast<unsigned>(tls_flags));
  }
  if (tls_flags != 0) return Error::tls;
  if (last == ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT) return Error::timeout;
  if (last == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME ||
      last == ESP_ERR_ESP_TLS_FAILED_CONNECT_TO_HOST || last == ESP_ERR_ESP_TLS_CANNOT_CREATE_SOCKET) {
    return Error::network;
  }
  if (tls_code != 0 || (last != ESP_OK && last != ESP_ERR_INVALID_ARG)) {
    return Error::tls;
  }
#else
  static_cast<void>(client);
#endif
  if (error == ESP_ERR_HTTP_EAGAIN || error == ESP_ERR_TIMEOUT) return Error::timeout;
  return Error::network;
}

}  // namespace

void EspHttpsClient::reserve_dma_memory() noexcept {
  if (!esp_psram_is_initialized()) return;
  // 번들 SDK의 기본 예약은 0이다. 부팅 때 일반 heap에서 DMA/내부 전용 heap을 분리한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_psram/system_layer/esp_psram.c
  const esp_err_t reserved = esp_psram_extram_reserve_dma_pool(kDmaReserveBytes);
  if (reserved != ESP_OK) {
    HMI_LOG_ERROR("[https] DMA reserve failed err=0x%x\n", static_cast<unsigned>(reserved));
  }
}

hmi::http::HttpsClientPort EspHttpsClient::port() noexcept {
  return {this, &start_hook, &poll_hook, &cancel_hook};
}

bool EspHttpsClient::start(const hmi::http::Request& request, std::uint8_t* response,
                           std::size_t capacity) noexcept {
  if (response == nullptr || capacity == 0U || request.url[0] == '\0' ||
      request.body_length > sizeof(request.body) ||
      request.header_count > hmi::http::kMaxHeaders) {
    return false;
  }
  if (task_ == nullptr) {
    // HTTP worker는 소켓과 메모리만 사용한다. NVS 쓰기는 호출자 쪽에서 끝낸다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/freertos/esp_additions/include/freertos/idf_additions.h
    BaseType_t created = xTaskCreateWithCaps(&EspHttpsClient::task_entry, "hmi_https",
                                           kTaskStackBytes, this, kTaskPriority, &task_,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (created != pdPASS) {
      created = xTaskCreate(&EspHttpsClient::task_entry, "hmi_https", kTaskStackBytes,
                            this, kTaskPriority, &task_);
    }
    if (created != pdPASS) {
      task_ = nullptr;
      HMI_LOG_ERROR("[https] task create failed\n");
      return false;
    }
  }
  taskENTER_CRITICAL(&mux_);
  if (result_.state == State::running) {
    taskEXIT_CRITICAL(&mux_);
    return false;
  }
  result_ = Result{};
  result_.state = State::running;
  cancel_requested_ = false;
  taskEXIT_CRITICAL(&mux_);
  // 상태를 running으로 바꾼 뒤에는 task만 요청 복사본을 읽는다.
  request_ = request;
  response_ = response;
  capacity_ = capacity;
  xTaskNotifyGive(task_);
  return true;
}

Result EspHttpsClient::poll() const noexcept {
  taskENTER_CRITICAL(&mux_);
  const Result result = result_;
  taskEXIT_CRITICAL(&mux_);
  return result;
}

void EspHttpsClient::cancel() noexcept {
  taskENTER_CRITICAL(&mux_);
  if (result_.state == State::running) {
    cancel_requested_ = true;
  }
  taskEXIT_CRITICAL(&mux_);
}

bool EspHttpsClient::cancel_requested() const noexcept {
  taskENTER_CRITICAL(&mux_);
  const bool value = cancel_requested_;
  taskEXIT_CRITICAL(&mux_);
  return value;
}

void EspHttpsClient::task_entry(void* argument) {
  static_cast<EspHttpsClient*>(argument)->run();
}

void EspHttpsClient::run() noexcept {
  while (true) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    Result result = perform();
    taskENTER_CRITICAL(&mux_);
    if (cancel_requested_) {
      result = Result{};
      result.state = State::failed;
      result.error = Error::cancelled;
    }
    result_ = result;
    taskEXIT_CRITICAL(&mux_);
  }
}

Result EspHttpsClient::perform() noexcept {
  Result result;
  result.state = State::failed;
  const hmi::http::Request& request = request_;
  const int timeout_ms = static_cast<int>(request.timeout_ms == 0U ? 20000U : request.timeout_ms);
  const TickType_t started = xTaskGetTickCount();
  const TickType_t deadline_ticks = pdMS_TO_TICKS(timeout_ms);
  const auto timed_out = [&](TickType_t since) { return xTaskGetTickCount() - since >= deadline_ticks; };
  esp_http_client_config_t config{};
  config.url = request.url;
  config.method = request.method == hmi::http::Method::post ? HTTP_METHOD_POST : HTTP_METHOD_GET;
  config.timeout_ms = request.interruptible ? std::min(timeout_ms, kBackgroundConnectTimeoutMs) : timeout_ms;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.buffer_size = kReceiveBufferBytes;
  config.buffer_size_tx = kTransmitBufferBytes;
  config.disable_auto_redirect = true;
  config.keep_alive_enable = false;
  esp_http_client_handle_t client = esp_http_client_init(&config);
  if (client == nullptr) {
    result.error = Error::invalid_request;
    return result;
  }
  const auto finish = [&](Error error) noexcept {
    result.error = error;
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return result;
  };
  for (std::size_t index = 0U; index < request.header_count; ++index) {
    const hmi::http::Header& header = request.headers[index];
    if (esp_http_client_set_header(client, header.name, header.value) != ESP_OK) {
      return finish(Error::invalid_request);
    }
  }
  // AES 디스크립터는 내부 DMA heap에서 정렬된 연속 공간을 요구한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/mbedtls/port/aes/dma/esp_aes_dma_core.c
  const std::size_t dma_free = heap_caps_get_free_size(kInternalDmaCaps);
  const std::size_t dma_largest = heap_caps_get_largest_free_block(kInternalDmaCaps);
  if (cancel_requested()) return finish(Error::cancelled);
  const esp_err_t opened = esp_http_client_open(client, request.body_length);
  if (opened != ESP_OK) {
    const Error error = connect_error(client, opened);
    HMI_LOG_ERROR("[https] open failed err=0x%x kind=%u\n", static_cast<unsigned>(opened),
                  static_cast<unsigned>(error));
    HMI_LOG_ERROR("[https] open dma_free=%zu->%zu dma_largest=%zu->%zu psram_free=%zu\n",
                  dma_free, heap_caps_get_free_size(kInternalDmaCaps),
                  dma_largest, heap_caps_get_largest_free_block(kInternalDmaCaps),
                  heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    return finish(error);
  }
  if (cancel_requested()) return finish(Error::cancelled);
  if (request.body_length != 0U &&
      esp_http_client_write(client, request.body, request.body_length) !=
          static_cast<int>(request.body_length)) {
    return finish(Error::network);
  }
  // fetch_headers와 read는 EAGAIN 때 파서·남은 데이터를 유지한다. 같은 worker에서 짧은 대기를 반복한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_http_client/esp_http_client.c
  if (request.interruptible &&
      esp_http_client_set_timeout_ms(client, std::min(timeout_ms, kBackgroundReadSliceMs)) != ESP_OK) {
    return finish(Error::internal);
  }
  while (true) {
    if (cancel_requested()) return finish(Error::cancelled);
    if (request.interruptible && timed_out(started)) return finish(Error::timeout);
    const auto headers = esp_http_client_fetch_headers(client);
    if (headers >= 0) break;
    if (headers != -ESP_ERR_HTTP_EAGAIN) return finish(Error::network);
    if (!request.interruptible) return finish(Error::timeout);
  }
  const int status = esp_http_client_get_status_code(client);
  std::size_t used = 0U;
  const TickType_t body_started = request.interruptible ? started : xTaskGetTickCount();
  while (true) {
    if (cancel_requested()) {
      return finish(Error::cancelled);
    }
    if (timed_out(body_started)) return finish(Error::timeout);
    if (used >= capacity_) {
      // buffer가 찼는데 남은 본문이 있으면 크기 초과다.
      std::uint8_t probe = 0U;
      const int extra = esp_http_client_read(client, reinterpret_cast<char*>(&probe), 1);
      if (request.interruptible && extra == -ESP_ERR_HTTP_EAGAIN) continue;
      if (extra > 0) {
        result.body_bytes = used;
        return finish(Error::too_large);
      }
      break;
    }
    const std::size_t room = capacity_ - used;
    const int chunk = room > 4096U ? 4096 : static_cast<int>(room);
    const int read = esp_http_client_read(client, reinterpret_cast<char*>(response_ + used), chunk);
    if (read < 0) {
      if (request.interruptible && read == -ESP_ERR_HTTP_EAGAIN) continue;
      return finish(read == -ESP_ERR_HTTP_EAGAIN ? Error::timeout : Error::network);
    }
    if (read == 0) {
      if (esp_http_client_is_complete_data_received(client)) {
        break;
      }
      // 아직 다 받지 못했는데 0이면 상대가 연결을 끊었다.
      return finish(Error::network);
    }
    used += static_cast<std::size_t>(read);
  }
  result.state = State::completed;
  result.status_code = static_cast<std::uint16_t>(status < 0 ? 0 : status);
  result.body_bytes = used;
  return finish(Error::none);
}

}  // namespace hmi::platform::hmi_host::http
