#include "date_time_page.hpp"

#include <cstdio>
#include <cstring>
#include <iterator>

#include "hmi/i18n/format.hpp"
#include "hmi/ui/layout.hpp"
#include "pages/device_settings_page.hpp"

namespace hmi::apps::go {
namespace {

using namespace ui;
using generated::TextId;
using namespace hmi::time;

constexpr lv_coord_t kClockPanelHeight = 264;
constexpr lv_coord_t kPanelGap = 12;

TextId source_text(TimeSource source) {
  switch (source) {
    case TimeSource::manual: return TextId::date_time_source_manual;
    case TimeSource::rtc: return TextId::date_time_source_rtc;
    case TimeSource::network: return TextId::date_time_source_network;
    case TimeSource::unset: return TextId::date_time_source_unset;
  }
  return TextId::date_time_source_unset;
}

TextId rtc_text(RtcStatus status) {
  switch (status) {
    case RtcStatus::ready: return TextId::date_time_rtc_ready;
    case RtcStatus::invalid: return TextId::date_time_rtc_invalid;
    case RtcStatus::not_detected: return TextId::date_time_rtc_unsupported;
    case RtcStatus::read_error: return TextId::date_time_rtc_read_error;
    case RtcStatus::write_error: return TextId::date_time_rtc_write_error;
  }
  return TextId::date_time_rtc_unsupported;
}

TextId network_text(NetworkState state) {
  switch (state) {
    case NetworkState::idle: return TextId::date_time_network_idle;
    case NetworkState::waiting_for_ip: return TextId::date_time_network_waiting;
    case NetworkState::syncing: return TextId::date_time_network_syncing;
    case NetworkState::synced: return TextId::date_time_network_synced;
    case NetworkState::retry_waiting: return TextId::date_time_network_retry;
  }
  return TextId::date_time_network_idle;
}

}  // namespace

DateTimePage::~DateTimePage() {
  if (timer_) lv_timer_del(timer_);
}

bool DateTimePage::mount(lv_obj_t *parent, const PageContext &context) {
  context_.emplace(context);
  auto &theme = context.theme;
  auto *body = create_panel(parent, theme, PanelRole::plain,
      {LV_PCT(100), kClockPanelHeight, 0, kPanelGap, LV_FLEX_FLOW_ROW});
  auto *clock = create_panel(body, theme, PanelRole::card, {0, LV_PCT(100), 24, 12,
      LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, 1});
  auto *face = create_panel(clock, theme, PanelRole::plain, {LV_PCT(100), LV_SIZE_CONTENT, 0, 11});
  auto *source_bar = create_panel(clock, theme, PanelRole::tonal,
      {LV_PCT(100), 44, 12, 12, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  auto *sync = create_panel(body, theme, PanelRole::plain, {LV_PCT(38), LV_PCT(100), 0, kPanelGap});
  const PanelLayout status_layout{LV_PCT(100), 0, 24, 10,
      LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, 1};
  auto *rtc_card = create_panel(sync, theme, PanelRole::card, status_layout);
  auto *network_card = create_panel(sync, theme, PanelRole::card, status_layout);
  if (!face || !source_bar || !rtc_card || !network_card ||
      !labels_.add(create_label(face, "", theme, TextRole::kTitle), TextId::date_time_current_title))
    return false;
  date_ = create_label(face, "", theme, TextRole::kBody);
  time_ = create_label(face, "", theme, TextRole::kBody);
  if (!date_ || !time_) return false;
  lv_obj_set_style_text_font(date_, generated::fixed_font(generated::TypographyRole::clock_date), 0);
  lv_obj_set_style_text_font(time_, generated::fixed_font(generated::TypographyRole::clock_time), 0);

  if (!labels_.add(create_label(source_bar, "", theme, TextRole::kMuted), TextId::date_time_source_title) ||
      !labels_.add(create_label(rtc_card, "", theme, TextRole::kTitle), TextId::date_time_rtc_title) ||
      !labels_.add(create_label(network_card, "", theme, TextRole::kTitle), TextId::date_time_network_title))
    return false;
  source_ = create_label(source_bar, "", theme, TextRole::kAccent);
  rtc_ = create_paragraph(rtc_card, theme, TextRole::kBody);
  network_ = create_paragraph(network_card, theme, TextRole::kBody);
  if (!source_ || !rtc_ || !network_) return false;
  set_locale(context.locale);
  timer_ = lv_timer_create(on_timer, 200, this);
  return timer_ != nullptr;
}

void DateTimePage::set_locale(i18n::Locale locale) noexcept {
  context_->locale = locale;
  labels_.refresh(locale);
  refresh();
}

void DateTimePage::on_timer(lv_timer_t *timer) {
  static_cast<DateTimePage *>(timer->user_data)->refresh();
}

void DateTimePage::refresh() {
  const auto *runtime = context_->device ? context_->device->time_runtime : nullptr;
  const bool available = runtime && runtime->valid();
  const auto state = available ? runtime->controller->snapshot() : TimeSyncSnapshot{};
  const auto locale = context_->locale;
  const auto update = [](lv_obj_t *label, const char *value) {
    if (std::strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
  };
  if (available && runtime->model->has_value()) {
    const auto value = runtime->model->value();
    const unsigned hour = value.hour % 12;
    char year[6], month[4], day[4], hours[4], minutes[4], seconds[4];
    std::snprintf(year, sizeof(year), "%04u", unsigned(value.year));
    std::snprintf(month, sizeof(month), "%02u", unsigned(value.month));
    std::snprintf(day, sizeof(day), "%02u", unsigned(value.day));
    std::snprintf(hours, sizeof(hours), "%02u", hour == 0 ? 12 : hour);
    std::snprintf(minutes, sizeof(minutes), "%02u", unsigned(value.minute));
    std::snprintf(seconds, sizeof(seconds), "%02u", unsigned(value.second));
    const auto period = value.hour < 12 ? TextId::date_time_time_am : TextId::date_time_time_pm;
    using i18n::FormatArgument;
    const FormatArgument date_args[] = {FormatArgument::text("year", year),
        FormatArgument::text("month", month), FormatArgument::text("day", day)};
    const FormatArgument time_args[] = {FormatArgument::text("hour", hours),
        FormatArgument::text("minute", minutes), FormatArgument::text("second", seconds),
        FormatArgument::text("period", generated::text(locale, period))};
    char formatted[48];
    if (i18n::format_to(generated::text(locale, TextId::date_time_date_format), date_args,
                       std::size(date_args), formatted, sizeof(formatted)).status == i18n::FormatStatus::ok)
      update(date_, formatted);
    if (i18n::format_to(generated::text(locale, TextId::date_time_time_format), time_args,
                       std::size(time_args), formatted, sizeof(formatted)).status == i18n::FormatStatus::ok)
      update(time_, formatted);
  } else {
    update(date_, generated::text(locale, TextId::date_time_date_unset).data());
    update(time_, generated::text(locale, TextId::date_time_time_unset).data());
  }
  const auto message = [&](lv_obj_t *label, TextId id) {
    const auto text = go_text::resolve(locale, id);
    if (std::strcmp(lv_label_get_text(label), text.text) != 0) set_fixed_label(label, text);
  };
  message(source_, source_text(state.source));
  message(rtc_, rtc_text(state.rtc_status));
  message(network_, network_text(state.network_state));
}

}  // namespace hmi::apps::go
