#include <cstring>

#include "level_settings_adapter.hpp"
#include "sdl_lvgl_port.hpp"
#include "selected_profile.hpp"
#if HMI_PROFILE_HAS_POWER
#include "hmi/ui/screen_wake_guard.hpp"
#include "power/memory_screen_power_settings.hpp"
#endif
#if HMI_PROFILE_HAS_CAMERA
#include "camera/virtual_camera_port.hpp"
#include "camera/virtual_gallery_storage.hpp"
#include "hmi/camera/camera_gallery_controller.hpp"
#endif
#if HMI_PROFILE_HAS_STORAGE
#include "storage/virtual_storage_access.hpp"
#endif
#if HMI_PROFILE_HAS_TIME
#include "time/virtual_time_sync_ports.hpp"
#endif
#if HMI_PROFILE_HAS_CONNECTIVITY
#include "connectivity/virtual_wifi_ap.hpp"
#include "connectivity/virtual_wifi_sta.hpp"
#include "hmi/connectivity/wifi_ap_web_controller.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#endif

int main(int argc, char **argv) {
  const bool capture = argc == 3 && std::strcmp(argv[1], "--screenshot") == 0;
  const bool smoke = capture || (argc == 2 && std::strcmp(argv[1], "--smoke") == 0);
  hmi::platform::windows::SdlLvglPort port;
  if (!port.begin("ESP32-P4 10.1-inch HMI", !smoke)) {
    return 1;
  }
  hmi::platform::windows::LevelSettingsAdapter settings(port);
  hmi::profiles::AppContext context{hmi::profiles::generated::kSelectedHostId, settings.port()};
  context.clip_playback = settings.clip_playback_port();
#if HMI_PROFILE_HAS_STORAGE
  hmi::platform::windows::VirtualStorageAccess storage;
  context.storage = &storage;
#endif
#if HMI_PROFILE_HAS_CAMERA
  hmi::platform::windows::camera::VirtualCameraPort camera;
  hmi::platform::windows::camera::VirtualGalleryStorage gallery;
  hmi::camera::CameraGalleryController camera_controller(camera, gallery);
  context.camera_controller = &camera_controller;
#if HMI_PROFILE_HAS_STORAGE
  storage.request(hmi::storage::StorageOperation::inspect);
#endif
#endif
#if HMI_PROFILE_HAS_CONNECTIVITY
  hmi::platform::connectivity::VirtualWifiSta wifi_port;
  hmi::platform::connectivity::MemoryWifiStationSettingsStore wifi_store;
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
  hmi::platform::windows::power::MemoryScreenPowerSettings power_store;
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
  power_ports.store = power_store.store();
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
    return capture && !port.save_screenshot(argv[2]) ? 3 : 0;
  }
  using App = hmi::profiles::generated::SelectedProfileApp;
  port.set_text_input({
      &app,
      [](void *context, const char *text) { static_cast<App *>(context)->handle_utf8_input(text); },
      [](void *context, hmi::profiles::AppKey key) { static_cast<App *>(context)->handle_key(key); },
  });
  while (port.process_events()) {
#if HMI_PROFILE_HAS_CAMERA
    camera.advance();
    gallery.advance();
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
