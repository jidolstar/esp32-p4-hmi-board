#include "pages/date_time/date_time_page.hpp"

#include <array>

#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "generated/fixed_fonts.hpp"
#include "generated/text_catalog.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;
using hmi::ui::DateTimeNetworkWait;
using hmi::ui::DateTimeText;

constexpr std::array kCaptionIds = {
    TextId::date_time_current_title,
    TextId::date_time_source_title,
    TextId::date_time_rtc_title,
    TextId::date_time_network_title,
    TextId::date_time_editor_title,
    TextId::date_time_editor_note,
    TextId::date_time_field_year,
    TextId::date_time_field_month,
    TextId::date_time_field_day,
    TextId::date_time_field_hour,
    TextId::date_time_field_minute,
    TextId::date_time_field_second,
    TextId::date_time_source_manual,
    TextId::date_time_source_rtc,
    TextId::date_time_source_network,
    TextId::date_time_source_unset,
    TextId::date_time_rtc_ready,
    TextId::date_time_rtc_invalid,
    TextId::date_time_rtc_unsupported,
    TextId::date_time_rtc_read_error,
    TextId::date_time_rtc_write_error,
    TextId::date_time_network_wifi_unconfigured,
    TextId::date_time_network_wifi_off,
    TextId::date_time_network_waiting,
    TextId::wifi_status_connecting,
    TextId::date_time_network_wifi_disconnected,
    TextId::date_time_network_idle,
    TextId::date_time_network_syncing,
    TextId::date_time_network_synced,
    TextId::date_time_network_retry,
    TextId::date_time_apply_ready,
    TextId::date_time_apply_success,
    TextId::date_time_apply_partial,
    TextId::date_time_apply_invalid,
    TextId::date_time_apply_system_error,
    TextId::date_time_action_reset,
    TextId::date_time_action_apply,
    TextId::date_time_value_unset,
    TextId::date_time_action_decrease,
    TextId::date_time_action_increase,
    TextId::date_time_current_date_format,
    TextId::date_time_current_time_format,
};
static_assert(kCaptionIds.size() == static_cast<std::size_t>(DateTimeText::count));

hmi::ui::DateTimeCaption date_time_caption(hmi::i18n::Locale locale,
                                           DateTimeText id) noexcept {
  const auto text_id = kCaptionIds[static_cast<std::size_t>(id)];
  return {generated::text(locale, text_id).data(),
          generated::fixed_font(generated::typography(text_id))};
}

DateTimeNetworkWait date_time_network_wait(const void* context) noexcept {
  const auto* registration = static_cast<const hmi::connectivity::WifiStaRegistration*>(context);
  if (!registration) {
    return DateTimeNetworkWait::no_network;
  }
  if (registration->suspended_for_power()) {
    return DateTimeNetworkWait::radio_off;
  }
  // 실제 연결 진행 중에만 연결 대기나 IP 대기를 표시한다.
  const auto status = registration->snapshot();
  if (status.link_connected && !status.has_ip) {
    return DateTimeNetworkWait::awaiting_ip;
  }
  using hmi::connectivity::WifiRegistrationState;
  if (status.state == WifiRegistrationState::connecting ||
      status.state == WifiRegistrationState::restoring) {
    return DateTimeNetworkWait::connecting;
  }
  return status.has_saved_credential ? DateTimeNetworkWait::disconnected
                                     : DateTimeNetworkWait::no_network;
}

}  // namespace

bool DateTimePage::mount(lv_obj_t* parent, const PageContext& context) {
  return view_.mount(parent, {context.theme, context.time_runtime, context.locale,
                              date_time_caption, date_time_network_wait,
                              context.wifi_registration});
}

void DateTimePage::set_locale(hmi::i18n::Locale locale) {
  view_.set_locale(locale);
}

}  // namespace hmi::samples::suite
