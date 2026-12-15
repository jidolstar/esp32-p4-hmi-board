#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "connectivity/virtual_wifi_ap.hpp"
#include "connectivity/virtual_wifi_sta.hpp"
#include "hmi/connectivity/wifi_ap_web_controller.hpp"

namespace {

using hmi::connectivity::WifiApRuntime;
using hmi::connectivity::WifiApRuntimeState;
using hmi::connectivity::WifiApStationPolicy;
using hmi::connectivity::WifiApWebController;
using hmi::connectivity::WifiApWebFrameStatus;
using hmi::connectivity::WifiApWebHttpRoute;
using hmi::connectivity::WifiApWebSessionSource;
using hmi::connectivity::WifiStaRegistration;
using hmi::platform::connectivity::MemoryWifiStationSettingsStore;
using hmi::platform::connectivity::VirtualWifiAp;
using hmi::platform::connectivity::VirtualWifiSta;

struct Fixture {
  Fixture()
      : station(station_port, store),
        runtime(station, ap_port, WifiApStationPolicy::keep_connected),
        controller(runtime) {
    assert(station.begin(0U, true));
  }

  void step(const unsigned count = 1U) {
    for (unsigned index = 0U; index < count; ++index) {
      now_ms += 100U;
      station.tick(now_ms);
      controller.tick(now_ms);
    }
  }

  void start_ready() {
    assert(controller.start("HMI-Control-A1", "hmi-a1-test", now_ms));
    step(3U);
    assert(controller.snapshot().runtime.state == WifiApRuntimeState::ready);
  }

  VirtualWifiSta station_port;
  MemoryWifiStationSettingsStore store;
  WifiStaRegistration station;
  VirtualWifiAp ap_port;
  WifiApRuntime runtime;
  WifiApWebController controller;
  std::uint32_t now_ms = 0U;
};

WifiApWebFrameStatus frame(WifiApWebController& controller,
                           const std::uint32_t client_id,
                           const char* json) {
  return controller.receive_web_frame(client_id, json, std::strlen(json));
}

bool deterministic_random(void* context, std::uint8_t* output,
                          const std::size_t size) noexcept {
  auto& next = *static_cast<std::uint8_t*>(context);
  for (std::size_t index = 0U; index < size; ++index) {
    output[index] = next++;
  }
  return true;
}

void test_lifecycle_has_one_owner() {
  Fixture fixture;
  assert(fixture.controller.start("HMI-Control-A1", "hmi-a1-test", 0U));
  assert(!fixture.controller.start("duplicate", "duplicate", 0U));
  fixture.step(3U);
  assert(fixture.controller.snapshot().runtime.state ==
         WifiApRuntimeState::ready);
  assert(fixture.controller.stop(fixture.now_ms));
  assert(!fixture.controller.stop(fixture.now_ms));
  fixture.step(3U);
  assert(fixture.controller.snapshot().runtime.state ==
         WifiApRuntimeState::off);
}

void test_fixed_http_routes() {
  using hmi::connectivity::wifi_ap_web_route;
  assert(wifi_ap_web_route("GET", "/", false) == WifiApWebHttpRoute::bundle);
  assert(wifi_ap_web_route("GET", "/favicon.ico", false) ==
         WifiApWebHttpRoute::favicon);
  assert(wifi_ap_web_route("GET", "/healthz", false) ==
         WifiApWebHttpRoute::health);
  assert(wifi_ap_web_route("GET", "/ws", true) ==
         WifiApWebHttpRoute::websocket);
  assert(wifi_ap_web_route("GET", "/ws", false) ==
         WifiApWebHttpRoute::bad_upgrade);
  assert(wifi_ap_web_route("POST", "/", false) ==
         WifiApWebHttpRoute::method_not_allowed);
  assert(wifi_ap_web_route("GET", "/unknown", false) ==
         WifiApWebHttpRoute::not_found);
}

void test_generated_session_and_secret_boundary() {
  VirtualWifiSta station_port;
  MemoryWifiStationSettingsStore store;
  WifiStaRegistration station(station_port, store);
  VirtualWifiAp ap_port;
  WifiApRuntime runtime(station, ap_port, WifiApStationPolicy::keep_connected);
  std::uint8_t random_seed = 0U;
  WifiApWebSessionSource source{};
  source.random = {&random_seed, &deterministic_random};
  std::memcpy(source.device_suffix, "BEEF", 5U);
  WifiApWebController controller(runtime, source);
  assert(station.begin(0U, true));
  assert(controller.start_session(0U));
  for (std::uint32_t now_ms = 100U; now_ms <= 300U; now_ms += 100U) {
    station.tick(now_ms);
    controller.tick(now_ms);
  }
  assert(controller.snapshot().runtime.state == WifiApRuntimeState::ready);
  assert(!controller.web_session_ready());

  char ssid[40]{};
  char password[40]{};
  char token[40]{};
  controller.copy_ssid(ssid, sizeof(ssid));
  controller.copy_password(password, sizeof(password));
  controller.copy_session_token(token, sizeof(token));
  assert(std::strcmp(ssid, "HMI-Control-BEEF") == 0);
  assert(std::strlen(password) == 12U);
  assert(std::strcmp(token, "0C0D0E0F101112131415161718191A1B") == 0);

  assert(controller.open_web_client(7U));
  assert(frame(controller, 7U, R"({"token":"0123456789ABCDEF0123456789ABCDEF"})") ==
         WifiApWebFrameStatus::denied);
  assert(!controller.client_authenticated(7U));
  char auth[64]{};
  std::snprintf(auth, sizeof(auth), "{\"token\":\"%s\"}", token);
  assert(frame(controller, 7U, auth) == WifiApWebFrameStatus::authenticated);
  assert(controller.client_authenticated(7U));
  assert(frame(controller, 7U, "{}") == WifiApWebFrameStatus::inactive);
  char reply[64]{};
  assert(!controller.copy_web_snapshot(reply, sizeof(reply)));
  assert(controller.snapshot().authenticated_client_count == 1U);
  controller.shutdown(400U);
  std::memset(token, 'x', sizeof(token));
  controller.copy_session_token(token, sizeof(token));
  assert(token[0] == '\0');
}

}  // namespace

int main() {
  test_lifecycle_has_one_owner();
  test_fixed_http_routes();
  test_generated_session_and_secret_boundary();
}
