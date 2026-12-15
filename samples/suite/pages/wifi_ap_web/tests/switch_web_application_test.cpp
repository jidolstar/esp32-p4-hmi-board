#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "connectivity/virtual_wifi_ap.hpp"
#include "connectivity/virtual_wifi_sta.hpp"
#include "pages/wifi_ap_web/switch_web_application.hpp"

namespace {

using hmi::connectivity::WifiApRuntime;
using hmi::connectivity::WifiApRuntimeState;
using hmi::connectivity::WifiApStationPolicy;
using hmi::samples::suite::wifi_ap_web::CommandStatus;
using hmi::connectivity::WifiApWebController;
using hmi::connectivity::WifiApWebFrameStatus;
using hmi::samples::suite::wifi_ap_web::SwitchCommand;
using hmi::samples::suite::wifi_ap_web::SwitchWebApplication;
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
    assert(controller.bind_application(application, "x", 1U));
  }

  void step(const unsigned count = 1U) {
    for (unsigned index = 0U; index < count; ++index) {
      now_ms += 100U;
      station.tick(now_ms);
      controller.tick(now_ms);
    }
  }

  auto apply(const SwitchCommand& cmd) {
    return application.apply(cmd, controller.snapshot().runtime.state == WifiApRuntimeState::ready);
  }

  void start_ready() {
    assert(controller.start("HMI-Control-A1", "hmi-a1-test", now_ms));
    step(3U);
    assert(controller.snapshot().runtime.state == WifiApRuntimeState::ready);
  }

  ~Fixture() { controller.unbind_application(application, now_ms); }

  VirtualWifiSta station_port;
  MemoryWifiStationSettingsStore store;
  WifiStaRegistration station;
  VirtualWifiAp ap_port;
  WifiApRuntime runtime;
  SwitchWebApplication application;
  WifiApWebController controller;
  std::uint32_t now_ms = 0U;
};

SwitchCommand command(const std::uint8_t switch_id, const bool value,
                               const std::uint32_t revision) {
  return SwitchCommand{revision, switch_id, value};
}

WifiApWebFrameStatus frame(WifiApWebController& controller,
                           const std::uint32_t client_id,
                           const char* json) {
  return controller.receive_web_frame(client_id, json, std::strlen(json));
}

void test_command_validation_and_revision() {
  Fixture fixture;

  auto result = fixture.apply(command(1U, true, 0U));
  assert(result.status == CommandStatus::inactive);
  fixture.start_ready();

  result = fixture.apply(command(0U, true, 0U));
  assert(result.status == CommandStatus::invalid_switch);
  result = fixture.apply(command(5U, true, 0U));
  assert(result.status == CommandStatus::invalid_switch);

  result = fixture.apply(command(1U, true, 1U));
  assert(result.status == CommandStatus::stale_revision);
  assert(result.revision == 0U);

  result = fixture.apply(command(1U, true, 0U));
  assert(result.status == CommandStatus::applied);
  assert(result.revision == 1U);
  assert(result.value);
  auto snapshot = fixture.application.snapshot();
  assert(snapshot.revision == 1U);
  assert(snapshot.switch_values[0]);
  assert(!snapshot.switch_values[1]);

  // 같은 revision과 값은 성공적인 no-op이며 revision을 소비하지 않는다.
  result = fixture.apply(command(1U, true, 1U));
  assert(result.status == CommandStatus::unchanged);
  assert(result.revision == 1U);

  // 이미 적용된 명령을 예전 revision으로 재전송하면 최신 snapshot을 요구한다.
  result = fixture.apply(command(1U, true, 0U));
  assert(result.status == CommandStatus::stale_revision);
  assert(result.revision == 1U);
  assert(result.value);

  result = fixture.apply(command(4U, true, 1U));
  assert(result.status == CommandStatus::applied);
  snapshot = fixture.application.snapshot();
  assert(snapshot.revision == 2U);
  assert(snapshot.switch_values[0]);
  assert(snapshot.switch_values[3]);
}

void test_new_session_reset_and_secret_clear() {
  Fixture fixture;
  fixture.start_ready();
  assert(fixture.apply(command(2U, true, 0U)).status ==
         CommandStatus::applied);
  assert(fixture.controller.stop(fixture.now_ms));
  fixture.step(3U);

  auto snapshot = fixture.application.snapshot();
  assert(snapshot.revision == 1U);
  assert(snapshot.switch_values[1]);

  char password[64]{};
  fixture.runtime.copy_password(password, sizeof(password));
  assert(password[0] == '\0');

  // 거부된 시작은 아직 끝난 session의 canonical state를 변경하지 않는다.
  assert(!fixture.controller.start("", "short", fixture.now_ms));
  snapshot = fixture.application.snapshot();
  assert(snapshot.revision == 1U);
  assert(snapshot.switch_values[1]);

  assert(fixture.controller.start("HMI-Control-A1", "next-session",
                                  fixture.now_ms));
  snapshot = fixture.application.snapshot();
  assert(snapshot.revision == 0U);
  for (const bool value : snapshot.switch_values) {
    assert(!value);
  }

  fixture.controller.shutdown(fixture.now_ms);
  std::memset(password, 'x', sizeof(password));
  fixture.runtime.copy_password(password, sizeof(password));
  assert(password[0] == '\0');
  snapshot = fixture.application.snapshot();
  assert(fixture.controller.snapshot().runtime.state == WifiApRuntimeState::off);
  assert(snapshot.revision == 0U);
}

