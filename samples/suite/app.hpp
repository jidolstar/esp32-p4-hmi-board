#pragma once

#include <memory>

#include "dashboard/dashboard_page.hpp"
#include "hmi/settings/level_settings.hpp"
#include "hmi/time/time_sync_controller.hpp"
#include "hmi/ui/theme.hpp"
#include "page_contract.hpp"
#include "profiles/runtime/app_contract.hpp"

namespace hmi::samples::suite {

/** Dashboard와 활성 페이지의 수명을 관리한다. 부모 LVGL 화면은 호스트가 소유한다. */
class SampleSuiteApp {
 public:
  ~SampleSuiteApp();
  bool begin(const profiles::AppContext &context);
  bool handle_utf8_input(const char *text) noexcept;
  bool handle_key(profiles::AppKey key) noexcept;

 private:
  static void on_select(void *context, const PageDescriptor &page);
  static void on_back(lv_event_t *event);
  static void request_dashboard(void *context);
  static void on_locale(lv_event_t *event);
  static void on_theme(lv_event_t *event);
  static void on_theme_choice(lv_event_t *event);
  static void apply_navigation(lv_timer_t *timer);
  void open_page(const PageDescriptor &descriptor);
  void close_page();

  void refresh_locale();
  void refresh_header();
  void refresh_theme_button();
  void open_theme_menu();
  void close_theme_menu();

  hmi::ui::UiTheme theme_;
  hmi::settings::LevelSettings levels_;
  // 페이지를 닫아도 시각과 동기화 정책은 앱 수명 동안 유지된다.
  hmi::time::DateTimeModel time_model_;
  hmi::time::TimeSyncController time_controller_;
  hmi::time::TimeRuntime time_runtime_{&time_model_, &time_controller_};
  lv_timer_t *time_timer_ = nullptr;
  hmi::connectivity::WifiStaRegistration *wifi_registration_ = nullptr;
  hmi::connectivity::WifiApWebController *ap_control_ = nullptr;
  hmi::storage::StorageAccessPort *storage_ = nullptr;
  hmi::camera::CameraGalleryController *camera_controller_ = nullptr;
  hmi::power::ScreenPowerController *screen_power_ = nullptr;
  const char *board_id_ = nullptr;
  hmi::mqtt::MqttMonitor *mqtt_monitor_ = nullptr;
  const hmi::mqtt::MqttSettingsStore *mqtt_settings_store_ = nullptr;
  hmi::audio::ClipPlaybackPort clip_playback_{};
  profiles::WifiInputTrace wifi_input_trace_ = nullptr;
  DashboardPage dashboard_;
  std::unique_ptr<SamplePage> page_;
  hmi::i18n::Locale locale_ = hmi::i18n::Locale::en_us;
  const PageDescriptor *active_page_ = nullptr;
  lv_obj_t *locale_label_ = nullptr;
  lv_obj_t *theme_label_ = nullptr;
  lv_obj_t *theme_scrim_ = nullptr;
  lv_obj_t *back_button_ = nullptr;
  lv_obj_t *back_label_ = nullptr;
  lv_obj_t *brand_tile_ = nullptr;
  lv_obj_t *title_ = nullptr;
  const PageDescriptor *pending_page_ = nullptr;
  lv_obj_t *root_ = nullptr;
  lv_obj_t *page_shell_ = nullptr;
  lv_timer_t *navigation_timer_ = nullptr;
  lv_timer_t *wifi_timer_ = nullptr;
  bool wifi_started_ = false;
};

}  // namespace hmi::samples::suite
