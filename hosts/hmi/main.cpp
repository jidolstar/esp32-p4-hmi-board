#include <Arduino.h>

#include "board.hpp"
#include "board_target.hpp"
#include "level_settings_adapter.hpp"
#include "selected_profile.hpp"
#if HMI_PROFILE_HAS_GOAPI
#include "esp_hardware_id.hpp"
#include "hmi/goapi/go_data_service.hpp"
#include "http/esp_https_client.hpp"
#include "http/preferences_api_key_store.hpp"
#include "settings/preferences_text_settings.hpp"
#if !(HMI_PROFILE_HAS_QR && HMI_QR_CAMERA_PROBE)
#include "ota/boot_slot_query.hpp"
#include "ota/esp_ota_installer.hpp"
#include "ota/first_boot.hpp"
#define HMI_GO_FIRST_BOOT 1
#endif
#endif
#if HMI_PROFILE_HAS_MQTT
#include <cstdio>
#include "hmi/mqtt/mqtt_monitor.hpp"
#include "mqtt/esp_mqtt_client.hpp"
#include "mqtt/preferences_mqtt_settings_store.hpp"
#endif
#if HMI_PROFILE_HAS_POWER
#include "hmi/ui/screen_wake_guard.hpp"
#include "power/board_screen_power.hpp"
#endif
#if HMI_PROFILE_HAS_CAMERA
#include "camera/board_camera_preview.hpp"
#include "hmi/camera/camera_gallery_controller.hpp"
#if HMI_PROFILE_HAS_STORAGE
#include "camera/board_gallery_storage.hpp"
#include "hmi/camera/gallery_media_sync.hpp"
#endif
#endif
#if HMI_PROFILE_HAS_QR
#include "qr/scan_worker.hpp"
#if HMI_QR_CAMERA_PROBE
#include "qr/camera_probe.hpp"
#endif
#endif
#if HMI_PROFILE_HAS_STORAGE
#include "hmi/storage/storage_access_controller.hpp"
#include "storage/board_storage_access.hpp"
#endif
#if HMI_PROFILE_HAS_TIME && !HMI_BOARD_JC1060P470C
#include "time/board_rtc_time.hpp"
#endif
#if HMI_PROFILE_HAS_TIME
#include "time/esp_network_time.hpp"
#endif
#if HMI_PROFILE_HAS_CONNECTIVITY
#include <esp_random.h>
#include <cstdio>
#include <optional>
#include "connectivity/esp_hosted_wifi_ap.hpp"
#include "connectivity/esp_hosted_wifi_sta.hpp"
#include "connectivity/preferences_wifi_station_settings_store.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "hmi/connectivity/wifi_ap_web_controller.hpp"
#endif

