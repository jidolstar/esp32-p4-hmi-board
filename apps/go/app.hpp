#pragma once

#include <array>
#include <memory>

#include "hmi/goapi/go_api_parser.hpp"
#include "hmi/ui/components.hpp"
#include "hmi/time/time_sync_controller.hpp"
#include "page_contract.hpp"
#include "pages/device_settings_page.hpp"
#include "pages/storage_access_lock.hpp"
#include "profiles/runtime/app_contract.hpp"

namespace hmi::apps::go {

/** GO 셸, 현재 페이지와 표시 설정의 수명을 관리한다. LVGL 화면은 호스트가 소유한다. */
class GoApp {
 public:
  ~GoApp();
  bool begin(const profiles::AppContext &context);
  bool handle_utf8_input(const char *text) noexcept {
    return !ota_view_ && page_ && page_->handle_utf8_input(text);
  }
  bool handle_key(profiles::AppKey key) noexcept {
    return !ota_view_ && page_ && page_->handle_key(key);
  }

 private:
  enum class Destination { kHome, kMonitor, kPreferences };
  enum SetupRequirement : std::uint8_t { kWifiRequired = 1, kAccountRequired = 2 };
  struct NavigationItem {
    GoApp *app = nullptr;
    Destination destination = Destination::kHome;
    const PageDescriptor *page = nullptr;
    ui::ActionButton action;
  };

  static void on_navigation(lv_event_t *event);
  static void on_start(lv_event_t *event);
  static void on_back(lv_event_t *event);
  static void on_settings(lv_event_t *event);
  static void on_setup_later(lv_event_t *event);
  static void on_setup_open(lv_event_t *event);
  static void on_home_recovery(lv_event_t *event);
  static void on_ota_confirm(lv_event_t *event);
  static void on_ota_cancel(lv_event_t *event);
  static void on_ota_exit(lv_event_t *event);
  static void on_ota_retry(lv_event_t *event);
  static void tick_services(lv_timer_t *timer);
  static void apply_navigation(lv_timer_t *timer);
  static void change_locale(void *app, i18n::Locale locale) noexcept;
  static void change_theme(void *app, ui::ThemeId id) noexcept;
  void request(Destination destination, const PageDescriptor *setting = nullptr) noexcept;
  bool show(Destination destination, const PageDescriptor *setting = nullptr);
  bool mount_home(lv_obj_t *parent);
  void refresh_shell() noexcept;
  void reset() noexcept;
  void refresh_status() noexcept;
  std::uint8_t missing_setup() const noexcept;
  bool monitoring_ready() const noexcept;
  void refresh_setup_gate(bool wifi_connecting) noexcept;
  void refresh_home_progress(lv_obj_t *icon) noexcept;
  void prompt_ota() noexcept;
  void start_ota() noexcept;
  void tick_ota(std::uint32_t now) noexcept;
  void close_ota() noexcept;

  ui::UiTheme theme_;
  i18n::Locale locale_ = i18n::Locale::ko_kr;
  std::array<NavigationItem, 3> navigation_{};
  std::unique_ptr<Page> page_;
  Destination current_ = Destination::kHome;
  Destination pending_ = Destination::kHome;
  const PageDescriptor *active_setting_ = nullptr;
  const PageDescriptor *pending_setting_ = nullptr;
  lv_obj_t *root_ = nullptr;
  lv_obj_t *body_ = nullptr;
  lv_obj_t *header_ = nullptr;
  lv_obj_t *rail_status_ = nullptr;
  lv_obj_t *rail_clock_ = nullptr;
  std::array<lv_obj_t *, 3> home_counts_{};
  std::array<lv_obj_t *, 3> home_status_{};
  std::array<lv_obj_t *, 2> home_connection_icons_{};
  lv_obj_t *home_progress_ = nullptr;
  lv_obj_t *home_updated_ = nullptr;
  lv_obj_t *home_registration_ = nullptr;
  ui::ActionButton home_update_;
  lv_obj_t *home_start_ = nullptr;
  ui::ActionButton home_recovery_;
  ui::ConfirmationWidgets setup_prompt_;
  ui::ConfirmationWidgets ota_prompt_;
  goapi::OtaInstallRequest ota_request_;
  lv_obj_t *ota_view_ = nullptr;
  lv_obj_t *ota_status_ = nullptr;
  lv_obj_t *ota_bar_ = nullptr;
  lv_obj_t *ota_percent_ = nullptr;
  ui::ActionButton ota_exit_;
  ui::ActionButton ota_retry_;
  std::uint32_t ota_restart_since_ = 0;
  bool ota_worker_started_ = false;
  bool ota_failed_ = false;
  bool ota_restart_shown_ = false;
  std::uint8_t prompted_setup_ = 0;
  lv_obj_t *viewport_ = nullptr;
  lv_obj_t *content_ = nullptr;
  lv_obj_t *title_ = nullptr;
  ui::ActionButton back_;
  lv_timer_t *navigation_timer_ = nullptr;
  lv_timer_t *services_timer_ = nullptr;
  profiles::AppContext context_{};
  time::DateTimeModel clock_{};
  time::TimeSyncController time_sync_{};
  time::TimeRuntime device_time_{&clock_, &time_sync_};
  std::unique_ptr<goapi::VisibilitySet> point_visibility_;
  std::unique_ptr<goapi::VisibilitySet> site_visibility_;
  DeviceSettingsServices device_settings_{};
  StorageAccessLock storage_lock_;
  std::uint32_t last_refresh_ = 0;
  std::uint32_t last_registration_ = 0;
  std::uint32_t last_firmware_check_ = 0;
  bool firmware_requested_ = false;
  std::uint32_t last_serial_save_ = 0;
  char saved_serial_[goapi::kDeviceSerialCapacity]{};
  bool wifi_was_connected_ = false;
  bool wifi_started_ = false;
  bool time_started_ = false;
};

}  // namespace hmi::apps::go
