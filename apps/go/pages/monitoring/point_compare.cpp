#include "monitoring_page.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <new>

#include "hmi/goapi/go_api_time.hpp"
#include "hmi/goapi/history_comparison.hpp"
#include "hmi/i18n/format.hpp"
#include "hmi/ui/layout.hpp"
#include "i18n/catalog.hpp"

namespace hmi::apps::go {
namespace {
using generated::TextId;
using namespace ui;
using goapi::FetchState;
using goapi::HistoryMeasure;
constexpr std::uint32_t kSeconds[] = {3600, 21600, 86400, 604800};
constexpr TextId kPeriods[] = {TextId::monitor_detail_hour, TextId::monitor_detail_six_hours,
                               TextId::monitor_detail_day, TextId::monitor_detail_week};
constexpr std::uint32_t kRefreshMs = 300000, kRetryMs = 30000;

lv_color_t trace_color(const UiTheme &theme, std::size_t slot) {
  constexpr std::uint32_t light[] = {0x075B9C, 0xA94C13, 0x00725D};
  constexpr std::uint32_t dark[] = {0x76C5FF, 0xFFA872, 0x79DCBD};
  return lv_color_hex((theme.mode() == ThemeMode::kDark ? dark : light)[slot]);
}

void time_label(goapi::KstSeconds seconds, char *out, std::size_t size, bool date, bool time) {
  const auto t = goapi::civil_from_seconds(seconds);
  if (date && time)
    std::snprintf(out, size, "%02u-%02u %02u:%02u", unsigned(t.month), unsigned(t.day),
                  unsigned(t.hour), unsigned(t.minute));
  else if (date) std::snprintf(out, size, "%02u-%02u", unsigned(t.month), unsigned(t.day));
  else std::snprintf(out, size, "%02u:%02u", unsigned(t.hour), unsigned(t.minute));
}
}  // namespace

std::size_t MonitoringPage::selected_slot(const char *id) const noexcept {
  for (std::size_t i = 0; i < compare_count_; ++i)
    if (std::strcmp(compare_ids_[i].data(), id) == 0) return i;
  return compare_count_;
}

bool MonitoringPage::compare_compatible(const goapi::Point &point) const noexcept {
  if (!compare_count_) return true;
  const auto &catalog = *context_->data->catalog();
  const auto first = catalog.find_point(compare_ids_[0].data());
  return first < catalog.point_count && point.kind == catalog.points[first].kind &&
      std::strcmp(point.unit, catalog.points[first].unit) == 0;
}

void MonitoringPage::toggle_compare(const char *id) noexcept {
  const auto slot = selected_slot(id);
  if (slot < compare_count_) {
    for (std::size_t i = slot; i + 1 < compare_count_; ++i) compare_ids_[i] = compare_ids_[i + 1];
    --compare_count_;
  } else {
    const auto *catalog = context_->data ? context_->data->catalog() : nullptr;
    if (!catalog || compare_count_ == kCompareSlots) return;
    const auto point = catalog->find_point(id);
    if (point >= catalog->point_count || !compare_compatible(catalog->points[point])) return;
    std::snprintf(compare_ids_[compare_count_++].data(), goapi::kIdCapacity, "%s", id);
  }
  dirty_ = true;
}

void MonitoringPage::prune_compare() noexcept {
  const auto *catalog = context_->data ? context_->data->catalog() : nullptr;
  if (!catalog) return;
  std::size_t kept = 0;
  const goapi::Point *first = nullptr;
  for (std::size_t i = 0; i < compare_count_; ++i) {
    const auto index = catalog->find_point(compare_ids_[i].data());
    if (index >= catalog->point_count) continue;
    const auto &point = catalog->points[index];
    if (!first) first = &point;
    if (point.kind == first->kind && std::strcmp(point.unit, first->unit) == 0)
      compare_ids_[kept++] = compare_ids_[i];
  }
  compare_count_ = kept;
}

void MonitoringPage::add_compare_controls(lv_obj_t *parent) {
  auto &theme = context_->theme;
  const auto label = go_text::resolve(context_->locale, TextId::monitor_compare_select);
  const auto mode = create_action(parent, theme, label,
      selecting_compare_ ? ButtonVariant::kFilled : ButtonVariant::kOutlined, on_action, this);
  if (mode) lv_obj_set_user_data(mode.button, reinterpret_cast<void *>(kCompareSelect));
  if (!selecting_compare_) return;
  const auto caption = go_text::resolve(context_->locale, TextId::monitor_compare_open);
  const auto count = i18n::FormatArgument::number("count", static_cast<std::uint32_t>(compare_count_));
  char text[100]{};
  i18n::format_to(caption.text, &count, 1, text, sizeof(text));
  const auto open = create_action(parent, theme, {text, caption.font}, ButtonVariant::kFilled, on_action, this);
  if (open) {
    lv_obj_set_user_data(open.button, reinterpret_cast<void *>(kCompareOpen));
    if (compare_count_ < 2) lv_obj_add_state(open.button, LV_STATE_DISABLED);
  }
}

void MonitoringPage::open_compare() {
  prune_compare();
  if (compare_count_ < 2) return;
  comparison_.reset(new (std::nothrow) Comparison{});
  if (comparison_) request_compare();
}

void MonitoringPage::close_compare() noexcept {
  if (!comparison_) return;
  context_->data->cancel_history();
  comparison_.reset();
  dirty_ = true;
}

void MonitoringPage::request_compare(bool refresh) noexcept {
  auto &view = *comparison_;
  auto &data = *context_->data;
  const auto *catalog = data.catalog();
  if (!catalog) return;
  view.requested_at = lv_tick_get();
  view.cursor = goapi::kMaxBuckets;
  if (wifi_connected(context_->wifi)) {
    for (std::size_t i = 0; i < compare_count_; ++i) {
      const auto point = catalog->find_point(compare_ids_[i].data());
      if (point >= catalog->point_count) continue;
      const auto &info = data.history_info(i);
      const auto &status = data.history_status(i);
      const bool matching = info.point == point && info.range_seconds == kSeconds[compare_range_] &&
          info.min_width == 0;
      if (matching && (data.history_pending(i) ||
          (!refresh && status.has_data && data.elapsed_ms(status.completed_ms) < kRefreshMs))) continue;
      (void)data.request_history_slot(i, point, kSeconds[compare_range_]);
    }
  }
  dirty_ = true;
  sync_compare();
}

void MonitoringPage::sync_compare() noexcept {
  auto &view = *comparison_;
  auto &data = *context_->data;
  const auto previous = compare_count_;
  prune_compare();
  if (compare_count_ < 2) { close_compare(); return; }
  if (previous != compare_count_) { request_compare(); return; }
  const auto *catalog = data.catalog();
  if (!catalog) return;
  const bool online = wifi_connected(context_->wifi);
  bool changed = dirty_ || online != wifi_online_;
  const bool reconnected = online && !wifi_online_;
  wifi_online_ = online;
  if (reconnected) { request_compare(); return; }
  std::array<const goapi::HistoryAggregator *, kCompareSlots> histories{};
  std::size_t loading = 0, failed = 0;
  bool truncated = false;
  for (std::size_t i = 0; i < compare_count_; ++i) {
    const auto &status = data.history_status(i);
    const auto &info = data.history_info(i);
    const bool matches = info.point == catalog->find_point(compare_ids_[i].data()) &&
        info.range_seconds == kSeconds[compare_range_] && info.min_width == 0;
    if (matches && data.history_pending(i)) ++loading;
    else if (!matches || status.state == FetchState::failed) ++failed;
    if (matches && status.has_data) {
      histories[i] = data.history(i);
      truncated = truncated || info.truncated;
    }
    changed = changed || view.revisions[i] != status.revision;
    view.revisions[i] = status.revision;
  }
  changed = changed || view.loading != loading || view.failed != failed;
  view.loading = loading;
  view.failed = failed;
  view.truncated = truncated;
  if (online && !loading && lv_tick_elaps(view.requested_at) >= (failed ? kRetryMs : kRefreshMs)) {
    request_compare();
    return;
  }
  if (!changed) return;
  const auto axis = goapi::history_axis({histories.data(), compare_count_});
  view.origin = axis.origin;
  view.from = view.to = 0;
  for (const auto *history : histories) {
    if (!history || !history->planned()) continue;
    view.from = view.from ? std::min(view.from, history->from()) : history->from();
    view.to = std::max(view.to, history->to());
  }
  view.width = axis.width;
  view.size = axis.size;
  const auto first = catalog->find_point(compare_ids_[0].data());
  const bool cumulative = catalog->points[first].kind == goapi::PointKind::cumulative;
  const auto mode = cumulative ? (view.total ? HistoryMeasure::total : HistoryMeasure::usage)
                               : HistoryMeasure::average;
  double low = std::numeric_limits<double>::infinity(), high = -low;
  for (std::size_t s = 0; s < compare_count_; ++s) {
    view.stats[s] = histories[s] ? histories[s]->stats(cumulative) : goapi::HistoryStats{};
    for (std::size_t i = 0; i < view.size; ++i) {
      const auto value = histories[s] ? goapi::history_value(*histories[s], axis, i, mode) : std::nullopt;
      view.values[s][i] = value.value_or(std::numeric_limits<double>::quiet_NaN());
      if (value) { low = std::min(low, *value); high = std::max(high, *value); }
    }
  }
  if (std::isfinite(low)) {
    const bool usage = mode == HistoryMeasure::usage;
    const auto span = std::max(high - low, std::max(std::abs(high) * .02, .01));
    const auto base = std::pow(10., std::floor(std::log10(span / 4)));
    const auto scale = span / (4 * base);
    const auto step = base * (scale <= 1 ? 1 : scale <= 2 ? 2 : scale <= 5 ? 5 : 10);
    low = usage ? 0. : std::floor(low / step) * step;
    view.axis = make_plot_y_axis(low, std::max(low + 4 * step, std::ceil(high / step) * step),
                                 &hmi_go_settings_status_16_regular);
  } else view.size = 0;
  if (view.cursor >= view.size) view.cursor = goapi::kMaxBuckets;
  dirty_ = true;
}

void MonitoringPage::render_compare() {
  auto &view = *comparison_;
  const auto *available = context_->data->catalog();
  if (!available) {
    close_compare();
    return;
  }
  const auto &catalog = *available;
  const auto &point = catalog.points[catalog.find_point(compare_ids_[0].data())];
  const auto &site = catalog.sites[point.site];
  const bool cumulative = point.kind == goapi::PointKind::cumulative;
  const auto locale = context_->locale;
  auto &theme = context_->theme;
  const auto row = [&](lv_obj_t *parent, PanelRole role, lv_coord_t height, lv_coord_t pad) {
    return create_panel(parent, theme, role, {LV_PCT(100), height, pad, 8, LV_FLEX_FLOW_ROW,
        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  };
  const auto spacer = [&](lv_obj_t *parent) {
    return create_panel(parent, theme, PanelRole::plain, {0, 0, 0, 0, LV_FLEX_FLOW_ROW,
        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  };
  const auto fixed = [&](lv_obj_t *parent, TextId id, TextRole role = TextRole::kBody) {
    return create_label(parent, theme, go_text::resolve(locale, id), role);
  };
  const auto action = [&](lv_obj_t *parent, TextId id, std::uintptr_t code, bool selected = false) {
    const auto button = create_action(parent, theme, go_text::resolve(locale, id),
        selected ? ButtonVariant::kFilled : ButtonVariant::kOutlined, on_action, this);
    if (button) lv_obj_set_user_data(button.button, reinterpret_cast<void *>(code));
    return button;
  };
  auto *bar = row(root_, PanelRole::header, 64, 7);
  if (!bar) return;
  action(bar, TextId::monitor_detail_list, 1);
  fixed(bar, TextId::monitor_compare_title, TextRole::kTitle);
  bool same_site = true;
  for (std::size_t i = 1; i < compare_count_; ++i)
    same_site = same_site && catalog.points[catalog.find_point(compare_ids_[i].data())].site == point.site;
  auto *site_name = same_site ? create_label(bar, theme, {*site.name ? site.name : site.id, font_.get()},
                                            TextRole::kMuted) : nullptr;
  if (site_name) {
    lv_obj_set_style_max_width(site_name, 220, 0);
    lv_label_set_long_mode(site_name, LV_LABEL_LONG_DOT);
  }
  if (!spacer(bar)) return;
  if (wifi_online_) {
    const auto refresh = action(bar, view.loading ? TextId::monitor_refreshing : TextId::monitor_refresh, 2);
    if (refresh && view.loading) lv_obj_add_state(refresh.button, LV_STATE_DISABLED);
  }

  auto *controls = row(root_, PanelRole::plain, LV_SIZE_CONTENT, 0);
  if (!controls) return;
  for (std::size_t i = 0; i < std::size(kPeriods); ++i)
    action(controls, kPeriods[i], kCompareRange + i, i == compare_range_);
  if (cumulative) {
    action(controls, TextId::monitor_compare_usage, view.total ? kCompareMode : 0, !view.total);
    action(controls, TextId::monitor_compare_total, view.total ? 0 : kCompareMode, view.total);
  }
  if (!spacer(controls)) return;
  if (!wifi_online_) fixed(controls, TextId::monitor_status_offline, TextRole::kMuted);
  else if (view.loading) fixed(controls, TextId::monitor_detail_fetching, TextRole::kMuted);
  else if (view.failed) fixed(controls, view.size ? TextId::monitor_compare_partial : TextId::monitor_status_error,
                             TextRole::kMuted);
  else if (view.truncated) fixed(controls, TextId::monitor_detail_truncated, TextRole::kMuted);

  auto *card = create_panel(root_, theme, PanelRole::card, {LV_PCT(100), 0, 11, 5,
      LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  if (!card) return;
  auto *caption = row(card, PanelRole::plain, LV_SIZE_CONTENT, 0);
  if (!caption) return;
  fixed(caption, cumulative ? (view.total ? TextId::monitor_compare_total : TextId::monitor_compare_usage)
                           : TextId::monitor_detail_average);
  (void)create_label(caption, theme, {point.unit, font_.get()}, TextRole::kMuted);
  if (view.size && spacer(caption)) {
    char start[20], end[20], range[60];
    time_label(view.from, start, sizeof(start), true, true);
    time_label(view.to, end, sizeof(end), true, true);
    std::snprintf(range, sizeof(range), "%s ~ %s KST", start, end);
    (void)create_label(caption, theme, {range, &hmi_go_settings_status_16_regular}, TextRole::kMuted);
  }
  view.plot = create_panel(card, theme, PanelRole::plain, {LV_PCT(100), 0, 0, 0,
      LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, 1});
  view.tooltip = nullptr;
  if (!view.plot) return;
  if (view.size) {
    lv_obj_add_flag(view.plot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(view.plot, on_compare_plot, LV_EVENT_DRAW_MAIN_END, this);
    lv_obj_add_event_cb(view.plot, on_compare_plot, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(view.plot, on_compare_plot, LV_EVENT_PRESSING, this);
    view.tooltip = create_label(view.plot, theme, {"", font_.get()}, TextRole::kMuted);
    if (view.tooltip) {
      lv_obj_add_flag(view.tooltip, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_HIDDEN);
      lv_obj_set_style_bg_color(view.tooltip, lv_color_hex(theme.palette().elevated), 0);
      lv_obj_set_style_bg_opa(view.tooltip, LV_OPA_COVER, 0);
      lv_obj_set_style_pad_all(view.tooltip, 8, 0);
      lv_obj_set_style_radius(view.tooltip, 8, 0);
      update_compare_tooltip();
    }
  } else {
    fixed(view.plot, view.loading ? TextId::monitor_detail_fetching :
        view.failed ? TextId::monitor_status_error : TextId::monitor_detail_empty, TextRole::kMuted);
  }
  auto *legend = row(card, PanelRole::plain, LV_SIZE_CONTENT, 0);
  if (!legend) return;
  for (std::size_t i = 0; i < compare_count_; ++i) {
    const auto &item = catalog.points[catalog.find_point(compare_ids_[i].data())];
    auto *entry = create_panel(legend, theme, PanelRole::plain, {0, 65, 6, 3, LV_FLEX_FLOW_COLUMN,
        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
    if (!entry) return;
    lv_obj_set_style_border_side(entry, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(entry, 1, 0);
    lv_obj_set_style_border_color(entry, lv_color_hex(theme.palette().border), 0);
    auto *heading = row(entry, PanelRole::plain, 27, 0);
    if (!heading) return;
    auto *mark = create_panel(heading, theme, PanelRole::plain, {25, 4, 0, 3, LV_FLEX_FLOW_ROW,
        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
    if (mark) {
      for (std::size_t dash = 0; dash <= i; ++dash) {
        const auto width = static_cast<lv_coord_t>(i == 0 ? 24 : i == 1 ? 10 : 5);
        auto *segment = create_panel(mark, theme, PanelRole::plain, {width, 3});
        if (!segment) break;
        lv_obj_set_style_bg_color(segment, trace_color(theme, i), 0);
        lv_obj_set_style_bg_opa(segment, LV_OPA_COVER, 0);
      }
    }
    auto *name = create_label(heading, theme, {*item.name ? item.name : item.id, font_.get()}, TextRole::kBody);
    if (name) {
      lv_obj_set_style_text_color(name, trace_color(theme, i), 0);
      lv_obj_set_width(name, 0);
      lv_obj_set_flex_grow(name, 1);
      lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    }
    char number[45] = "--", text[110];
    if (view.stats[i].count) format_number(cumulative ? view.stats[i].usage : view.stats[i].average,
                                          number, sizeof(number));
    const auto key = cumulative ? TextId::monitor_detail_usage : TextId::monitor_compare_average;
    std::snprintf(text, sizeof(text), "%s  %s %s", generated::text(locale, key).data(), number, item.unit);
    (void)create_label(entry, theme, {text, go_text::resolve(locale, key).font}, TextRole::kMuted);
  }
}

void MonitoringPage::on_compare_plot(lv_event_t *event) {
  auto &self = *static_cast<MonitoringPage *>(lv_event_get_user_data(event));
  auto &view = *self.comparison_;
  const auto area = plot_area(view.plot, view.axis);
  if (area.x2 <= area.x1 || !view.size) return;
  const auto &catalog = *self.context_->data->catalog();
  const bool bars = !view.total && catalog.points[catalog.find_point(self.compare_ids_[0].data())]
      .kind == goapi::PointKind::cumulative;
  if (lv_event_get_code(event) == LV_EVENT_DRAW_MAIN_END) {
    const auto &theme = self.context_->theme;
    const auto &palette = theme.palette();
    char names[9][18]{};
    std::array<const char *, 9> ticks{};
    const std::size_t count = lv_obj_get_width(view.plot) >= 1110 ? 9 : 7;
    for (std::size_t i = 0; i < count; ++i) {
      time_label(view.origin + static_cast<goapi::KstSeconds>(view.size - 1) * view.width * i / (count - 1),
                 names[i], sizeof(names[i]), self.compare_range_ == 3, self.compare_range_ != 3);
      ticks[i] = names[i];
    }
    auto *draw = lv_event_get_draw_ctx(event);
    const auto grid = lv_color_mix(lv_color_hex(palette.border), lv_color_hex(palette.elevated), LV_OPA_60);
    const auto ink = lv_color_hex(palette.muted);
    draw_time_series(draw, area, {}, view.axis, {grid, ink, ink, grid}, &hmi_go_settings_status_16_regular,
                     {ticks.data(), count}, goapi::kMaxBuckets, true);
    std::array<PlotTrace, kCompareSlots> traces{};
    for (std::size_t i = 0; i < self.compare_count_; ++i)
      traces[i] = {{view.values[i].data(), view.size}, trace_color(theme, i), static_cast<lv_coord_t>(i ? 8 / i : 0)};
    draw_plot_traces(draw, area, view.axis, {traces.data(), self.compare_count_}, bars, view.cursor, ink);
  } else if (auto *input = lv_indev_get_act()) {
    lv_point_t position{};
    lv_indev_get_point(input, &position);
    if (position.x < area.x1 || position.x > area.x2 || position.y < area.y1 || position.y > area.y2) return;
    const auto fraction = static_cast<double>(position.x - area.x1) / (area.x2 - area.x1);
    const auto slot = bars ? std::min(view.size - 1, static_cast<std::size_t>(fraction * view.size))
                           : static_cast<std::size_t>(std::lround(fraction * (view.size - 1)));
    if (view.cursor == slot) return;
    view.cursor = slot;
    self.update_compare_tooltip();
    lv_obj_invalidate(view.plot);
  }
}

void MonitoringPage::update_compare_tooltip() noexcept {
  auto &view = *comparison_;
  if (!view.tooltip || view.cursor >= view.size) return;
  const auto &catalog = *context_->data->catalog();
  char text[420]{};
  time_label(view.origin + static_cast<goapi::KstSeconds>(view.cursor) * view.width,
             text, sizeof(text), true, true);
  for (std::size_t i = 0; i < compare_count_; ++i) {
    const auto &item = catalog.points[catalog.find_point(compare_ids_[i].data())];
    const auto value = view.values[i][view.cursor];
    char amount[40] = "--";
    if (std::isfinite(value)) format_number(value, amount, sizeof(amount));
    const auto used = std::strlen(text);
    std::snprintf(text + used, sizeof(text) - used, "\n%s  %s %s", *item.name ? item.name : item.id,
                  amount, item.unit);
  }
  lv_label_set_text(view.tooltip, text);
  lv_obj_set_style_max_width(view.tooltip, 380, 0);
  lv_label_set_long_mode(view.tooltip, LV_LABEL_LONG_WRAP);
  lv_obj_align(view.tooltip, LV_ALIGN_TOP_RIGHT, -20, 12);
  lv_obj_clear_flag(view.tooltip, LV_OBJ_FLAG_HIDDEN);
}
}  // namespace hmi::apps::go
