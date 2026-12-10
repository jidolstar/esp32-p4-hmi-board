#pragma once

#include <memory>

#include "hmi/connectivity/wifi_ap_port.hpp"

namespace hmi::connectivity {
class WifiApWebController;
}

namespace hmi::platform::connectivity {

/** Hosted SoftAP와 로컬 HTTP/WebSocket 소켓을 소유한다. 호출은 HMI 루프에서 직렬화한다. */
class EspHostedWifiAp final : public hmi::connectivity::WifiApPort {
 public:
  EspHostedWifiAp();
  ~EspHostedWifiAp() override;

  EspHostedWifiAp(const EspHostedWifiAp&) = delete;
  EspHostedWifiAp& operator=(const EspHostedWifiAp&) = delete;

  bool start(const hmi::connectivity::WifiApConfig& config) override;
  void request_stop() override;
  void poll() override;
  [[nodiscard]] hmi::connectivity::WifiApPortSnapshot snapshot()
      const noexcept override;
  void copy_ipv4(char* output, std::size_t capacity) const noexcept override;
  /** AP를 시작하기 전에 연결한다. 호스트는 컨트롤러를 파괴하기 전에 AP를 종료한다. */
  void attach_web_controller(
      hmi::connectivity::WifiApWebController* controller) noexcept;
  [[nodiscard]] bool ready() const noexcept;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_{};
};

static_assert(sizeof(EspHostedWifiAp) <= 16U,
              "AP adapter exposes only one bounded pimpl handle");

}  // namespace hmi::platform::connectivity
