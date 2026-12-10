#include <Arduino.h>

#include "board.hpp"
#include "level_settings_adapter.hpp"
#include "selected_profile.hpp"
#if HMI_PROFILE_HAS_STORAGE
#include "storage/board_storage_access.hpp"
#endif
#if HMI_PROFILE_HAS_TIME
#include "time/board_rtc_time.hpp"
#include "time/esp_network_time.hpp"
#endif
#if HMI_PROFILE_HAS_CONNECTIVITY
#include "connectivity/esp_hosted_wifi_sta.hpp"
#include "connectivity/preferences_wifi_station_settings_store.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#endif

namespace {

hmi::boards::jc8012p4a1::Board board;
#if HMI_PROFILE_HAS_STORAGE
hmi::platform::embedded::BoardStorageAccess storage(board);
#endif
hmi::platform::embedded::LevelSettingsAdapter settings(board, hmi::profiles::generated::kSelectedNvsNamespace);
#if HMI_PROFILE_HAS_CONNECTIVITY
hmi::platform::connectivity::EspHostedWifiSta wifi_port;
hmi::platform::connectivity::PreferencesWifiStationSettingsStore wifi_store(hmi::profiles::generated::kSelectedNvsNamespace);
hmi::connectivity::WifiStaRegistration wifi(wifi_port, wifi_store);
#endif
#if HMI_PROFILE_HAS_TIME
hmi::platform::hmi_host::time::EspNetworkTime network_time;
#endif
hmi::profiles::generated::SelectedProfileApp app;
bool running = false;

#if HMI_SD_WIFI_PROBE
#if !HMI_PROFILE_HAS_STORAGE || !HMI_PROFILE_HAS_CONNECTIVITY || defined(HMI_WIFI_BRINGUP_PROBE) || defined(HMI_WIFI_SERIAL_CREDENTIALS)
#error SD/Wi-Fi comparison requires storage and Hosted without the other Wi-Fi probes
#endif
bool sd_probe_running = false;

void poll_sd_probe() {
  if (sd_probe_running && storage.snapshot().result != hmi::storage::StorageResult::busy) {
    sd_probe_running = false;
    Serial.printf("[sd-probe] finished wifi_ip=%u\n", static_cast<unsigned>(wifi.snapshot().has_ip));
  }
  if (!Serial.available()) {
    return;
  }
  const int command = Serial.read();
  if (command == '?' || command == 'h') {
    Serial.println("[sd-probe] UART: d=normal x3, m=matrix x2, ?=help");
  }
  if (command == 'd' || command == 'm') {
    if (!storage.request_probe(command == 'm')) {
      Serial.println("[sd-probe] unavailable: finish the current SD operation or return SD from USB");
      return;
    }
    sd_probe_running = true;
    Serial.printf("[sd-probe] requested=%c time_ms=%lu wifi_ip=%u\n", command, millis(),
                  static_cast<unsigned>(wifi.snapshot().has_ip));
  }
}
#endif
}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("[hmi] %s starting (ESP32-P4 rev3)\n",
                hmi::profiles::generated::kSelectedProfileId);
  hmi::profiles::AppContext context{hmi::profiles::generated::kSelectedHostId, settings.port()};
  context.clip_playback = settings.clip_playback_port();
#if HMI_PROFILE_HAS_TIME
  hmi::time::TimeSyncPorts time_ports;
  time_ports.rtc = hmi::platform::hmi_host::time::board_rtc_port(board);
  time_ports.system = network_time.system_port();
  time_ports.network = network_time.network_port();
  time_ports.connectivity = {nullptr, [](void *) {
#if HMI_PROFILE_HAS_CONNECTIVITY
    return wifi.snapshot().has_ip;
#else
    return false;
#endif
  }};
  context.time_ports = &time_ports;
#endif
#if HMI_PROFILE_HAS_CONNECTIVITY
  context.wifi_registration = &wifi;
#endif
  const bool board_ready = board.begin();
#if HMI_PROFILE_HAS_STORAGE
  if (board_ready) {
    storage.begin();
    context.storage = &storage;
  }
#endif
#if HMI_SD_WIFI_PROBE
  if (board_ready && storage.request_probe(false)) {
    Serial.println("[sd-probe] stage=before-wifi expected_hosted_slot=0");
    // 앱의 첫 LVGL 타이머가 저장된 Wi-Fi를 복원하기 전에 같은 저장소 작업을 실행한다.
    while (storage.snapshot().result == hmi::storage::StorageResult::busy) {
      board.tick();
      delay(5);
    }
    Serial.println("[sd-probe] baseline finished; starting sample-suite");
  }
  Serial.println("[sd-probe] UART: d=normal x3, m=matrix x2, ?=help");
#endif
  running = board_ready && app.begin(context);
  Serial.printf("[hmi] %s %s\n", hmi::profiles::generated::kSelectedProfileId,
                running ? "ready" : "startup failed");
}

void loop() {
  if (running) {
#if HMI_SD_WIFI_PROBE
    poll_sd_probe();
#endif
    board.tick();
  }
  delay(5);
}
