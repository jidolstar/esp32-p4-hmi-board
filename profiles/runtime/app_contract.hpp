#pragma once

#include <string_view>

#include "hmi/audio/clip_playback_port.hpp"
#include "hmi/settings/level_settings_port.hpp"
#include "hmi/settings/text_settings_port.hpp"

namespace hmi::connectivity { class WifiStaRegistration; class WifiApWebController; }
namespace hmi::camera { class CameraGalleryController; class CameraPort; }
namespace hmi::qr { class Scanner; }
namespace hmi::power { class ScreenPowerController; }
namespace hmi::mqtt { class MqttMonitor; struct MqttSettingsStore; }
namespace hmi::storage { class StorageAccessPort; }
namespace hmi::time { struct TimeSyncPorts; }
namespace hmi::goapi { class GoDataService; struct ApiKeyStore; struct OtaInstallPort; }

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
  // 카메라와 갤러리 포트는 앱보다 오래 유지된다.
  hmi::camera::CameraGalleryController *camera_controller = nullptr;
  // 스캔 화면은 호스트 소유의 카메라 미리보기와 QR 작업자를 빌린다.
  hmi::camera::CameraPort *camera_preview = nullptr;
  hmi::qr::Scanner *qr_scanner = nullptr;
  hmi::power::ScreenPowerController *screen_power = nullptr;
  // 실제 또는 모의 보드의 정적 식별자다. 장치 안내 데이터를 선택할 때 사용한다.
  const char *board_id = nullptr;
  // 호스트가 소유하며 앱과 페이지보다 오래 유지한다.
  hmi::mqtt::MqttMonitor *mqtt_monitor = nullptr;
  const hmi::mqtt::MqttSettingsStore *mqtt_settings_store = nullptr;
  // 데이터 서비스는 호스트가 소유하고 앱보다 오래 유지한다.
  hmi::goapi::GoDataService *go_data = nullptr;
  const hmi::goapi::ApiKeyStore *go_api_key_store = nullptr;
  hmi::settings::TextSettingsPort text_settings{};
  // 공장 하드웨어 식별자다. 호스트가 앱 사용 기간 동안 보유한다.
  const char *hardware_id = nullptr;
  // 플랫폼이 소유하는 OTA 파일 기록과 재시작 포트다.
  const hmi::goapi::OtaInstallPort *ota_install = nullptr;
};

}  // namespace hmi::profiles
