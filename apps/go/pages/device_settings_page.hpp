#pragma once

#include "hmi/goapi/visibility_set.hpp"
#include "hmi/time/time_sync_controller.hpp"
#include "hmi/ui/layout.hpp"
#include "page_contract.hpp"

namespace hmi::apps::go {

class StorageAccessLock;

/** 화면들이 공유하는 장치 계약이다. 서비스와 저장소는 앱 또는 호스트가 소유한다. */
struct DeviceSettingsServices {
  settings::LevelSettingsPort levels{};
  power::ScreenPowerController *screen_power = nullptr;
  const time::TimeRuntime *time_runtime = nullptr;
  settings::TextSettingsPort text_settings{};
  goapi::VisibilitySet *point_visibility = nullptr;
  goapi::VisibilitySet *site_visibility = nullptr;
  storage::StorageAccessPort *storage = nullptr;
  StorageAccessLock *storage_lock = nullptr;
};

struct DevicePageContext {
  ui::UiTheme *theme = nullptr;
  i18n::Locale locale = i18n::Locale::ko_kr;
  const settings::LevelSettingsPort *level_settings = nullptr;
  power::ScreenPowerController *screen_power = nullptr;
  settings::TextSettingsPort text_settings{};
  goapi::VisibilitySet *point_visibility = nullptr;
  goapi::VisibilitySet *site_visibility = nullptr;
  goapi::GoDataService *go_data = nullptr;
  connectivity::WifiStaRegistration *wifi = nullptr;
  void *app = nullptr;
  void (*open_wifi)(void *) noexcept = nullptr;
};

/** 상세 화면에는 공통 제목과 뒤로 가기가 이미 있으므로 본문만 만든다. */
class DeviceSettingsPage : public Page {
 public:
  bool mount(lv_obj_t *parent, const PageContext &context) final {
    if (!context.device) return false;
    const auto &service = *context.device;
    return create(parent, {&context.theme, context.locale, &service.levels, service.screen_power,
        service.text_settings, service.point_visibility,
        service.site_visibility, context.data, context.wifi, context.app, context.open_wifi});
  }
  void set_locale(i18n::Locale) noexcept final {}

 protected:
  virtual bool create(lv_obj_t *, const DevicePageContext &) = 0;
  virtual void destroy() noexcept = 0;
};

inline void configure_settings_body(lv_obj_t *root, ui::UiTheme &theme) noexcept {
  theme.apply_transparent(root);
  lv_obj_set_size(root, LV_PCT(100), LV_PCT(100));
  lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(root, 0, 0);
  lv_obj_set_style_pad_row(root, 10, 0);
  lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
}

}  // namespace hmi::apps::go