void test_authentication_validation_queue_and_reconnect() {
  Fixture fixture;
  fixture.start_ready();
  constexpr char kToken[] = "0123456789ABCDEF0123456789ABCDEF";
  assert(fixture.controller.begin_web_session(kToken));
  assert(fixture.controller.open_web_client(11U));
  assert(fixture.controller.open_web_client(12U));
  assert(!fixture.controller.open_web_client(13U));
  assert(frame(fixture.controller, 11U,
               "{\"token\":\"BADBADBADBADBADBADBADBADBADBADBA\"}") ==
         WifiApWebFrameStatus::denied);
  assert(frame(fixture.controller, 11U,
               "{\"token\":\"0123456789ABCDEF0123456789ABCDEF\"}") ==
         WifiApWebFrameStatus::authenticated);
  assert(fixture.controller.snapshot().authenticated_client_count == 1U);

  assert(frame(fixture.controller, 11U,
               "{\"id\":1,\"value\":true,\"revision\":0,\"extra\":1}") ==
         WifiApWebFrameStatus::malformed);
  assert(frame(fixture.controller, 11U,
               "{\"id\":1,\"id\":1,\"revision\":0}") ==
         WifiApWebFrameStatus::malformed);
  assert(frame(fixture.controller, 11U,
               "{\"id\":1,\"value\":true,\"revision\":0}") ==
         WifiApWebFrameStatus::queued);

  std::uint32_t client_id = 0U;
  char reply[256]{};
  assert(fixture.controller.process_web_command(client_id, reply,
                                                sizeof(reply)));
  assert(client_id == 11U);
  assert(std::strstr(reply, "\"result\":\"applied\"") != nullptr);
  assert(std::strstr(reply, "\"switches\":[true,false,false,false]") !=
         nullptr);

  fixture.controller.close_web_client(11U);
  assert(fixture.controller.snapshot().authenticated_client_count == 0U);
  assert(fixture.controller.open_web_client(13U));
  assert(frame(fixture.controller, 13U,
               "{\"token\":\"0123456789ABCDEF0123456789ABCDEF\"}") ==
         WifiApWebFrameStatus::authenticated);
  std::memset(reply, 0, sizeof(reply));
  assert(fixture.controller.copy_web_snapshot(reply, sizeof(reply)));
  assert(std::strstr(reply, "\"revision\":1") != nullptr);
  assert(std::strstr(reply, "\"switches\":[true,false,false,false]") !=
         nullptr);

  constexpr char kNoOp[] =
      "{\"id\":1,\"value\":true,\"revision\":1}";
  for (std::size_t index = 0U;
       index < hmi::samples::suite::wifi_ap_web::kCommandQueueCapacity; ++index) {
    assert(fixture.controller.receive_web_frame(13U, kNoOp,
                                                sizeof(kNoOp) - 1U) ==
           WifiApWebFrameStatus::queued);
  }
  assert(fixture.controller.receive_web_frame(13U, kNoOp,
                                              sizeof(kNoOp) - 1U) ==
         WifiApWebFrameStatus::queue_full);

  char oversized[hmi::connectivity::kWifiApWebMaximumFrameBytes + 2U]{};
  std::memset(oversized, 'x', sizeof(oversized));
  assert(fixture.controller.receive_web_frame(13U, oversized,
                                              sizeof(oversized)) ==
         WifiApWebFrameStatus::frame_too_large);
  fixture.controller.close_web_client(13U);
  assert(!fixture.controller.process_web_command(client_id, reply, sizeof(reply)));
  assert(fixture.application.revision() == 1U);

}

void test_application_binding_lifetime() {
  Fixture fixture;
  SwitchWebApplication other;
  assert(!fixture.controller.bind_application(other, "y", 1U));
  fixture.start_ready();
  fixture.controller.unbind_application(other, fixture.now_ms);
  assert(fixture.controller.snapshot().runtime.state == WifiApRuntimeState::ready);
  fixture.controller.unbind_application(fixture.application, fixture.now_ms);
  assert(fixture.controller.snapshot().runtime.state == WifiApRuntimeState::off);
  assert(fixture.controller.web_bundle() == nullptr);
  assert(fixture.controller.web_revision() == 0U);
  assert(fixture.controller.bind_application(other, "y", 1U));
  fixture.controller.unbind_application(other, fixture.now_ms);
}

}  // namespace

int main() {
  test_command_validation_and_revision();
  test_new_session_reset_and_secret_clear();
  test_authentication_validation_queue_and_reconnect();
  test_application_binding_lifetime();
}
