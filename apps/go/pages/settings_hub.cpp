#include "settings_hub.hpp"

#include <cstring>

#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "hmi/ui/layout.hpp"
#include "firmware_update_text.hpp"
#include "monitor_status.hpp"
#include "page_registry.hpp"

namespace hmi::apps::go {
namespace {

using namespace ui;
using generated::TextId;

bool add_status_row(lv_obj_t *parent, UiTheme &theme, lv_obj_t *&value, lv_obj_t *&caption) {
  auto *row = create_panel(parent, theme, PanelRole::plain,
      {LV_PCT(100), LV_SIZE_CONTENT, 0, 4, LV_FLEX_FLOW_COLUMN});
  caption = create_label(row, "", theme, TextRole::kMuted);
  value = create_label(row, "", theme, TextRole::kBody);
  if (value) {
    configure_multiline(value, LV_SIZE_CONTENT, LV_SIZE_CONTENT, 4);
    lv_obj_set_style_max_width(value, LV_PCT(100), 0);
    lv_obj_set_style_bg_opa(value, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(value, 8, 0);
    lv_obj_set_style_pad_ver(value, 4, 0);
    lv_obj_set_style_radius(value, 8, 0);
  }
  return caption && value;
}

}  // namespace

SettingsHub::~SettingsHub() {
  if (timer_) lv_timer_del(timer_);
}

bool SettingsHub::mount(lv_obj_t *parent, const PageContext &context) {
  context_.emplace(context);
  auto &theme = context.theme;
  auto *body = create_panel(parent, theme, PanelRole::plain,
      {LV_PCT(100), LV_PCT(100), 0, 14, LV_FLEX_FLOW_ROW});
  tiles_ = create_panel(body, theme, PanelRole::plain,
      {0, LV_PCT(100), 0, 12, LV_FLEX_FLOW_ROW_WRAP,
       LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1, true});
  const lv_coord_t side_width = lv_disp_get_hor_res(lv_obj_get_disp(parent)) < 1200 ? 300 : 350;
  auto *aside = create_panel(body, theme, PanelRole::plain,
      {side_width, LV_PCT(100), 0, 14, LV_FLEX_FLOW_COLUMN,
       LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 0, true});
  if (!tiles_ || !aside || !appearance_.mount(aside, context)) return false;

  const auto *pages = generated::page_descriptors();
  for (std::size_t index = 0; index < generated::page_descriptor_count(); ++index) {
    const auto &page = pages[index];
    if (page.section != PageSection::kSettings) continue;
    auto *tile = create_navigation_row(tiles_, theme, page.dashboard_symbol, on_tile, this);
    if (!tile) return false;
    lv_obj_set_width(tile, LV_PCT(48));
    lv_obj_set_style_min_height(tile, 116, 0);
    lv_obj_set_user_data(tile, const_cast<PageDescriptor *>(&page));
  }
  firmware_ = create_navigation_row(tiles_, theme, LV_SYMBOL_REFRESH, on_update_check, this);
  if (!firmware_) return false;
  lv_obj_move_to_index(firmware_, 2);
  lv_obj_set_width(firmware_, LV_PCT(48));
  lv_obj_set_style_min_height(firmware_, 116, 0);

  auto *status = create_panel(aside, theme, PanelRole::card, {LV_PCT(100), LV_SIZE_CONTENT, 18, 12});
  lv_obj_t *wifi_caption = nullptr;
  lv_obj_t *account_caption = nullptr;
  if (!status || !labels_.add(create_label(status, "", theme, TextRole::kTitle), TextId::settings_device_status) ||
      !add_status_row(status, theme, wifi_, wifi_caption) || !labels_.add(wifi_caption, TextId::home_wifi) ||
      !add_status_row(status, theme, account_, account_caption) || !labels_.add(account_caption, TextId::home_account))
    return false;

  set_locale(context.locale);
  timer_ = lv_timer_create(poll, 250, this);
  return timer_ != nullptr;
}

void SettingsHub::set_locale(i18n::Locale locale) noexcept {
  context_->locale = locale;
  appearance_.set_locale(locale);
  labels_.refresh(locale);
  wifi_online_ = wifi_connected(context_->wifi);
  refresh_tiles();
  refresh_status();
}

void SettingsHub::refresh_tiles() {
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(tiles_); ++index) {
    auto *tile = lv_obj_get_child(tiles_, index);
    if (tile == firmware_) continue;
    const auto *page = static_cast<const PageDescriptor *>(lv_obj_get_user_data(tile));
    const auto title = generated::text_id(page->dashboard_title_key);
    const bool needs_wifi = title == TextId::settings_account || title == TextId::dashboard_card_display_data_title;
    set_navigation_row_text(tile,
        go_text::resolve(context_->locale, title),
        go_text::resolve(context_->locale, needs_wifi && !wifi_online_ ?
            TextId::monitor_status_offline : generated::text_id(page->description_key)));
  }
}

void SettingsHub::on_update_check(lv_event_t *event) {
  auto &hub = *static_cast<SettingsHub *>(lv_event_get_user_data(event));
  if (auto *data = hub.context_->data; data && wifi_connected(hub.context_->wifi)) {
    if (hub.install_available()) {
      hub.install_(hub.context_->app);
      return;
    }
    data->request_firmware_check();
    hub.refresh_firmware();
  }
}

bool SettingsHub::install_available() const noexcept {
  const auto *data = context_->data;
  return install_ && wifi_online_ && data && *data->device_serial() &&
      data->firmware_status().state == goapi::FetchState::ready &&
      data->firmware_release().availability == goapi::FirmwareAvailability::update_available;
}

void SettingsHub::refresh_firmware() {
  using goapi::FetchState;
  using goapi::FirmwareAvailability;
  auto *data = context_->data;
  auto key = TextId::updates_idle;
  if (!wifi_online_) key = TextId::updates_wifi;
  else if (!data || !*data->device_serial()) key = TextId::updates_unregistered;
  else {
    switch (data->firmware_status().state) {
      case FetchState::loading: key = TextId::updates_checking; break;
      case FetchState::failed: key = TextId::updates_failed; break;
      case FetchState::ready:
        switch (data->firmware_release().availability) {
          case FirmwareAvailability::update_available: key = TextId::updates_available; break;
          case FirmwareAvailability::up_to_date: key = TextId::updates_current; break;
          case FirmwareAvailability::unregistered: key = TextId::updates_unregistered; break;
          case FirmwareAvailability::excluded: key = TextId::updates_excluded; break;
        }
        break;
      default: break;
    }
  }
  char label[72]{};
  const auto title = go_text::resolve(context_->locale, install_available() ?
      TextId::updates_install : TextId::updates_title);
  const auto detail = key == TextId::updates_available ?
      firmware_version_text(context_->locale, data->firmware_release().version, label, sizeof(label)) :
      go_text::resolve(context_->locale, key);
  if (std::strcmp(lv_label_get_text(lv_obj_get_child(firmware_, 0)), title.text) != 0 ||
      std::strcmp(lv_label_get_text(lv_obj_get_child(firmware_, 1)), detail.text) != 0)
    set_navigation_row_text(firmware_, title, detail);
  if (wifi_online_ && data && *data->device_serial() && key != TextId::updates_checking)
    lv_obj_clear_state(firmware_, LV_STATE_DISABLED);
  else
    lv_obj_add_state(firmware_, LV_STATE_DISABLED);
}

void SettingsHub::on_tile(lv_event_t *event) {
  auto &hub = *static_cast<SettingsHub *>(lv_event_get_user_data(event));
  const auto *page = static_cast<const PageDescriptor *>(lv_obj_get_user_data(lv_event_get_target(event)));
  if (page) hub.open_(hub.context_->app, *page);
}

void SettingsHub::poll(lv_timer_t *timer) {
  static_cast<SettingsHub *>(timer->user_data)->refresh_status();
}

void SettingsHub::theme_changed() noexcept {
  appearance_.theme_changed();
  refresh_status();
}

void SettingsHub::refresh_status() {
  const bool online = wifi_connected(context_->wifi);
  if (wifi_online_ != online) {
    wifi_online_ = online;
    refresh_tiles();
  }
  refresh_firmware();
  const auto update = [&](lv_obj_t *label, TextId key, StatusTone tone) {
    const auto value = go_text::resolve(context_->locale, key);
    lv_obj_set_style_text_font(label, &hmi_go_settings_status_16_regular, 0);
    if (std::strcmp(lv_label_get_text(label), value.text) != 0) lv_label_set_text_static(label, value.text);
    style_status_badge(label, context_->theme, tone);
  };
  if (const auto *wifi = context_->wifi) {
    const auto state = wifi->snapshot();
    using State = connectivity::WifiRegistrationState;
    if (state.state == State::connected_not_saved)
      update(wifi_, TextId::wifi_status_connected_not_saved, StatusTone::attention);
    else if (state.has_ip)
      update(wifi_, TextId::home_connected, StatusTone::success);
    else if (state.state == State::connecting || state.state == State::restoring)
      update(wifi_, TextId::wifi_status_connecting, StatusTone::neutral);
    else
      update(wifi_, state.has_saved_credential ? TextId::home_disconnected : TextId::settings_device_unconfigured,
             StatusTone::error);
  } else {
    update(wifi_, TextId::setup_wifi_unavailable, StatusTone::error);
  }
  const auto *data = context_->data;
  const auto account = online ? connection_status(data) :
      data && data->configured() ? TextId::monitor_status_offline : TextId::monitor_status_setup;
  const auto tone = account == TextId::monitor_status_ready ? StatusTone::success :
      account == TextId::monitor_status_loading || account == TextId::monitor_status_offline
          ? StatusTone::neutral : StatusTone::error;
  update(account_, account == TextId::monitor_status_setup ? TextId::settings_device_unconfigured : account, tone);
}

}  // namespace hmi::apps::go
