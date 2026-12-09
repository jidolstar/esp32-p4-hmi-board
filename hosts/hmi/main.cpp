#include <Arduino.h>

#include "board.hpp"
#include "level_settings_adapter.hpp"
#include "selected_profile.hpp"
#if HMI_PROFILE_HAS_CONNECTIVITY
#include "connectivity/esp_hosted_wifi_sta.hpp"
#include "connectivity/preferences_wifi_station_settings_store.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#endif

namespace {

hmi::boards::jc8012p4a1::Board board;
hmi::platform::embedded::LevelSettingsAdapter settings(board, hmi::profiles::generated::kSelectedNvsNamespace);
#if HMI_PROFILE_HAS_CONNECTIVITY
hmi::platform::connectivity::EspHostedWifiSta wifi_port;
hmi::platform::connectivity::PreferencesWifiStationSettingsStore wifi_store(hmi::profiles::generated::kSelectedNvsNamespace);
hmi::connectivity::WifiStaRegistration wifi(wifi_port, wifi_store);
#endif
hmi::profiles::generated::SelectedProfileApp app;
bool running = false;

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("[hmi] %s starting (ESP32-P4 rev3)\n",
                hmi::profiles::generated::kSelectedProfileId);
  hmi::profiles::AppContext context{hmi::profiles::generated::kSelectedHostId, settings.port()};
#if HMI_PROFILE_HAS_CONNECTIVITY
  context.wifi_registration = &wifi;
#endif
  running = board.begin() && app.begin(context);
  Serial.printf("[hmi] %s %s\n", hmi::profiles::generated::kSelectedProfileId,
                running ? "ready" : "startup failed");
}

void loop() {
  if (running) {
    board.tick();
  }
  delay(5);
}