namespace {

hmi::platform::board_target::Board board;
#if HMI_PROFILE_HAS_POWER
hmi::power::ScreenPowerController power_controller;
hmi::ui::ScreenWakeGuard wake_guard;
#endif
#if HMI_PROFILE_HAS_STORAGE
hmi::platform::embedded::BoardStorageAccess storage(board);
hmi::storage::StorageAccessController storage_access(storage);
#endif
#if HMI_PROFILE_HAS_STORAGE && HMI_PROFILE_HAS_CAMERA
hmi::camera::CameraGalleryController* gallery_controller = nullptr;
#endif
hmi::platform::embedded::LevelSettingsAdapter settings(board, hmi::profiles::generated::kSelectedNvsNamespace);
#if HMI_PROFILE_HAS_CONNECTIVITY
hmi::platform::connectivity::EspHostedWifiSta wifi_port;
hmi::platform::connectivity::PreferencesWifiStationSettingsStore wifi_store(hmi::profiles::generated::kSelectedNvsNamespace);
hmi::connectivity::WifiStaRegistration wifi(wifi_port, wifi_store);
hmi::platform::connectivity::EspHostedWifiAp ap_port;
hmi::connectivity::WifiApRuntime access_point(
    wifi, ap_port, hmi::connectivity::WifiApStationPolicy::keep_connected);

// 앱보다 먼저 선언해 페이지 해제 중에도 컨트롤러를 사용할 수 있게 한다.
std::optional<hmi::connectivity::WifiApWebController> ap_control;

hmi::connectivity::WifiApWebSessionSource ap_session_source() {
  hmi::connectivity::WifiApWebSessionSource session{};
  session.random = {nullptr, [](void *, std::uint8_t *out, std::size_t size) noexcept {
    // ESP32-P4에서는 부트로더가 앱 시작 시 하드웨어 난수용 내부 엔트로피를 유지한다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/bootloader_support/src/esp32p4/bootloader_esp32p4.c
    esp_fill_random(out, size);
    return true;
  }};
  std::snprintf(session.device_suffix, sizeof(session.device_suffix), "%04X",
                static_cast<unsigned>(ESP.getEfuseMac() & 0xFFFFU));
  return session;
}
#endif
#if HMI_PROFILE_HAS_TIME
hmi::platform::hmi_host::time::EspNetworkTime network_time;
#endif
#if HMI_PROFILE_HAS_MQTT
hmi::mqtt::MqttMonitor& mqtt_monitor() {
  static hmi::platform::hmi_host::mqtt::EspMqttClient client;
  char suffix[13]{};
  std::snprintf(suffix, sizeof(suffix), "%012llX", ESP.getEfuseMac() & 0xFFFFFFFFFFFFULL);
  static hmi::mqtt::MqttMonitor monitor(client.port(), {nullptr, [](void*) noexcept {
#if HMI_PROFILE_HAS_CONNECTIVITY
    return wifi.snapshot().has_ip;
#else
    return false;
#endif
  }}, suffix);
  return monitor;
}
#endif
hmi::profiles::generated::SelectedProfileApp app;
bool running = false;
#if HMI_GO_FIRST_BOOT
std::uint32_t frame_before_home = 0;
#if !HMI_SD_WIFI_PROBE
hmi::platform::hmi_host::ota::BootSlotQuery boot_slot_query;
const char* boot_slot_board_id = nullptr;
const char* boot_slot_hardware_id = nullptr;
#endif
#endif
#if HMI_PROFILE_HAS_QR && HMI_QR_CAMERA_PROBE
hmi::platform::QrCameraProbe qr_probe;
#endif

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

#if HMI_GO_FIRST_BOOT
// Arduino 3.3.9의 weak C 심볼을 덮어 써서 initArduino()가 슬롯을 먼저 승인하지 않게 한다.
// https://github.com/espressif/arduino-esp32/blob/3.3.9/cores/esp32/esp32-hal-misc.c
extern "C" bool verifyRollbackLater() {
  hmi::platform::hmi_host::ota::begin_first_boot();
  return true;
}
#endif

#if HMI_PROFILE_HAS_GOAPI
static hmi::goapi::GoDataService &go_data_service() {
  static hmi::platform::hmi_host::http::EspHttpsClient https;
  static hmi::goapi::GoDataService service(https.port(), {nullptr, [](void *) noexcept {
#if HMI_PROFILE_HAS_CONNECTIVITY
    return wifi.snapshot().has_ip;
#else
    return false;
#endif
  }});
  return service;
}
#endif

void setup() {
  Serial.begin(115200);
#if HMI_PROFILE_HAS_GOAPI
  hmi::platform::hmi_host::http::EspHttpsClient::reserve_dma_memory();
#endif
#if HMI_BOARD_JC1060P470C
  Serial.printf("[hmi] %s starting (JC1060P470C)\n",
#else
  Serial.printf("[hmi] %s starting (ESP32-P4 rev3)\n",
#endif
                hmi::profiles::generated::kSelectedProfileId);
  hmi::profiles::AppContext context{hmi::profiles::generated::kSelectedHostId, settings.port()};
#if HMI_BOARD_JC1060P470C
  context.board_id = "jc1060p470c";
#else
  context.board_id = "jc8012p4a1";
#endif
  context.clip_playback = settings.clip_playback_port();
#if HMI_PROFILE_HAS_MQTT
  context.mqtt_monitor = &mqtt_monitor();
  static const auto mqtt_settings = hmi::platform::hmi_host::mqtt::preferences_mqtt_settings_store(
      hmi::profiles::generated::kSelectedNvsNamespace);
  context.mqtt_settings_store = &mqtt_settings;
#endif
#if HMI_PROFILE_HAS_TIME
  hmi::time::TimeSyncPorts time_ports;
#if !HMI_BOARD_JC1060P470C
  time_ports.rtc = hmi::platform::hmi_host::time::board_rtc_port(board);
#endif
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
  if (ap_port.ready()) {
    auto &control = ap_control.emplace(access_point, ap_session_source());
    ap_port.attach_web_controller(&control);
    context.ap_control = &control;
  }
#endif
  const bool board_ready = board.begin();
#if HMI_GO_FIRST_BOOT
  if (!board_ready && hmi::platform::hmi_host::ota::first_boot_pending()) {
    hmi::platform::hmi_host::ota::reject_first_boot("board initialization failed");
  }
#endif
#if HMI_PROFILE_HAS_STORAGE
  const bool storage_ready = board_ready && storage.begin();
  if (board_ready) context.storage = &storage_access;
#endif
#if HMI_PROFILE_HAS_POWER
  if (board_ready && wake_guard.create()) {
    static hmi::platform::hmi_host::power::BoardScreenPower power_io(
        board, hmi::profiles::generated::kSelectedNvsNamespace, context.storage);
    hmi::power::PowerSavingPorts power_ports{};
    power_ports.backlight = power_io.backlight_port();
    power_ports.store = power_io.settings_store();
    power_ports.mcu_sleep = power_io.mcu_sleep_port();
#if HMI_PROFILE_HAS_CONNECTIVITY
    power_ports.radio = {&access_point, [](void *ap, bool suspended) noexcept {
      const bool applied = static_cast<hmi::connectivity::WifiApRuntime *>(ap)
                               ->set_station_power_suspended(suspended, lv_tick_get());
      if (applied) {
        Serial.printf("[screen-power] wifi_radio=%s\n", suspended ? "stopped" : "started");
      }
      return applied;
    }};
#endif
    if (power_controller.begin(power_ports)) context.screen_power = &power_controller;
  }
#endif
#if HMI_PROFILE_HAS_CAMERA
#if HMI_BOARD_JC1060P470C
  if (auto *camera = board_ready ? &board.camera() : nullptr) {
#else
  if (auto *camera = board.camera()) {
#endif
    static hmi::platform::embedded::BoardCameraPreview preview(*camera);
    if (preview.begin()) {
#if HMI_PROFILE_HAS_QR
      static hmi::platform::QrScanWorker qr_worker;
      context.camera_preview = &preview;
      context.qr_scanner = &qr_worker.scanner();
#endif
#if HMI_PROFILE_HAS_STORAGE
      if (storage_ready) {
        static hmi::platform::embedded::BoardGalleryStorage gallery(
            storage, board.storage(), hmi::profiles::generated::kSelectedAssetStorageRoot);
        static hmi::camera::CameraGalleryController camera_gallery(preview, gallery);
        gallery_controller = &camera_gallery;
        context.camera_controller = &camera_gallery;
      }
#endif
      if (!context.camera_controller) {
        static hmi::camera::CameraGalleryController preview_only(preview);
        context.camera_controller = &preview_only;
      }
    }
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
#if HMI_PROFILE_HAS_CAMERA && HMI_PROFILE_HAS_STORAGE
  if (gallery_controller) {
    hmi::camera::sync_gallery_media(*gallery_controller, storage_access.snapshot());
  }
#endif
#if HMI_PROFILE_HAS_GOAPI
  static const auto hardware_id = hmi::platform::hmi_host::esp_hardware_id();
  if (hardware_id[0]) context.hardware_id = hardware_id.data();
#if HMI_GO_FIRST_BOOT
  static hmi::platform::hmi_host::ota::EspOtaInstaller ota_installer;
  context.ota_install = &ota_installer.port();
#endif
#if HMI_GO_FIRST_BOOT && !HMI_SD_WIFI_PROBE
  boot_slot_board_id = context.board_id;
  boot_slot_hardware_id = hardware_id[0] ? hardware_id.data() : nullptr;
#endif
  if (board_ready && go_data_service().begin()) context.go_data = &go_data_service();
  static const auto go_key_store = hmi::platform::hmi_host::http::preferences_api_key_store(
      hmi::profiles::generated::kSelectedNvsNamespace);
  context.go_api_key_store = &go_key_store;
  static hmi::platform::settings::PreferencesTextSettings text_settings(
      hmi::profiles::generated::kSelectedNvsNamespace);
  context.text_settings = text_settings.port();
#endif
#if HMI_PROFILE_HAS_QR && HMI_QR_CAMERA_PROBE
  running = board_ready && qr_probe.attach(context.camera_preview, context.qr_scanner);
#else
#if HMI_GO_FIRST_BOOT
  frame_before_home = board.display_frame_sequence();
#endif
  running = board_ready && app.begin(context);
#if HMI_GO_FIRST_BOOT
  if (!running && hmi::platform::hmi_host::ota::first_boot_pending()) {
    hmi::platform::hmi_host::ota::reject_first_boot("GO home initialization failed");
  }
#endif
#endif
  Serial.printf("[hmi] %s %s\n", hmi::profiles::generated::kSelectedProfileId,
                running ? "ready" : "startup failed");
}

void loop() {
  if (running) {
#if HMI_PROFILE_HAS_QR && HMI_QR_CAMERA_PROBE
    qr_probe.poll();
    board.tick();
#else
#if HMI_PROFILE_HAS_GOAPI
    go_data_service().tick(lv_tick_get());
#endif
#if HMI_PROFILE_HAS_MQTT
    mqtt_monitor().tick(lv_tick_get());
#endif
#if HMI_SD_WIFI_PROBE
    poll_sd_probe();
#endif
#if HMI_PROFILE_HAS_CONNECTIVITY
    if (ap_control) {
      ap_control->tick(lv_tick_get());
    }
#endif
#if HMI_PROFILE_HAS_CAMERA && HMI_PROFILE_HAS_STORAGE
    if (gallery_controller) {
      hmi::camera::sync_gallery_media(*gallery_controller, storage_access.snapshot());
    }
#endif
    board.tick();
#if HMI_GO_FIRST_BOOT
    if (hmi::platform::hmi_host::ota::first_boot_pending() &&
        board.display_frame_confirmed_after(frame_before_home)) {
      hmi::platform::hmi_host::ota::approve_first_boot();
    }
#if !HMI_SD_WIFI_PROBE
    if (!hmi::platform::hmi_host::ota::first_boot_pending()) {
      boot_slot_query.poll(Serial, boot_slot_board_id, boot_slot_hardware_id);
    }
#endif
#endif
#if HMI_PROFILE_HAS_POWER
    if (power_controller.ready()) {
      power_controller.tick(lv_disp_get_inactive_time(nullptr));
      wake_guard.set_active(power_controller.snapshot().state != hmi::power::ScreenPowerState::awake);
    }
#endif
#endif
  }
  delay(5);
}
