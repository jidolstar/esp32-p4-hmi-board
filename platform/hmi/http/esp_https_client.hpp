#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstddef>
#include <cstdint>

#include "hmi/http/https_client_port.hpp"

namespace hmi::platform::hmi_host::http {

/**
 * ESP-IDF `esp_http_client`를 공통 HTTPS port로 감싼다.
 *
 * 처음 `start` 때 만드는 전용 FreeRTOS task가 요청을 한 건씩 동기로 실행한다. TLS 인증서는
 * ESP-IDF 인증서 묶음으로 검증하고 chunked 본문을 읽어
 * 호출자 buffer에 쓴다. UI loop는 `port()` 함수로만 상태를 읽으며 두 task 사이는 `portMUX`
 * critical section으로 분리한다. 취소 가능한 배경 요청은 응답 대기를 나누고 worker가 직접 취소한다.
 * 다른 요청은 진행 중 blocking 호출이 끝난 뒤 취소를 확인한다. header 값(API 키)은 log로 남기지 않는다. firmware 수명 동안
 * 유지되는 정적 객체로 조립하며 task를 지우지 않는다.
 */
class EspHttpsClient {
 public:
  EspHttpsClient() = default;
  EspHttpsClient(const EspHttpsClient&) = delete;
  EspHttpsClient& operator=(const EspHttpsClient&) = delete;

  /** UI와 네트워크를 초기화하기 전에 호스트가 한 번 호출해 내부 DMA heap 여유를 확보한다. */
  static void reserve_dma_memory() noexcept;

  [[nodiscard]] hmi::http::HttpsClientPort port() noexcept;
  bool start(const hmi::http::Request& request, std::uint8_t* response,
             std::size_t capacity) noexcept;
  [[nodiscard]] hmi::http::Result poll() const noexcept;
  void cancel() noexcept;

 private:
  static void task_entry(void* argument);
  void run() noexcept;
  hmi::http::Result perform() noexcept;
  [[nodiscard]] bool cancel_requested() const noexcept;

  // TLS handshake와 esp_http_client 호출이 쓰는 worker stack 크기다.
  static constexpr std::uint32_t kTaskStackBytes = 12U * 1024U;

  TaskHandle_t task_ = nullptr;
  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  // 아래 두 값은 `mux_`로 보호한다.
  hmi::http::Result result_{};
  bool cancel_requested_ = false;
  // start가 task를 깨우기 전에 쓰고, 요청이 끝날 때까지 task만 읽는다.
  hmi::http::Request request_{};
  std::uint8_t* response_ = nullptr;
  std::size_t capacity_ = 0U;
};

// 요청 복사본(약 1.4 KiB)이 대부분이다.
static_assert(sizeof(EspHttpsClient) <= 1600U,
              "HTTPS adapter는 요청 복사본과 상태만 보관해야 한다");

}  // namespace hmi::platform::hmi_host::http
