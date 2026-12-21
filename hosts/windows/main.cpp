#include <cstdio>
#include <cstring>

#include "level_settings_adapter.hpp"
#include "sdl_lvgl_port.hpp"
#include "selected_profile.hpp"
#include "settings/registry_settings.hpp"
#if HMI_PROFILE_HAS_GOAPI
#include "hmi/goapi/go_data_service.hpp"
#include "http/winhttp_client.hpp"
#include "http/windows_api_key_store.hpp"
#endif
#if HMI_PROFILE_HAS_MQTT
#include <random>
#include "hmi/mqtt/mqtt_monitor.hpp"
#include "mqtt/winsock_mqtt_client.hpp"
#include "mqtt/registry_mqtt_settings_store.hpp"
#endif
#if HMI_PROFILE_HAS_POWER
#include "hmi/ui/screen_wake_guard.hpp"
#include "power/registry_screen_power_settings.hpp"
#endif
#if HMI_PROFILE_HAS_CAMERA
#include "camera/virtual_camera_port.hpp"
#include "hmi/camera/camera_gallery_controller.hpp"
#endif
#if HMI_PROFILE_HAS_QR
#include "qr/scan_worker.hpp"
#endif
#if HMI_PROFILE_HAS_STORAGE
#include "hmi/storage/storage_access_controller.hpp"
#include "storage/virtual_storage_access.hpp"
#endif
#if HMI_PROFILE_HAS_STORAGE && HMI_PROFILE_HAS_CAMERA
#include "camera/virtual_gallery_storage.hpp"
#include "hmi/camera/gallery_media_sync.hpp"
#endif
#if HMI_PROFILE_HAS_TIME
#include "time/virtual_time_sync_ports.hpp"
#endif
#if HMI_PROFILE_HAS_CONNECTIVITY
#include "connectivity/virtual_wifi_ap.hpp"
#include "connectivity/virtual_wifi_sta.hpp"
#include "connectivity/windows_wifi_station_settings_store.hpp"
#include "hmi/connectivity/wifi_ap_web_controller.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#endif

int main(int argc, char **argv) {
  const char *title = "ESP32-P4 10.1-inch HMI (JC8012P4A1)";
  const char *board_id = "jc8012p4a1";
  auto width = hmi::display::kWidth;
  auto height = hmi::display::kHeight;
  const char *screenshot = nullptr;
  bool smoke = false;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--board") == 0 && i + 1 < argc) {
      const char *board = argv[++i];
      if (std::strcmp(board, "jc1060p470c") == 0) {
        board_id = board;
        title = "ESP32-P4 7-inch HMI (JC1060P470C)";
        width = 1024;
        height = 600;
        continue;
      }
      if (std::strcmp(board, "jc8012p4a1") == 0) {
        board_id = board;
        title = "ESP32-P4 10.1-inch HMI (JC8012P4A1)";
        width = hmi::display::kWidth;
        height = hmi::display::kHeight;
        continue;
      }
    } else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
      screenshot = argv[++i];
      smoke = true;
      continue;
    } else if (std::strcmp(argv[i], "--smoke") == 0) {
      smoke = true;
      continue;
    }
    std::fputs("Usage: simulator [--board jc8012p4a1|jc1060p470c] [--smoke|--screenshot PATH]\n",
               stderr);
    return 4;
  }
  hmi::platform::windows::SdlLvglPort port;
  if (!port.begin(title, !smoke, width, height)) {
    return 1;
  }
  hmi::platform::windows::RegistrySettings registry_settings(hmi::profiles::generated::kSelectedProfileId);
  hmi::platform::windows::LevelSettingsAdapter settings(port, &registry_settings);
  hmi::profiles::AppContext context{hmi::profiles::generated::kSelectedHostId, settings.port()};
  context.board_id = board_id;
  context.clip_playback = settings.clip_playback_port();
