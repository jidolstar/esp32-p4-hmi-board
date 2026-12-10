#pragma once

#include <string_view>

#include "hmi/audio/clip_playback_port.hpp"
#include "hmi/settings/level_settings_port.hpp"

namespace hmi::connectivity { class WifiStaRegistration; class WifiApWebController; }
namespace hmi::storage { class StorageAccessPort; }
namespace hmi::time { struct TimeSyncPorts; }

namespace hmi::profiles {

enum class AppKey { backspace, enter, cursor_left, cursor_right };
using WifiInputTrace = void (*)(std::string_view ssid, std::string_view password);

/** 호스트가 앱에 전달하는 플랫폼 비종속 시작 정보다. 이름은 앱보다 오래 유지한다. */
struct AppContext {
  const char *host_name = nullptr;
  hmi::settings::LevelSettingsPort level_settings{};
  // 등록 서비스는 호스트가 소유하며 앱과 페이지보다 오래 유지한다.
  hmi::connectivity::WifiStaRegistration *wifi_registration = nullptr;
  // 진단 호스트가 연결 버튼을 누른 순간에만 편집 버퍼의 비소유 뷰를 받는다.
  WifiInputTrace wifi_input_trace = nullptr;
  // 저장소 서비스는 호스트가 앱보다 오래 보유한다.
  hmi::storage::StorageAccessPort *storage = nullptr;
  // 앱이 시작할 때 계약을 복사한다. 콜백의 context는 앱보다 오래 유지한다.
  const hmi::time::TimeSyncPorts *time_ports = nullptr;
  hmi::audio::ClipPlaybackPort clip_playback{};
  // AP 제어 서비스와 그 포트는 호스트가 소유한다.
  hmi::connectivity::WifiApWebController *ap_control = nullptr;
};

}  // namespace hmi::profiles
