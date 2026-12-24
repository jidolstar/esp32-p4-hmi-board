#pragma once

#include "hmi/i18n/locale.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "hmi/ui/theme.hpp"
#include "profiles/runtime/page_descriptor.hpp"
#include "profiles/runtime/app_contract.hpp"

namespace hmi::apps::go {

inline constexpr char kGoApiBaseUrl[] = "https://go.polylink.co.kr/api/external/v1";
inline constexpr char kGoRegistrationUrl[] = "https://go.polylink.co.kr/api/hmi/v1/registration";
inline constexpr char kGoFirmwareLatestUrl[] = "https://go.polylink.co.kr/api/hmi/v1/releases/latest";
struct DeviceSettingsServices;

inline bool wifi_connected(const connectivity::WifiStaRegistration *wifi) noexcept {
  return wifi && wifi->snapshot().has_ip;
}

/** 앱 소유의 표시 설정이다. 테마와 콜백 대상은 페이지보다 오래 유지된다. */
struct PageContext {
  ui::UiTheme &theme;
  i18n::Locale locale;
  void *app;
  void (*set_locale)(void *, i18n::Locale) noexcept;
  void (*set_theme)(void *, ui::ThemeId) noexcept;
  void (*back)(void *) noexcept;
  goapi::GoDataService *data;
  connectivity::WifiStaRegistration *wifi;
  const goapi::ApiKeyStore *key_store;
  const DeviceSettingsServices *device = nullptr;
  void (*open_wifi)(void *) noexcept = nullptr;
  camera::CameraPort *camera_preview = nullptr;
  qr::Scanner *qr_scanner = nullptr;
};

/** 등록된 GO 페이지다. 앱이 페이지 객체와 위젯의 부모 영역을 차례로 정리한다. */
class Page {
 public:
  virtual ~Page() = default;
  virtual bool mount(lv_obj_t *parent, const PageContext &context) = 0;
  virtual void set_locale(i18n::Locale locale) noexcept = 0;
  virtual void theme_changed() noexcept {}
  virtual bool handle_utf8_input(const char *) noexcept { return false; }
  virtual bool handle_key(profiles::AppKey) noexcept { return false; }
};

using profiles::PageSection;
using PageDescriptor = profiles::PageDescriptor<Page>;

}  // namespace hmi::apps::go