#if HMI_PROFILE_HAS_GOAPI
  hmi::platform::windows::http::WinHttpClient https;
  hmi::goapi::GoDataService go_data(https.port(), {nullptr, [](void *) noexcept { return true; }});
  if (go_data.begin()) context.go_data = &go_data;
  const auto go_key_store = hmi::platform::windows::http::windows_api_key_store(
      hmi::profiles::generated::kSelectedProfileId);
  context.go_api_key_store = &go_key_store;
  context.text_settings = registry_settings.text_port();
#endif
#if HMI_PROFILE_HAS_MQTT
  hmi::platform::windows::mqtt::WinsockMqttClient mqtt_client;
  char mqtt_id[9]{};
  std::snprintf(mqtt_id, sizeof(mqtt_id), "%08X", static_cast<unsigned>(std::random_device{}()));
  hmi::mqtt::MqttMonitor mqtt_monitor(mqtt_client.port(),
      {nullptr, [](void*) noexcept { return true; }}, mqtt_id);
  context.mqtt_monitor = &mqtt_monitor;
  const auto mqtt_settings = hmi::platform::windows::mqtt::registry_mqtt_settings_store(
      hmi::profiles::generated::kSelectedProfileId);
  context.mqtt_settings_store = &mqtt_settings;
#endif
#if HMI_PROFILE_HAS_STORAGE
  hmi::platform::windows::VirtualStorageAccess storage;
  hmi::storage::StorageAccessController storage_access(storage);
  context.storage = &storage_access;
#endif
#if HMI_PROFILE_HAS_CAMERA
  hmi::platform::windows::camera::VirtualCameraPort camera;
#if HMI_PROFILE_HAS_QR
  hmi::platform::QrScanWorker qr_worker;
  context.camera_preview = &camera;
  context.qr_scanner = &qr_worker.scanner();
#endif
#if HMI_PROFILE_HAS_STORAGE
  hmi::platform::windows::camera::VirtualGalleryStorage gallery(&storage);
  hmi::camera::CameraGalleryController camera_controller(camera, gallery);
  storage_access.request(hmi::storage::StorageOperation::inspect);
  hmi::camera::sync_gallery_media(camera_controller, storage_access.snapshot());
#else
  hmi::camera::CameraGalleryController camera_controller(camera);
#endif
  context.camera_controller = &camera_controller;
#endif
#if HMI_PROFILE_HAS_CONNECTIVITY
  hmi::platform::connectivity::VirtualWifiSta wifi_port;
  hmi::platform::connectivity::WindowsWifiStationSettingsStore wifi_store(
      hmi::profiles::generated::kSelectedProfileId);
  hmi::connectivity::WifiStaRegistration wifi(wifi_port, wifi_store);
  context.wifi_registration = &wifi;
  hmi::platform::connectivity::VirtualWifiAp ap_port;
  hmi::connectivity::WifiApRuntime access_point(
      wifi, ap_port, hmi::connectivity::WifiApStationPolicy::keep_connected);
  // 가상 AP는 실제 무선이나 웹 서버를 열지 않으므로 재현 가능한 세션 값을 사용한다.
  std::uint32_t random_state = 0x53A71D2BU;
  hmi::connectivity::WifiApWebSessionSource session{};
  session.random = {&random_state, [](void *context, std::uint8_t *out, std::size_t size) noexcept {
    auto &state = *static_cast<std::uint32_t *>(context);
    for (std::size_t index = 0; index < size; ++index) {
      state = state * 1664525U + 1013904223U;
      out[index] = static_cast<std::uint8_t>(state >> 24U);
    }
    return true;
  }};
  std::memcpy(session.device_suffix, "BEEF", 5U);
  hmi::connectivity::WifiApWebController ap_control(access_point, session);
  context.ap_control = &ap_control;
#endif
#if HMI_PROFILE_HAS_TIME
  hmi::platform::windows::time::VirtualTimeSyncPorts time;
  auto time_ports = time.ports();
  time_ports.rtc = {};
  context.time_ports = &time_ports;
