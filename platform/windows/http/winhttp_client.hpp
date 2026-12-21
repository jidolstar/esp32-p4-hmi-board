#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>

#include "hmi/http/https_client_port.hpp"

namespace hmi::platform::windows::http {

/**
 * Windows 시뮬레이터의 HTTPS client다. WinHTTP가 TLS(Windows 인증서 저장소 검증), chunked 본문,
 * 프록시 설정을 처리한다.
 *
 * worker thread 하나가 요청을 한 건씩 동기로 실행하고 응답 본문을 호출자 buffer에 쓴다. UI loop는
 * `port()`의 함수만 부르며 결과는 mutex로 보호된 복사본으로 읽는다. 취소는 진행 중 WinHTTP
 * handle을 닫아 blocking 호출을 깨운다. WinHTTP type은 이 header 밖으로 노출하지 않는다. header
 * 값(API 키)은 기록하지 않는다. 객체는 port를 쓰는 service보다 오래 살아야 하며 소멸자는 진행 중
 * 요청을 취소하고 worker를 join한다.
 */
class WinHttpClient {
 public:
  WinHttpClient() noexcept;
  ~WinHttpClient();
  WinHttpClient(const WinHttpClient&) = delete;
  WinHttpClient& operator=(const WinHttpClient&) = delete;

  [[nodiscard]] hmi::http::HttpsClientPort port() noexcept;
  bool start(const hmi::http::Request& request, std::uint8_t* response,
             std::size_t capacity) noexcept;
  [[nodiscard]] hmi::http::Result poll() const noexcept;
  void cancel() noexcept;

 private:
  void run() noexcept;
  hmi::http::Result perform() noexcept;
  // 진행 중 request handle을 등록·해제한다. 취소가 먼저 왔으면 등록하지 않고 false다.
  bool attach(void* handle) noexcept;
  void detach(void* handle) noexcept;

  mutable std::mutex mutex_;
  // worker를 깨우는 Win32 auto-reset event다.
  void* work_event_ = nullptr;
  void* session_ = nullptr;
  std::thread worker_;
  std::atomic<bool> stop_requested_{false};
  // 아래 값은 mutex_로 보호한다.
  hmi::http::Result result_{};
  bool cancel_requested_ = false;
  void* active_handle_ = nullptr;
  // start가 worker를 깨우기 전에 쓰고, 요청이 끝날 때까지 worker만 읽는다.
  hmi::http::Request request_{};
  std::uint8_t* response_ = nullptr;
  std::size_t capacity_ = 0U;
};

}  // namespace hmi::platform::windows::http
