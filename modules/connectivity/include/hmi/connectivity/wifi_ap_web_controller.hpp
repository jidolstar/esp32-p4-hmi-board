#pragma once

#include <cstddef>
#include <cstdint>

#include "hmi/connectivity/wifi_ap_runtime.hpp"
#include "hmi/connectivity/wifi_ap_web_protocol.hpp"

namespace hmi::connectivity {

class WifiApWebController;

/** 인증된 프레임과 화면 상태의 프로토콜은 프로필이 소유한다. 호출은 AP tick과 같은 스레드에서 이뤄진다. */
class WifiApWebApplication {
 public:
  virtual ~WifiApWebApplication() = default;
  virtual void reset_state() noexcept = 0;
  virtual void discard_pending() noexcept = 0;
  // frame은 수신 호출 동안만 유효하다. 지연 처리할 명령의 데이터는 구현이 소유한다.
  virtual WifiApWebFrameStatus enqueue(std::uint32_t client_id, const char* frame,
                                      std::size_t size) noexcept = 0;
  virtual bool process(const WifiApWebController& session, std::uint32_t& client_id,
                       char* output, std::size_t capacity) noexcept = 0;
  virtual bool copy_snapshot(std::uint8_t client_count, char* output,
                             std::size_t capacity) const noexcept = 0;
  [[nodiscard]] virtual std::uint32_t revision() const noexcept = 0;
};

struct WifiApWebSnapshot {
  WifiApRuntimeSnapshot runtime{};
  std::uint8_t authenticated_client_count = 0U;
};

/**
 * AP 수명과 클라이언트 인증을 조정하고 인증된 프레임을 연결된 프로필에 전달한다.
 *
 * 호스트 소유 runtime은 이 컨트롤러보다 오래 유지한다. 프로필은 자신이 소유한
 * application과 번들을 연결하고 두 객체의 수명이 끝나기 전에 연결을 해제한다.
 */
class WifiApWebController {
 public:
  explicit WifiApWebController(WifiApRuntime& runtime) noexcept
      : runtime_(runtime) {}
  WifiApWebController(WifiApRuntime& runtime,
                      const WifiApWebSessionSource& session_source) noexcept
      : runtime_(runtime), session_source_(session_source) {}
  ~WifiApWebController();

  WifiApWebController(const WifiApWebController&) = delete;
  WifiApWebController& operator=(const WifiApWebController&) = delete;

  bool start(const char* ssid, const char* password,
             std::uint32_t now_ms) noexcept;
  bool start_session(std::uint32_t now_ms) noexcept;
  bool stop(std::uint32_t now_ms) noexcept;
  void tick(std::uint32_t now_ms) noexcept;
  void shutdown(std::uint32_t now_ms) noexcept;

  [[nodiscard]] WifiApWebSnapshot snapshot() const noexcept;
  /** AP가 꺼져 있을 때 비소유 처리기와 정적 웹 번들을 함께 연결한다. */
  bool bind_application(WifiApWebApplication& application, const char* bundle,
                        std::size_t size) noexcept;
  /** 연결을 소유한 처리기만 세션과 연결을 종료할 수 있다. */
  void unbind_application(WifiApWebApplication& application, std::uint32_t now_ms) noexcept;
  [[nodiscard]] const char* web_bundle() const noexcept { return web_bundle_; }
  [[nodiscard]] std::size_t web_bundle_size() const noexcept {
    return web_bundle_size_;
  }
  bool begin_web_session(const char* token) noexcept;
  [[nodiscard]] bool web_session_ready() const noexcept;
  void copy_session_token(char* output, std::size_t capacity) const noexcept;
  void copy_ssid(char* output, std::size_t capacity) const noexcept;
  void copy_password(char* output, std::size_t capacity) const noexcept;
  void copy_ipv4(char* output, std::size_t capacity) const noexcept;
  void copy_sta_ipv4(char* output, std::size_t capacity) const noexcept;

  bool open_web_client(std::uint32_t client_id) noexcept;
  void close_web_client(std::uint32_t client_id) noexcept;
  [[nodiscard]] bool client_authenticated(std::uint32_t client_id) const noexcept;
  [[nodiscard]] WifiApWebFrameStatus receive_web_frame(
      std::uint32_t client_id, const char* frame, std::size_t size) noexcept;
  bool process_web_command(std::uint32_t& client_id, char* output,
                           std::size_t capacity) noexcept;
  bool copy_web_snapshot(char* output, std::size_t capacity) const noexcept;
  [[nodiscard]] std::uint32_t web_revision() const noexcept;

 private:
  struct WebClient {
    std::uint32_t id = 0U;
    bool connected = false;
    bool authenticated = false;
  };

  void clear_web_session() noexcept;
  void update_authenticated_client_count() noexcept;
  [[nodiscard]] WebClient* find_web_client(std::uint32_t client_id) noexcept;
  [[nodiscard]] const WebClient* find_web_client(
      std::uint32_t client_id) const noexcept;

  WifiApRuntime& runtime_;
  WifiApWebSessionSource session_source_{};
  WifiApWebApplication* application_ = nullptr;
  const char* web_bundle_ = nullptr;
  std::size_t web_bundle_size_ = 0U;
  char session_token_[kWifiApWebTokenHexBytes + 1U]{};
  WebClient web_clients_[kWifiApWebMaximumClients]{};
  std::uint8_t authenticated_client_count_ = 0U;
};

static_assert(sizeof(WifiApWebController) <= 512U,
              "AP web controller must stay inside its embedded budget");

}  // namespace hmi::connectivity