#endif
#if HMI_PROFILE_HAS_POWER
  using namespace hmi::power;
  ScreenPowerController power;
  hmi::ui::ScreenWakeGuard wake_guard;
  struct SleepContext {
    hmi::platform::windows::SdlLvglPort &display;
    const hmi::profiles::AppContext &services;
  } sleep_context{port, context};
  PowerSavingPorts power_ports{};
  power_ports.backlight = {&port, [](void *display, BacklightMode mode) noexcept {
    const int level = mode == BacklightMode::off ? 0 : mode == BacklightMode::dimmed ? 1 : -1;
    return static_cast<hmi::platform::windows::SdlLvglPort *>(display)->set_backlight_override(level);
  }};
  power_ports.store = hmi::platform::windows::power::registry_screen_power_settings(registry_settings);
#if HMI_PROFILE_HAS_CONNECTIVITY
  power_ports.radio = {&access_point, [](void *ap, bool suspend) noexcept {
    return static_cast<hmi::connectivity::WifiApRuntime *>(ap)->set_station_power_suspended(suspend, lv_tick_get());
  }};
#endif
  power_ports.mcu_sleep = {&sleep_context, [](void *owner) noexcept {
    const auto& services = static_cast<SleepContext *>(owner)->services;
#if HMI_PROFILE_HAS_STORAGE
    if (services.storage) {
      const auto sd = services.storage->snapshot();
      if (sd.usb_active || sd.result == hmi::storage::StorageResult::busy) return false;
    }
#endif
#if HMI_PROFILE_HAS_CAMERA
    if (services.camera_controller) {
      const auto session = services.camera_controller->snapshot().session;
      if (session != hmi::camera::CameraSession::idle && session != hmi::camera::CameraSession::failed) return false;
    }
#endif
    const auto& audio = services.clip_playback;
    if (!audio.snapshot) return true;
    using hmi::audio::ClipState;
    const auto state = audio.snapshot(audio.context).state;
    return state != ClipState::starting && state != ClipState::playing && state != ClipState::pausing;
  }, [](void *owner) noexcept { return static_cast<SleepContext *>(owner)->display.wait_for_wake(); }};
  if (wake_guard.create() && power.begin(power_ports)) context.screen_power = &power;
#endif
  hmi::profiles::generated::SelectedProfileApp app;
  if (!app.begin(context)) {
    return 2;
  }
  if (smoke) {
    lv_refr_now(nullptr);
    return screenshot && !port.save_screenshot(screenshot) ? 3 : 0;
  }
  using App = hmi::profiles::generated::SelectedProfileApp;
  port.set_text_input({
      &app,
      [](void *context, const char *text) { static_cast<App *>(context)->handle_utf8_input(text); },
      [](void *context, hmi::profiles::AppKey key) { static_cast<App *>(context)->handle_key(key); },
  });
  while (port.process_events()) {
#if HMI_PROFILE_HAS_GOAPI
    go_data.tick(lv_tick_get());
#endif
#if HMI_PROFILE_HAS_MQTT
    mqtt_monitor.tick(lv_tick_get());
#endif
#if HMI_PROFILE_HAS_CAMERA
    camera.advance();
#if HMI_PROFILE_HAS_STORAGE
    gallery.advance();
    hmi::camera::sync_gallery_media(camera_controller, storage_access.snapshot());
#endif
#endif
#if HMI_PROFILE_HAS_CONNECTIVITY
    ap_control.tick(lv_tick_get());
#endif
#if HMI_PROFILE_HAS_TIME
#if HMI_PROFILE_HAS_CONNECTIVITY
    time.set_has_ip(wifi_port.has_ip());
#endif
    time.tick();
#endif
    port.tick();
#if HMI_PROFILE_HAS_POWER
    if (context.screen_power) {
      power.tick(lv_disp_get_inactive_time(nullptr));
      wake_guard.set_active(power.snapshot().state != ScreenPowerState::awake);
    }
#endif
    SDL_Delay(5);
  }
  return 0;
}
