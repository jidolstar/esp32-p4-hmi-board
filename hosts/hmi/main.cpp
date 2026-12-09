#include <Arduino.h>

#include "board.hpp"
#include "level_settings_adapter.hpp"
#include "selected_profile.hpp"

namespace {

hmi::boards::jc8012p4a1::Board board;
hmi::platform::embedded::LevelSettingsAdapter settings(board, hmi::profiles::generated::kSelectedNvsNamespace);
hmi::profiles::generated::SelectedProfileApp app;
bool running = false;

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("[hmi] %s starting (ESP32-P4 rev3)\n",
                hmi::profiles::generated::kSelectedProfileId);
  running = board.begin() && app.begin({hmi::profiles::generated::kSelectedHostId, settings.port()});
  Serial.printf("[hmi] %s %s\n", hmi::profiles::generated::kSelectedProfileId,
                running ? "ready" : "startup failed");
}

void loop() {
  if (running) {
    board.tick();
  }
  delay(5);
}
