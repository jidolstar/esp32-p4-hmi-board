#pragma once

#include "hmi/connectivity/wifi_station_settings_store.hpp"

namespace hmi::platform::connectivity {

/** Windows 사용자 자격 증명 관리자에 시뮬레이터의 Wi-Fi 설정을 프로필별로 보관한다. */
class WindowsWifiStationSettingsStore final : public hmi::connectivity::WifiStationSettingsStore {
 public:
  explicit WindowsWifiStationSettingsStore(const char* profile_id) noexcept;
  bool erase() override;

 private:
  using History = hmi::connectivity::WifiStationHistory;
  hmi::connectivity::WifiStationSettingsLoadStatus read_history(History& history) override;
  bool write_history(const History& history) override;
  char target_[96]{};
};

}  // namespace hmi::platform::connectivity
