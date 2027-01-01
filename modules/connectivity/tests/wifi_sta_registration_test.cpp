#include <cassert>
#include <initializer_list>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "connectivity/virtual_wifi_sta.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "hmi/connectivity/wifi_station_settings.hpp"

namespace {

using hmi::connectivity::CredentialInputSource;
using hmi::connectivity::CredentialValidationError;
using hmi::connectivity::WifiRegistrationError;
using hmi::connectivity::WifiRegistrationSnapshot;
using hmi::connectivity::WifiRegistrationState;
using hmi::connectivity::WifiScanState;
using hmi::connectivity::WifiSecurity;
using hmi::connectivity::WifiStaRegistration;
using hmi::connectivity::WifiStationCredential;
using hmi::platform::connectivity::MemoryWifiStationSettingsStore;
using hmi::platform::connectivity::VirtualWifiScenario;
using hmi::platform::connectivity::VirtualWifiSta;

constexpr std::uint8_t kPassword[] = "starter123";

void advance(WifiStaRegistration& registration, std::uint32_t& now_ms,
             const unsigned ticks, const std::uint32_t step_ms = 1U) {
  for (unsigned tick = 0U; tick < ticks; ++tick) {
    now_ms += step_ms;
    registration.tick(now_ms);
  }
}

bool contains_bytes(const void* memory, const std::size_t memory_size,
                    const std::uint8_t* pattern,
                    const std::size_t pattern_size) {
  if (pattern_size == 0U || pattern_size > memory_size) {
    return false;
  }
  const auto* bytes = static_cast<const std::uint8_t*>(memory);
  for (std::size_t index = 0U; index + pattern_size <= memory_size; ++index) {
    if (std::memcmp(bytes + index, pattern, pattern_size) == 0) {
      return true;
    }
  }
  return false;
}

void verify_credential_validation() {
  WifiStationCredential credential{};
  assert(hmi::connectivity::make_wifi_station_credential(
             nullptr, 0U, kPassword, sizeof(kPassword) - 1U,
             CredentialInputSource::hmi_touch, credential) ==
         CredentialValidationError::empty_ssid);

  std::uint8_t long_ssid[33]{};
  std::memset(long_ssid, 'A', sizeof(long_ssid));
  assert(hmi::connectivity::make_wifi_station_credential(
             long_ssid, sizeof(long_ssid), kPassword,
             sizeof(kPassword) - 1U, CredentialInputSource::hmi_touch,
             credential) == CredentialValidationError::ssid_too_long);

  const std::uint8_t utf8_ssid[] = {0xEDU, 0x95U, 0x9CU};
  assert(hmi::connectivity::make_wifi_station_credential(
             utf8_ssid, sizeof(utf8_ssid), kPassword,
             sizeof(kPassword) - 1U, CredentialInputSource::hmi_touch,
             credential) ==
         CredentialValidationError::ssid_not_printable_ascii);
  assert(hmi::connectivity::make_wifi_station_credential(
             utf8_ssid, sizeof(utf8_ssid), kPassword,
             sizeof(kPassword) - 1U, CredentialInputSource::service_tool,
             credential) == CredentialValidationError::none);
  hmi::connectivity::clear_wifi_station_credential(credential);

  std::uint8_t psk[64]{};
  std::memset(psk, 'a', sizeof(psk));
  const auto* ssid = reinterpret_cast<const std::uint8_t*>("HMI-LAB");
  assert(hmi::connectivity::make_wifi_station_credential(
             ssid, 7U, psk, sizeof(psk), CredentialInputSource::hmi_touch,
             credential) == CredentialValidationError::none);
  psk[0] = 'g';
  assert(hmi::connectivity::make_wifi_station_credential(
             ssid, 7U, psk, sizeof(psk), CredentialInputSource::hmi_touch,
             credential) == CredentialValidationError::password_64_not_hex);
  hmi::connectivity::clear_wifi_station_credential(credential);
}

void verify_normal_scan_connect_and_secret_boundary() {
  VirtualWifiSta port;
  MemoryWifiStationSettingsStore store;
  WifiStaRegistration registration(port, store);
  std::uint32_t now_ms = 0U;
  assert(registration.begin(now_ms, true));
  assert(registration.request_scan());
  advance(registration, now_ms, 5U);

  const auto scan = registration.scan_snapshot();
  assert(scan.state == WifiScanState::ready);
  assert(scan.count == 4U);  // hidden SSID 제거 + 같은 SSID/security 중복 제거.
  assert(registration.scan_entry(scan.generation, 0U) != nullptr);
  assert(std::strcmp(registration.scan_entry(scan.generation, 0U)->ssid,
                     "HMI-LAB") == 0);
  assert(!registration.connect_selected(scan.generation - 1U, 0U, kPassword,
                                        sizeof(kPassword) - 1U));
  assert(registration.snapshot().error ==
         WifiRegistrationError::stale_selection);
  assert(registration.connect_selected(scan.generation, 0U, kPassword,
                                       sizeof(kPassword) - 1U));
  advance(registration, now_ms, 5U);
  const WifiRegistrationSnapshot snapshot = registration.snapshot();
  assert(snapshot.state == WifiRegistrationState::saved);
  assert(snapshot.has_ip && snapshot.link_connected);
  assert(std::strcmp(snapshot.ipv4, "192.168.40.42") == 0);
  assert(store.save_count() == 1U);
  assert(!contains_bytes(&snapshot, sizeof(snapshot), kPassword,
                         sizeof(kPassword) - 1U));
}

void verify_empty_scan_and_late_cancelled_result() {
  VirtualWifiSta port;
  port.set_scenario(VirtualWifiScenario::empty_scan);
  MemoryWifiStationSettingsStore store;
  WifiStaRegistration registration(port, store);
  std::uint32_t now_ms = 0U;
  assert(registration.begin(now_ms, false));
  assert(registration.request_scan());
  advance(registration, now_ms, 5U);
  assert(registration.scan_snapshot().state == WifiScanState::ready);
  assert(registration.scan_snapshot().count == 0U);

  port.set_scenario(VirtualWifiScenario::normal);
  assert(registration.request_scan());
  advance(registration, now_ms, 1U);
  const std::uint32_t cancelled_generation =
      registration.scan_snapshot().generation;
  registration.cancel();
  assert(registration.scan_snapshot().draining);
  advance(registration, now_ms, 5U);
  assert(!registration.scan_snapshot().draining);
  assert(registration.scan_snapshot().generation != cancelled_generation);
  assert(registration.scan_snapshot().count == 0U);
  assert(registration.request_scan());
}

void verify_failure_timeout_and_disconnect() {
  {
    VirtualWifiSta port;
    port.set_scenario(VirtualWifiScenario::authentication_failure);
    MemoryWifiStationSettingsStore store;
    WifiStaRegistration registration(port, store);
    std::uint32_t now_ms = 0U;
    assert(registration.begin(now_ms, false));
    const auto* ssid = reinterpret_cast<const std::uint8_t*>("HMI-LAB");
    assert(registration.connect_hidden(ssid, 7U, kPassword,
                                       sizeof(kPassword) - 1U,
                                       WifiSecurity::personal));
    advance(registration, now_ms, 5U);
    assert(registration.snapshot().state == WifiRegistrationState::failed);
    assert(registration.snapshot().error ==
           WifiRegistrationError::authentication_failed);
    assert(store.save_count() == 0U);
  }

  {
    VirtualWifiSta port;
    port.set_scenario(VirtualWifiScenario::connection_timeout);
    MemoryWifiStationSettingsStore store;
    WifiStaRegistration registration(port, store);
    std::uint32_t now_ms = 0U;
    assert(registration.begin(now_ms, false));
    const auto* ssid =
        reinterpret_cast<const std::uint8_t*>("Guest-Network");
    assert(registration.connect_hidden(ssid, 13U, nullptr, 0U,
                                       WifiSecurity::open));
    advance(registration, now_ms, 1U, 20001U);
    assert(registration.snapshot().state == WifiRegistrationState::failed);
    assert(registration.snapshot().error == WifiRegistrationError::timeout);
  }

  {
    VirtualWifiSta port;
    MemoryWifiStationSettingsStore store;
    WifiStaRegistration registration(port, store);
    std::uint32_t now_ms = 0U;
    assert(registration.begin(now_ms, false));
    const auto* ssid =
        reinterpret_cast<const std::uint8_t*>("Guest-Network");
    assert(registration.connect_hidden(ssid, 13U, nullptr, 0U,
                                       WifiSecurity::open));
    advance(registration, now_ms, 5U);
    assert(registration.snapshot().state == WifiRegistrationState::saved);
    port.force_disconnect();
    advance(registration, now_ms, 1U);
    assert(registration.snapshot().state == WifiRegistrationState::failed);
    assert(!registration.snapshot().has_ip);
  }
}

void verify_history_and_recovery() {
  VirtualWifiSta port;
  MemoryWifiStationSettingsStore store;
  WifiStaRegistration wifi(port, store);
  std::uint32_t now = 0;
  assert(wifi.begin(now, true) && wifi.request_scan());
  advance(wifi, now, 6);
  auto generation = wifi.scan_snapshot().generation;
  assert(!wifi.connect_remembered(generation, 0));
  assert(wifi.connect_selected(generation, 0, kPassword, sizeof(kPassword) - 1));
  advance(wifi, now, 6);
  port.force_disconnect();
  advance(wifi, now, 1);
  assert(!wifi.snapshot().has_ip && wifi.snapshot().has_saved_credential);
  assert(wifi.request_scan());
  advance(wifi, now, 6);
  generation = wifi.scan_snapshot().generation;
  wifi.set_editing(true);
  advance(wifi, now, 1, 5000);
  assert(!wifi.busy() && !wifi.snapshot().has_ip);
  wifi.set_editing(false);
  advance(wifi, now, 1);
  advance(wifi, now, 6);
  assert(wifi.snapshot().has_ip && store.save_count() == 1);
  assert(wifi.connect_selected(generation, 1, nullptr, 0));
  advance(wifi, now, 6);
  assert(!wifi.connect_remembered(generation, 1));
  assert(wifi.connect_remembered(generation, 0));
  advance(wifi, now, 6);
  assert(wifi.snapshot().has_ip && std::strcmp(wifi.snapshot().current_ssid, "HMI-LAB") == 0);
  assert(wifi.disconnect());
  VirtualWifiSta next;
  WifiStaRegistration reboot(next, store);
  assert(reboot.begin(now, true));
  advance(reboot, now, 6, 5000);
  assert(!reboot.snapshot().has_ip && reboot.snapshot().has_saved_credential);
  assert(reboot.request_scan());
  advance(reboot, now, 6);
  generation = reboot.scan_snapshot().generation;
  next.set_scenario(VirtualWifiScenario::authentication_failure);
  assert(reboot.connect_remembered(generation, 0));
  advance(reboot, now, 6);
  assert(reboot.snapshot().error == WifiRegistrationError::authentication_failed);
  const auto writes = store.save_count();
  next.set_scenario(VirtualWifiScenario::normal);
  advance(reboot, now, 10, 5000);
  assert(!reboot.snapshot().has_ip && store.save_count() == writes);
  assert(reboot.connect_selected(generation, 0, kPassword, sizeof(kPassword) - 1));
  advance(reboot, now, 6);
  assert(reboot.snapshot().has_ip && reboot.forget());
  WifiStationCredential output{};
  assert(!store.lookup("HMI-LAB", 7, output) && !store.lookup("Guest-Network", 13, output));
}

void verify_history_limit() {
  MemoryWifiStationSettingsStore store;
  WifiStationCredential record{};
  for (const char name : {'A', 'B', 'C', 'D', 'E', 'A', 'F'}) {
    record.ssid[0] = name;
    record.ssid_length = 1;
    assert(store.save(record));
  }
  assert(store.lookup("A", 1, record) && !store.lookup("a", 1, record));
  assert(!store.lookup("B", 1, record) && store.lookup("C", 1, record));
  store.set_fail_save(true);
  assert(!store.save(record));
  assert(store.load(record) == hmi::connectivity::WifiStationSettingsLoadStatus::loaded);
  assert(record.ssid[0] == 'F');
}

void verify_store_failure_and_restore() {
  VirtualWifiSta port;
  MemoryWifiStationSettingsStore store;
  store.set_fail_save(true);
  WifiStaRegistration registration(port, store);
  std::uint32_t now_ms = 0U;
  assert(registration.begin(now_ms, false));
  const auto* ssid = reinterpret_cast<const std::uint8_t*>("Guest-Network");
  assert(registration.connect_hidden(ssid, 13U, nullptr, 0U,
                                     WifiSecurity::open));
  advance(registration, now_ms, 5U);
  assert(registration.snapshot().state ==
         WifiRegistrationState::connected_not_saved);
  assert(registration.snapshot().error == WifiRegistrationError::storage_save);
  store.set_fail_save(false);
  assert(registration.retry_save());
  assert(registration.snapshot().state == WifiRegistrationState::saved);

  VirtualWifiSta reboot_port;
  WifiStaRegistration reboot(reboot_port, store);
  assert(reboot.begin(now_ms, true));
  advance(reboot, now_ms, 5U);
  assert(reboot.snapshot().state == WifiRegistrationState::saved);
}

void verify_power_suspend_and_resume() {
  VirtualWifiSta port;
  MemoryWifiStationSettingsStore store;
  WifiStaRegistration registration(port, store);
  std::uint32_t now_ms = 0U;
  assert(registration.begin(now_ms, false));

  // 연결하기 전 정지와 복귀는 무선만 끄고 켜며 화면 상태를 그대로 둔다.
  assert(registration.suspend_for_power());
  assert(registration.suspended_for_power() && !port.radio_enabled());
  assert(registration.suspend_for_power());
  assert(port.radio_changes() == 1U);
  assert(registration.resume_after_power(now_ms));
  assert(registration.resume_after_power(now_ms));
  assert(port.radio_enabled() && port.radio_changes() == 2U);
  assert(registration.snapshot().state == WifiRegistrationState::idle);

  const auto* ssid = reinterpret_cast<const std::uint8_t*>("Guest-Network");
  assert(registration.connect_hidden(ssid, 13U, nullptr, 0U,
                                     WifiSecurity::open));
  // 연결 중에는 끄지 않아 연결 결과를 잃지 않는다.
  assert(!registration.suspend_for_power());
  advance(registration, now_ms, 5U);
  assert(registration.snapshot().state == WifiRegistrationState::saved);
  assert(store.save_count() == 1U);

  port.fail_next_radio_change();
  assert(!registration.suspend_for_power());
  assert(!registration.suspended_for_power());
  assert(port.radio_enabled() && port.has_ip() && registration.snapshot().has_ip);

  assert(registration.suspend_for_power());
  WifiRegistrationSnapshot snapshot = registration.snapshot();
  assert(!snapshot.has_ip && !snapshot.link_connected);
  assert(snapshot.ipv4[0] == '\0' && snapshot.signal_level == 0U);
  assert(!port.radio_enabled() && !port.has_ip());
  // 꺼진 동안에는 tick과 사용자 조작을 무시하고 바쁘다고 보고하지 않는다.
  advance(registration, now_ms, 5U);
  assert(!registration.snapshot().has_ip);
  assert(!registration.request_scan());
  assert(!registration.forget());
  assert(!registration.connect_hidden(ssid, 13U, nullptr, 0U,
                                      WifiSecurity::open));
  assert(!registration.suspend_for_ap());
  assert(!registration.busy());

  // 복귀하면 꺼지기 전 IP가 있던 AP에 다시 연결하고 저장은 반복하지 않는다.
  port.fail_next_radio_change();
  assert(!registration.resume_after_power(now_ms));
  assert(registration.suspended_for_power() && !port.radio_enabled());
  assert(registration.resume_after_power(now_ms));
  assert(port.radio_enabled());
  assert(registration.snapshot().state == WifiRegistrationState::connecting);
  advance(registration, now_ms, 5U);
  snapshot = registration.snapshot();
  assert(snapshot.state == WifiRegistrationState::saved && snapshot.has_ip);
  assert(store.save_count() == 1U);

  // AP 진단으로 멈춘 동안에는 절전 정지를 거부한다.
  assert(registration.suspend_for_ap());
  assert(!registration.suspend_for_power());
  assert(port.radio_enabled());
  assert(registration.resume_after_ap(now_ms));
  advance(registration, now_ms, 5U);
  assert(registration.snapshot().state == WifiRegistrationState::saved);
}

}  // namespace

int main() {
  verify_credential_validation();
  verify_history_and_recovery();
  verify_history_limit();
  verify_normal_scan_connect_and_secret_boundary();
  verify_empty_scan_and_late_cancelled_result();
  verify_failure_timeout_and_disconnect();
  verify_store_failure_and_restore();
  verify_power_suspend_and_resume();
  return 0;
}
