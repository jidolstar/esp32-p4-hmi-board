#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace hmi::http {

// 모든 문자열 용량은 NUL 종료 문자를 포함한다.
inline constexpr std::size_t kUrlCapacity = 256U;
inline constexpr std::size_t kHeaderNameCapacity = 32U;
inline constexpr std::size_t kHeaderValueCapacity = 128U;
inline constexpr std::size_t kMaxHeaders = 4U;
inline constexpr std::size_t kRequestBodyCapacity = 512U;

enum class Method : std::uint8_t { get, post };

struct Header {
  char name[kHeaderNameCapacity]{};
  char value[kHeaderValueCapacity]{};
};

/**
 * HTTPS 요청 한 건이다. 고정 크기라 복사해도 heap을 쓰지 않는다. header 값에는 API 키처럼 비밀
 * 값이 들어갈 수 있으므로 adapter는 header 값을 log로 남기지 않는다.
 */
struct Request {
  Method method = Method::get;
  char url[kUrlCapacity]{};
  std::array<Header, kMaxHeaders> headers{};
  std::uint8_t header_count = 0U;
  char body[kRequestBodyCapacity]{};
  std::uint16_t body_length = 0U;
  // 접속부터 응답 본문 끝까지 걸릴 수 있는 최대 시간이다.
  std::uint32_t timeout_ms = 20000U;
  // 화면 이동에 따라 취소되는 배경 요청은 호스트가 대기를 짧게 나누어 취소를 확인한다.
  bool interruptible = false;
};

enum class State : std::uint8_t { idle, running, completed, failed };

enum class Error : std::uint8_t {
  none,
  invalid_request,
  // DNS, 접속, 송수신 중 연결 실패다.
  network,
  // TLS handshake나 인증서 검증 실패다.
  tls,
  timeout,
  // 응답 본문이 호출자 buffer보다 크다.
  too_large,
  cancelled,
  internal,
};

/** 마지막 요청의 상태다. `completed`는 HTTP 상태 코드와 무관하게 응답을 끝까지 받았다는 뜻이다. */
struct Result {
  State state = State::idle;
  Error error = Error::none;
  std::uint16_t status_code = 0U;
  // 호출자 buffer에 쓴 본문 byte 수다.
  std::size_t body_bytes = 0U;
};

/**
 * 플랫폼별 HTTPS client가 공통 정책에 제공하는 최소 계약이다. 한 번에 요청 한 건만 처리한다.
 *
 * `start`는 비동기로 요청을 시작한다. adapter는 응답 본문을 `response`에 `capacity`까지 쓰며
 * `poll`이 `running`이 아닌 상태를 돌려줄 때까지 호출자는 그 buffer를 읽거나 다시 쓰지 않는다.
 * 진행 중이거나 요청이 잘못되면 `start`는 false다. `cancel`은 진행 중 요청을 멈추게 하며 이후
 * `poll`이 `failed`/`cancelled`를 돌려줄 때 buffer 소유가 호출자에게 돌아온다. 인증서는 공용 root
 * 묶음으로 검증한다. 모든 함수는 UI loop에서만 호출된다. adapter 내부 thread·task는 UI 객체에
 * 접근하지 않는다. context는 이 port를 쓰는 객체보다 오래 살아야 한다.
 */
struct HttpsClientPort {
  void* context = nullptr;
  bool (*start)(void* context, const Request& request, std::uint8_t* response,
                std::size_t capacity) noexcept = nullptr;
  Result (*poll)(void* context) noexcept = nullptr;
  void (*cancel)(void* context) noexcept = nullptr;

  [[nodiscard]] bool valid() const noexcept {
    return start != nullptr && poll != nullptr && cancel != nullptr;
  }
};

/** Wi-Fi 등 IP 연결이 있는지 알려 준다. 없으면 요청을 미룬다. */
struct NetworkPort {
  void* context = nullptr;
  bool (*has_ip)(void* context) noexcept = nullptr;
};

}  // namespace hmi::http
