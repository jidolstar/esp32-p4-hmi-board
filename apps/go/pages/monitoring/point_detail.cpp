#include "monitoring_page.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

#include "hmi/goapi/go_api_time.hpp"
#include "hmi/i18n/format.hpp"
#include "hmi/ui/layout.hpp"
#include "monitor/point_category.hpp"
#include "monitor_status.hpp"

namespace hmi::apps::go {
namespace {

using namespace hmi::ui;
using generated::TextId;
using goapi::FetchState;
using goapi::KstSeconds;
constexpr std::uint32_t kDay = 86400;
constexpr std::uint32_t kHour = 3600;
constexpr std::uint32_t kPeriods[] = {kHour, 6 * kHour, kDay, 7 * kDay};
constexpr TextId kPeriodsText[] = {TextId::monitor_detail_hour, TextId::monitor_detail_six_hours,
                                   TextId::monitor_detail_day, TextId::monitor_detail_week};
constexpr TextId kUsagePeriods[] = {TextId::monitor_detail_day, TextId::monitor_detail_week,
                                    TextId::monitor_detail_month};
constexpr std::uint16_t kUsageDays[] = {0, 7, 30};
constexpr std::uintptr_t kBackAction = 1;

bool cumulative(const goapi::Point &point) noexcept {
  return point.kind == goapi::PointKind::cumulative;
}

void stamp(KstSeconds seconds, char *text, std::size_t size,
           bool date, bool minutes = false) noexcept {
  const auto t = goapi::civil_from_seconds(seconds);
  if (date && minutes)
    std::snprintf(text, size, "%02u-%02u %02u:%02u", unsigned(t.month), unsigned(t.day),
                  unsigned(t.hour), unsigned(t.minute));
  else if (date)
    std::snprintf(text, size, "%02u-%02u", unsigned(t.month), unsigned(t.day));
  else if (minutes)
    std::snprintf(text, size, "%02u:%02u", unsigned(t.hour), unsigned(t.minute));
  else
    std::snprintf(text, size, "%02u:%02u:%02u", unsigned(t.hour), unsigned(t.minute), unsigned(t.second));
}

void plot_scale(std::span<const PlotSample> samples, bool usage, double &low, double &high) noexcept {
  const auto valid = std::find_if(samples.begin(), samples.end(), [](const auto &sample) { return sample.valid; });
  if (valid == samples.end()) { low = 0; high = 1; return; }
  low = valid->low;
  high = valid->high;
  for (const auto &sample : samples) {
    if (!sample.valid) continue;
    low = std::min(low, sample.low);
    high = std::max(high, sample.high);
  }
  const double span = std::max(high - low, std::max(std::abs(high) * 0.001, 0.001));
  const double target = span / 3;
  const double base = std::pow(10., std::floor(std::log10(target)));
  const double scaled = target / base;
  const double step = base * (scaled <= 1 ? 1 : scaled <= 2 ? 2 : scaled <= 5 ? 5 : 10);
  low = usage ? 0 : std::floor((low - span * 0.08) / step) * step;
  high = std::max(low + 4 * step, std::ceil((high + span * 0.08) / step) * step);
}

}  // namespace

void MonitoringPage::open_detail(const char *id) {
  auto *data = context_->data;
  const auto *catalog = data ? data->catalog() : nullptr;
  if (!catalog) return;
  const auto point = catalog->find_point(id);
  if (point >= catalog->point_count || catalog->points[point].kind == goapi::PointKind::unknown) return;
  detail_.reset(new (std::nothrow) Detail{});
  if (!detail_) return;
  detail_->point = catalog->points[point];
  const auto &site = catalog->sites[detail_->point.site];
  std::snprintf(detail_->site.data(), detail_->site.size(), "%s", *site.name ? site.name : site.id);
  detail_->range = cumulative(detail_->point) ? 1 : 2;
  detail_->reading = (*data->readings())[point];
  detail_->values = (*data->values())[point];
  detail_->updated = data->latest_completed_at();
  request_detail(false);
}

void MonitoringPage::close_detail() noexcept {
  if (!detail_) return;
  context_->data->cancel_history();
  context_->data->cancel_daily();
  if (detail_->extrema_pending) context_->data->cancel_values();
  detail_.reset();
  values_requested_ = false;
  refresh_feedback_ = RefreshFeedback::idle;
}

void MonitoringPage::request_detail(bool refresh) noexcept {
  auto &detail = *detail_;
  auto &data = *context_->data;
  const auto *catalog = data.catalog();
  const auto point = catalog->find_point(detail.point.id);
  data.cancel_history();
  data.cancel_daily();
  data.cancel_values();
  detail.active = false;
  detail.failed = true;
  detail.extrema_pending = false;
  detail.refreshing = refresh || (detail.refreshing && refresh_feedback_ != RefreshFeedback::idle);
  dirty_ = true;
  if (point >= catalog->point_count || !wifi_connected(context_->wifi)) return;
  if (detail.refreshing) {
    data.request_latest();
    if (cumulative(detail.point)) {
      const auto index = static_cast<std::uint16_t>(point);
      data.request_values(&index, 1);
    }
  }
  if (cumulative(detail.point)) {
    const auto days = kUsageDays[detail.range];
    detail.active = days ? data.request_daily(point, days) : data.request_history(point, kDay, kHour);
  } else {
    detail.active = data.request_history(point, kPeriods[detail.range], 0U, goapi::HistorySource::prefer_series);
  }
  detail.failed = !detail.active;
}

void MonitoringPage::sync_detail() noexcept {
  auto &detail = *detail_;
  auto &data = *context_->data;
  const bool online = wifi_connected(context_->wifi);
  if (online != wifi_online_) { wifi_online_ = online; dirty_ = true; }
  const auto status = connection_status(&data);
  const auto index = data.catalog()->find_point(detail.point.id);
  if (!data.configured() || status == TextId::monitor_status_auth || status == TextId::monitor_status_forbidden ||
      (data.catalog_status().has_data && index >= data.catalog()->point_count)) {
    close_detail();
    dirty_ = true;
    return;
  }
  if (!detail.active) {
    const auto value_state = data.values_status().state;
    if (detail.extrema_pending && value_state != FetchState::loading && value_state != FetchState::waiting_network) {
      detail.extrema_pending = false;
      if (value_state == FetchState::ready && index < data.catalog()->point_count) {
        detail.values = (*data.values())[index];
        dirty_ = true;
      }
    }
    if (refresh_feedback_ == RefreshFeedback::pending) {
      refresh_feedback_ = RefreshFeedback::idle;
      dirty_ = true;
    }
    return;
  }
  const bool usage = cumulative(detail.point);
  const bool daily = usage && detail.range != 0;
  if (daily ? data.daily_pending() : data.history_pending()) return;
  const auto &result = daily ? data.daily_status() : data.history_status();
  const bool refresh_extrema = detail.refreshing && detail.point.kind == goapi::PointKind::instant;
  detail.active = false;
  detail.failed = result.state != FetchState::ready ||
      (detail.refreshing && data.latest_status().state != FetchState::ready);
  detail.refreshing = false;
  if (refresh_feedback_ == RefreshFeedback::pending) refresh_feedback_ = RefreshFeedback::idle;
  dirty_ = true;
  if (detail.failed || index >= data.catalog()->point_count) return;

  // 새 결과가 모두 도착했을 때만 이전 수치·통계·곡선을 한 번에 교체한다.
  detail.reading = (*data.readings())[index];
  if (data.values_status().state != FetchState::failed)
    detail.values = (*data.values())[index];
  detail.updated = data.latest_completed_at();
  detail.displayed_range = detail.range;
  detail.cursor = goapi::kMaxBuckets;
  detail.truncated = daily ? data.daily()->truncated : data.history_info().truncated;
  detail.partial_days.reset();
  detail.stats = {};
  if (daily) {
    KstSeconds now = detail.updated;
    (void)data.server_now(now);
    const auto today = now - now % kDay;
    const auto days = kUsageDays[detail.range];
    detail.origin = today - static_cast<KstSeconds>(days) * kDay;
    detail.width = kDay;
    detail.count = days;
    detail.size = days + 1;
    std::fill_n(detail.samples.begin(), detail.size, PlotSample{});
    for (std::size_t i = 0; i < data.daily()->count; ++i) {
      const auto &day = data.daily()->days[i];
      if (!day.valid || day.date < detail.origin || day.date >= today) continue;
      const auto slot = static_cast<std::size_t>((day.date - detail.origin) / kDay);
      detail.samples[slot] = {day.value, day.value, day.value, true};
      detail.partial_days.set(slot, day.quality == goapi::ValueQuality::partial);
      auto &stats = detail.stats;
      stats.min = stats.count ? std::min(stats.min, day.value) : day.value;
      stats.max = stats.count ? std::max(stats.max, day.value) : day.value;
      stats.usage += day.value;
      ++stats.count;
    }
    auto &stats = detail.stats;
    if (stats.count) stats.average = stats.usage / stats.count;
    if (detail.values.has_usage && detail.values.today.valid) {
      const auto value = detail.values.today.value;
      detail.samples[days] = {value, value, value, true};
      detail.partial_days.set(days, detail.values.today.quality == goapi::ValueQuality::partial);
      stats.usage += value;
    }
  } else {
    const auto &history = *data.history();
    detail.origin = history.origin();
    detail.width = history.width();
    detail.size = history.bucket_count();
    detail.count = history.added();
    detail.stats = history.stats(usage);
    for (std::size_t i = 0; i < detail.size; ++i) {
      const auto &bucket = history.bucket(i);
      if (usage) {
        double amount = 0;
        const bool valid = history.usage(i, amount);
        detail.samples[i] = {amount, amount, amount, valid};
      } else {
        detail.samples[i] = {bucket.count ? bucket.sum / bucket.count : 0, bucket.min, bucket.max, bucket.count != 0};
      }
    }
  }
  double low = 0;
  double high = 1;
  plot_scale({detail.samples.data(), detail.size}, usage, low, high);
  detail.y_axis = make_plot_y_axis(low, high, &hmi_go_settings_status_16_regular);
  if (refresh_extrema) {
    const auto point = static_cast<std::uint16_t>(index);
    detail.extrema_pending = data.request_values(&point, 1);
  }
}

void MonitoringPage::render_detail() {
  auto &detail = *detail_;
  auto &theme = context_->theme;
  const auto locale = context_->locale;
  const bool usage = cumulative(detail.point);
  const bool cached = detail.size && detail.displayed_range == detail.range;
  const bool wide = lv_disp_get_hor_res(lv_obj_get_disp(root_)) >= 1200;
  const auto fixed = [&](lv_obj_t *parent, TextId id, TextRole role = TextRole::kBody) {
    return create_label(parent, theme, go_text::resolve(locale, id), role);
  };
  const auto label = [&](lv_obj_t *parent, const char *value, const lv_font_t *font, TextRole role) {
    return create_label(parent, theme, {value, font}, role);
  };
  const auto row = [&](lv_obj_t *parent, PanelRole role, lv_coord_t height, lv_coord_t pad,
                       lv_flex_align_t align = LV_FLEX_ALIGN_START) {
    return create_panel(parent, theme, role,
        {LV_PCT(100), height, pad, 10, LV_FLEX_FLOW_ROW, align, LV_FLEX_ALIGN_CENTER});
  };
  const auto spacer = [&](lv_obj_t *parent) {
    return create_panel(parent, theme, PanelRole::plain,
        {0, 0, 0, 0, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  };
  auto *bar = row(root_, PanelRole::header, 64, 7);
  if (!bar) return;
  const auto back = create_action(bar, theme, go_text::resolve(locale, TextId::monitor_detail_list),
      ButtonVariant::kOutlined, on_action, this);
  if (back) lv_obj_set_user_data(back.button, reinterpret_cast<void *>(kBackAction));
  auto *site = label(bar, detail.site.data(), font_.get(), TextRole::kTitle);
  if (site) {
    lv_obj_set_style_max_width(site, wide ? 230 : 180, 0);
    lv_label_set_long_mode(site, LV_LABEL_LONG_DOT);
  }
  const bool online = wifi_connected(context_->wifi);
  wifi_online_ = online;
  const bool loading = detail.active || refresh_feedback_ == RefreshFeedback::minimum;
  const auto status = !online ? TextId::monitor_status_offline : loading ? TextId::monitor_data_loading :
      detail.failed ? (cached ? TextId::monitor_stale : TextId::monitor_status_error) : TextId::monitor_status_ready;
  if (auto *badge = fixed(bar, status)) {
    style_status_badge(badge, theme, status == TextId::monitor_status_ready ? StatusTone::success :
        detail.failed ? StatusTone::attention : StatusTone::neutral);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(badge, 6, 0);
    lv_obj_set_style_pad_all(badge, 5, 0);
  }
  if (detail.updated) {
    char time[16], updated[72]{};
    stamp(detail.updated, time, sizeof(time), false);
    const auto arg = i18n::FormatArgument::text("time", time);
    i18n::format_to(generated::text(locale, TextId::monitor_detail_updated), &arg, 1, updated, sizeof(updated));
    label(bar, updated, &hmi_go_settings_status_16_regular, TextRole::kMuted);
  }
  if (!spacer(bar)) return;
  if (online) create_refresh_button(bar);

  auto *summary = row(root_, PanelRole::card, wide ? 100 : 82, 12);
  if (!summary) return;
  auto *head = create_panel(summary, theme, PanelRole::plain,
      {0, LV_SIZE_CONTENT, 0, 4, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, 1});
  auto *reading = create_panel(summary, theme, PanelRole::plain,
      {static_cast<lv_coord_t>(wide ? 410 : 325), LV_SIZE_CONTENT, 0, 4,
       LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END});
  if (!head || !reading) return;
  char category[48]{};
  label(head, monitor::category_label(locale, detail.point.unit, detail.point.kind, category, sizeof(category)),
        &hmi_go_control_18_bold, TextRole::kMuted);
  auto *name = label(head, *detail.point.name ? detail.point.name : detail.point.id, font_.get(), TextRole::kTitle);
  if (name) { lv_obj_set_width(name, LV_PCT(100)); lv_label_set_long_mode(name, LV_LABEL_LONG_DOT); }
  auto *value_line = create_panel(reading, theme, PanelRole::plain,
      {LV_PCT(100), LV_SIZE_CONTENT, 0, 6, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER});
  if (!value_line) return;
  char amount[40]{};
  const bool valid = usage ? detail.values.today.valid : detail.reading.valid;
  if (valid) format_number(usage ? detail.values.today.value : detail.reading.value, amount, sizeof(amount));
  else std::snprintf(amount, sizeof(amount), "%s", generated::text(locale, TextId::monitor_value_unavailable).data());
  if (usage) fixed(value_line, TextId::monitor_today, TextRole::kMuted);
  label(value_line, amount, wide ? &hmi_go_title_42_bold : &hmi_go_reading_30_bold, TextRole::kDisplay);
  label(value_line, detail.point.unit, font_.get(), TextRole::kMuted);
  char time[16] = "--:--:--", meta[112]{};
  if (detail.reading.received_at) stamp(detail.reading.received_at, time, sizeof(time), false);
  if (!usage && detail.values.extrema_valid) {
    char lo[24], hi[40], high[24];
    format_number(detail.values.min, lo, sizeof(lo));
    format_number(detail.values.max, high, sizeof(high));
    std::snprintf(hi, sizeof(hi), "%s %s", high, detail.point.unit);
    const i18n::FormatArgument args[] = {i18n::FormatArgument::text("min", lo),
        i18n::FormatArgument::text("max", hi), i18n::FormatArgument::text("time", time)};
    i18n::format_to(generated::text(locale, TextId::monitor_detail_bounds), args, 3, meta, sizeof(meta));
  } else if (usage && detail.values.yesterday.valid) {
    char number[24], previous[40];
    format_number(detail.values.yesterday.value, number, sizeof(number));
    std::snprintf(previous, sizeof(previous), "%s %s", number, detail.point.unit);
    const auto arg = i18n::FormatArgument::text("value", previous);
    i18n::format_to(generated::text(locale, TextId::monitor_detail_previous), &arg, 1, meta, sizeof(meta));
  } else {
    const auto arg = i18n::FormatArgument::text("time", time);
    i18n::format_to(generated::text(locale, TextId::monitor_detail_received), &arg, 1, meta, sizeof(meta));
  }
  label(reading, meta, &hmi_go_settings_status_16_regular, TextRole::kMuted);

  auto *periods = row(root_, PanelRole::plain, LV_SIZE_CONTENT, 0);
  if (!periods) return;
  auto *segments = create_segmented_group(periods, theme);
  if (!segments) return;
  const std::span<const TextId> ranges = usage ? std::span<const TextId>(kUsagePeriods) : std::span<const TextId>(kPeriodsText);
  for (std::size_t i = 0; i < ranges.size(); ++i) {
    const auto button = create_segment(segments, theme, go_text::resolve(locale, ranges[i]),
                                       detail.range == i, on_action, this);
    if (button) lv_obj_set_user_data(button.button, reinterpret_cast<void *>(kDetailRange + i));
  }
  if (!spacer(periods)) return;
  if (cached) {
    char buffer[96]{};
    const bool seconds = detail.width % 60 != 0;
    const i18n::FormatArgument args[] = {
        i18n::FormatArgument::number(seconds ? "seconds" : "minutes", seconds ? detail.width : detail.width / 60),
                                        i18n::FormatArgument::number("count", detail.count)};
    const bool daily = usage && detail.range != 0;
    const auto meta_text = daily ? TextId::monitor_detail_daily_meta :
        seconds ? TextId::monitor_detail_meta_seconds : TextId::monitor_detail_meta;
    i18n::format_to(generated::text(locale, meta_text),
        daily ? &args[1] : args, daily ? 1 : 2, buffer, sizeof(buffer));
    label(periods, buffer, &hmi_go_settings_status_16_regular, TextRole::kMuted);
  }

  detail.plot = create_panel(root_, theme, PanelRole::card,
      {LV_PCT(100), 0, 0, 0, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, 1});
  detail.tooltip = nullptr;
  if (!detail.plot) return;
  const std::span<const PlotSample> samples(detail.samples.data(), detail.size);
  const bool has_plot = cached && std::any_of(samples.begin(), samples.end(), [](const auto &p) { return p.valid; });
  if (has_plot) {
    lv_obj_add_flag(detail.plot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(detail.plot, on_detail_plot, LV_EVENT_DRAW_MAIN_END, this);
    lv_obj_add_event_cb(detail.plot, on_detail_plot, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(detail.plot, on_detail_plot, LV_EVENT_PRESSING, this);
    char legend[105]{};
    const auto legend_text = detail.truncated ? generated::text(locale, TextId::monitor_detail_truncated) :
        usage ? generated::text(locale, TextId::monitor_detail_usage) :
        generated::text(locale, TextId::monitor_detail_average);
    if (usage || detail.truncated)
      std::snprintf(legend, sizeof(legend), "%s", legend_text.data());
    else
      std::snprintf(legend, sizeof(legend), "%s  ·  %s", legend_text.data(),
                    generated::text(locale, TextId::monitor_detail_band).data());
    if (auto *key = label(detail.plot, legend, &hmi_go_settings_status_16_regular, TextRole::kMuted)) {
      lv_obj_add_flag(key, LV_OBJ_FLAG_IGNORE_LAYOUT);
      lv_obj_align(key, LV_ALIGN_TOP_RIGHT, -24, 8);
    }
    if (auto *unit = label(detail.plot, detail.point.unit, font_.get(), TextRole::kMuted)) {
      lv_obj_add_flag(unit, LV_OBJ_FLAG_IGNORE_LAYOUT);
      lv_obj_align(unit, LV_ALIGN_TOP_LEFT, detail.y_axis.left_margin, 7);
    }
    detail.tooltip = label(detail.plot, "", &hmi_go_settings_status_16_regular, TextRole::kBody);
    if (detail.tooltip) {
      lv_obj_add_flag(detail.tooltip, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_HIDDEN);
      lv_obj_set_style_bg_color(detail.tooltip, lv_color_hex(theme.palette().elevated), 0);
      lv_obj_set_style_bg_opa(detail.tooltip, LV_OPA_COVER, 0);
      lv_obj_set_style_border_width(detail.tooltip, 1, 0);
      lv_obj_set_style_border_color(detail.tooltip, theme.accent_color(), 0);
      lv_obj_set_style_radius(detail.tooltip, 8, 0);
      lv_obj_set_style_pad_all(detail.tooltip, 9, 0);
      lv_obj_set_style_text_line_space(detail.tooltip, 5, 0);
      lv_obj_update_layout(root_);
      update_detail_tooltip();
    }
  } else {
    fixed(detail.plot, loading ? TextId::monitor_detail_fetching :
        detail.failed ? TextId::monitor_status_error : TextId::monitor_detail_empty, TextRole::kMuted);
    if (cached && detail.truncated)
      fixed(detail.plot, TextId::monitor_detail_truncated, TextRole::kMuted);
  }

  auto *stats = row(root_, PanelRole::card, 49, 9);
  if (!stats) return;
  const TextId labels[] = {usage ? TextId::monitor_detail_usage : TextId::monitor_detail_min,
      usage ? TextId::monitor_detail_average : TextId::monitor_detail_max,
      usage ? TextId::monitor_detail_max : TextId::monitor_detail_average};
  const double numbers[] = {usage ? detail.stats.usage : detail.stats.min,
      usage ? detail.stats.average : detail.stats.max,
      usage ? detail.stats.max : detail.stats.average};
  for (std::size_t i = 0; i != std::size(labels); ++i) {
    auto *group = create_panel(stats, theme, PanelRole::plain,
        {0, LV_PCT(100), 4, 6, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, 1});
    if (!group) return;
    fixed(group, labels[i], TextRole::kMuted);
    char number[32] = "--";
    if (has_plot && (detail.stats.count || (usage && i == 0)))
      format_number(numbers[i], number, sizeof(number));
    char out[48];
    std::snprintf(out, sizeof(out), "%s %s", number, detail.point.unit);
    label(group, out, font_.get(), TextRole::kBody);
  }
}

void MonitoringPage::on_detail_plot(lv_event_t *event) {
  auto &self = *static_cast<MonitoringPage *>(lv_event_get_user_data(event));
  if (!self.detail_ || self.detail_->plot != lv_event_get_current_target(event)) return;
  auto &detail = *self.detail_;
  const auto plot = plot_area(detail.plot, detail.y_axis);
  const std::span<const PlotSample> samples(detail.samples.data(), detail.size);
  if (lv_event_get_code(event) == LV_EVENT_DRAW_MAIN_END) {
    const auto &palette = self.context_->theme.palette();
    const auto area = lv_color_hex(palette.elevated);
    const auto series = lv_color_hex(palette.primary);
    char stamps[5][18]{};
    const char *ticks[] = {stamps[0], stamps[1], stamps[2], stamps[3], stamps[4]};
    const bool daily = cumulative(detail.point) && detail.range != 0;
    for (std::size_t i = 0; i < std::size(stamps); ++i) {
      const auto offset = static_cast<KstSeconds>(detail.size - 1) * detail.width * i / 4;
      stamp(detail.origin + offset, stamps[i], sizeof(stamps[i]), true, !daily);
    }
    draw_time_series(lv_event_get_draw_ctx(event), plot, samples, detail.y_axis,
        {lv_color_mix(lv_color_hex(palette.border), area, LV_OPA_50), lv_color_hex(palette.muted),
         series, lv_color_mix(series, area, LV_OPA_20)}, &hmi_go_settings_status_16_regular, ticks, detail.cursor);
  } else if (auto *input = lv_indev_get_act()) {
    lv_point_t position{};
    lv_indev_get_point(input, &position);
    if (position.x < plot.x1 || position.x > plot.x2 || position.y < plot.y1 || position.y > plot.y2) return;
    const auto selected = select_plot_sample(plot, position.x, samples);
    if (selected != detail.cursor) {
      detail.cursor = selected;
      self.update_detail_tooltip();
      lv_obj_invalidate(detail.plot);
    }
  }
}

void MonitoringPage::update_detail_tooltip() noexcept {
  auto &detail = *detail_;
  if (!detail.tooltip || detail.cursor >= detail.size) return;
  const auto &sample = detail.samples[detail.cursor];
  if (!sample.valid) return;
  const auto locale = context_->locale;
  char number[26], low[26], high[26], from[18], to[12];
  format_number(sample.value, number, sizeof(number));
  format_number(sample.low, low, sizeof(low));
  format_number(sample.high, high, sizeof(high));
  const auto begin = detail.origin + static_cast<KstSeconds>(detail.cursor) * detail.width;
  const bool usage = cumulative(detail.point);
  const bool daily = usage && detail.range != 0;
  stamp(begin, from, sizeof(from), true, !daily);
  stamp(begin + detail.width, to, sizeof(to), false, true);
  char text[200];
  if (daily) {
    const bool partial = detail.partial_days.test(detail.cursor);
    const bool today = detail.cursor + 1 == detail.size;
    std::snprintf(text, sizeof(text), "%s %s\n%s%s%s%s%s", number, detail.point.unit, from,
        today ? " " : "",
        today ? generated::text(locale, TextId::monitor_detail_today).data() : "",
        partial ? "\n" : "",
        partial ? generated::text(locale, TextId::monitor_detail_partial_day).data() : "");
  } else if (usage)
    std::snprintf(text, sizeof(text), "%s %s\n%s–%s", number, detail.point.unit, from, to);
  else
    std::snprintf(text, sizeof(text), "%s %s\n%s %s · %s %s\n%s–%s", number, detail.point.unit,
        generated::text(locale, TextId::monitor_detail_min).data(), low,
        generated::text(locale, TextId::monitor_detail_max).data(), high, from, to);
  lv_label_set_text(detail.tooltip, text);
  lv_obj_clear_flag(detail.tooltip, LV_OBJ_FLAG_HIDDEN);
  lv_obj_update_layout(detail.plot);
  const auto plot = plot_area(detail.plot, detail.y_axis);
  const auto x = plot_x(plot, detail.cursor, detail.size);
  const int width = lv_obj_get_width(detail.tooltip);
  const int left = std::clamp<int>(x - width - 9, plot.x1, std::max<int>(plot.x1, plot.x2 - width));
  lv_area_t bounds{};
  lv_obj_get_coords(detail.plot, &bounds);
  lv_obj_align(detail.tooltip, LV_ALIGN_TOP_LEFT, static_cast<lv_coord_t>(left - bounds.x1), 46);
}

}  // namespace hmi::apps::go
