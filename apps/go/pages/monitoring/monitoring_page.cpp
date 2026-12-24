#include "monitoring_page.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "generated/fonts/embedded_user_fonts.h"
#include "generated/user_font_manifest.hpp"
#include "hmi/goapi/go_api_time.hpp"
#include "hmi/i18n/format.hpp"
#include "hmi/ui/layout.hpp"
#include "monitor_status.hpp"
#include "pages/device_settings_page.hpp"

namespace hmi::apps::go {
namespace {

using generated::TextId;
using namespace hmi::ui;
constexpr std::size_t kColumns = 3;
constexpr std::size_t kPointRows = 3;
constexpr std::size_t kPageSize = kColumns * kPointRows;
constexpr std::size_t kSitePageSize = 6;
constexpr std::uint32_t kRefreshFeedbackMs = 220;
constexpr lv_coord_t kRefreshButtonWidth = 100;
constexpr std::uintptr_t kBack = 1, kRefresh = 2, kPrevious = 3, kNext = 4;
constexpr std::uintptr_t kSite = 16, kFilter = kSite + goapi::kMaxSites;
constexpr std::uintptr_t kPoint = 256;
constexpr TextId kCategories[] = {TextId::monitor_all, TextId::monitor_current, TextId::monitor_flow,
    TextId::monitor_ammonia, TextId::monitor_temperature, TextId::monitor_humidity,
    TextId::monitor_level, TextId::monitor_state, TextId::monitor_other};

std::size_t category(const goapi::Point &p) noexcept {
  const std::string_view unit(p.unit);
  if (p.kind == goapi::PointKind::state || unit.empty()) return 7;
  if (unit == "A") return 1;
  if (unit == "L" || unit == "t" || unit == "t/h") return 2;
  if (unit == "ppm") return 3;
  if (unit == "°C" || unit == "℃" || unit == "'C") return 4;
  if (unit == "%") return 5;
  if (unit == "m" || unit == "mm") return 6;
  return 8;
}

const char *name_or_id(const char *name, const char *id) noexcept { return *name ? name : id; }

}  // namespace

void MonitoringPage::format_number(double value, char *out, std::size_t size) noexcept {
  if (!format_grouped_decimal(value, 2, out, size))
    std::snprintf(out, size, "%.4g", value);
}

namespace {

void time_text(goapi::KstSeconds time, char (&out)[12]) noexcept {
  if (time <= 0) { std::strcpy(out, "--:--:--"); return; }
  const auto civil = goapi::civil_from_seconds(time);
  std::snprintf(out, sizeof(out), "%02u:%02u:%02u", unsigned(civil.hour), unsigned(civil.minute), unsigned(civil.second));
}

void reception_text(i18n::Locale locale, goapi::KstSeconds received, goapi::KstSeconds now,
                    char (&out)[80]) noexcept {
  if (received <= 0) {
    std::snprintf(out, sizeof(out), "%s", generated::text(locale, TextId::monitor_no_time).data());
    return;
  }
  if (now <= 0) {
    char time[12];
    time_text(received, time);
    std::snprintf(out, sizeof(out), "%s", time);
    return;
  }
  const auto age = std::max<goapi::KstSeconds>(0, now - received);
  const auto id = age >= 86400 ? TextId::monitor_days : age >= 3600 ? TextId::monitor_hours
                 : age >= 60 ? TextId::monitor_minutes : TextId::monitor_seconds;
  const auto divisor = age >= 86400 ? 86400 : age >= 3600 ? 3600 : age >= 60 ? 60 : 1;
  const auto arg = i18n::FormatArgument::number("count", static_cast<std::uint32_t>(age / divisor));
  i18n::format_to(generated::text(locale, id), &arg, 1, out, sizeof(out));
}

void status_color(lv_obj_t *label, UiTheme &theme, TextId status) {
  if (!label) return;
  const bool good = status == TextId::monitor_normal || status == TextId::monitor_status_ready;
  const bool warn = status == TextId::monitor_delayed || status == TextId::monitor_stale;
  const bool error = status == TextId::monitor_status_error || status == TextId::monitor_status_auth ||
                     status == TextId::monitor_status_tls || status == TextId::monitor_status_timeout ||
                     status == TextId::monitor_reading_failed;
  style_status_badge(label, theme, good ? StatusTone::success : warn ? StatusTone::attention :
      error ? StatusTone::error : StatusTone::neutral);
  lv_obj_set_style_bg_opa(label, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(label, 6, 0);
  lv_obj_set_style_pad_hor(label, 5, 0);
  lv_obj_set_style_pad_ver(label, 3, 0);
}

}  // namespace

MonitoringPage::~MonitoringPage() {
  if (timer_) lv_timer_del(timer_);
  if (root_) lv_obj_del(root_);
  close_detail();
  close_compare();
}

bool MonitoringPage::mount(lv_obj_t *parent, const PageContext &context) {
  context_.emplace(context);
  if (!fonts_.initialize(generated::kUserFontManifest, {nullptr,
      [](void *, const char *path, std::uint32_t bytes, std::uint32_t crc) noexcept {
        return load_embedded_font({hmi_go_embedded_user_fonts, HMI_GO_EMBEDDED_USER_FONTS_COUNT}, path, bytes, crc);
      }, [](void *, lv_font_t *font) noexcept { lv_font_free(font); }})) return false;
  root_ = create_panel(parent, context.theme, PanelRole::plain, {LV_PCT(100), LV_PCT(100), 0, 10});
  if (!root_) return false;
  timer_ = lv_timer_create(on_timer, 100, this);
  render();
  return timer_ != nullptr;
}

void MonitoringPage::set_locale(i18n::Locale locale) noexcept {
  context_->locale = locale;
  dirty_ = true;
}

void MonitoringPage::on_timer(lv_timer_t *timer) {
  auto &self = *static_cast<MonitoringPage *>(timer->user_data);
  if (self.refresh_feedback_ == RefreshFeedback::minimum &&
      lv_tick_elaps(self.refresh_started_) >= kRefreshFeedbackMs) {
    self.refresh_feedback_ = RefreshFeedback::pending;
    self.dirty_ = true;
  }
  if (self.detail_) {
    self.sync_detail();
    if (self.dirty_) self.render();
    return;
  }
  if (self.comparison_) {
    self.sync_compare();
    if (self.dirty_) self.render();
    return;
  }
  if (wifi_connected(self.context_->wifi) != self.wifi_online_) {
    self.values_requested_ = false;
    self.dirty_ = true;
  }
  auto *data = self.context_->data;
  if (data) {
    const auto catalog = data->catalog_status().revision;
    const auto latest = data->latest_status().revision;
    const auto values = data->values_status().revision;
    if (catalog != self.catalog_revision_ || latest != self.latest_revision_ || values != self.values_revision_) {
      if (latest != self.latest_revision_ && data->latest_status().state == goapi::FetchState::ready)
        self.values_requested_ = false;
      self.catalog_revision_ = catalog;
      self.latest_revision_ = latest;
      self.values_revision_ = values;
      self.dirty_ = true;
    }
  }
  if (self.dirty_ || lv_tick_elaps(self.last_render_) >= 30000U) self.render();
}

void MonitoringPage::on_action(lv_event_t *event) {
  auto &self = *static_cast<MonitoringPage *>(lv_event_get_user_data(event));
  auto *target = lv_event_get_current_target(event);
  const auto action = reinterpret_cast<std::uintptr_t>(lv_obj_get_user_data(target));
  auto *service = self.context_->data;
  if (self.comparison_) {
    if (action == kBack) self.close_compare();
    else if (action == kCompareMode) {
      self.comparison_->total = !self.comparison_->total;
      self.dirty_ = true;
      self.sync_compare();
    } else if (action >= kCompareRange && action < kCompareRange + 4 &&
               self.compare_range_ != action - kCompareRange) {
      self.compare_range_ = action - kCompareRange;
      self.request_compare();
    } else if (action == kRefresh) self.request_compare(true);
    return;
  }
  if (self.detail_ && action >= kDetailRange && action < kDetailRange + 4) {
    if (self.detail_->range != action - kDetailRange) {
      self.detail_->range = action - kDetailRange;
      self.compare_range_ = self.detail_->point.kind == goapi::PointKind::cumulative ? 2 : self.detail_->range;
      self.detail_->cursor = goapi::kMaxBuckets;
      self.request_detail(false);
    }
    return;
  }
  if (action == kRefresh) {
    if (self.refresh_feedback_ != RefreshFeedback::idle ||
        !wifi_connected(self.context_->wifi) || !service || !service->configured()) return;
    self.refresh_started_ = lv_tick_get();
    self.refresh_feedback_ = RefreshFeedback::minimum;
    // 다음 서비스 tick을 기다리지 않고 터치한 버튼에 먼저 반응을 표시한다.
    self.apply_refresh_feedback(target);
    if (self.detail_) {
      self.request_detail(true);
      return;
    }
    service->request_catalog();
    service->request_latest();
    self.values_requested_ = false;
    self.dirty_ = true;
    return;
  }
  if (action == kBack) {
    if (self.detail_) {
      self.close_detail();
      self.dirty_ = true;
      return;
    }
    if (!self.site_id_[0]) { self.context_->back(self.context_->app); return; }
    self.site_id_[0] = 0;
    self.filter_ = 0;
    self.page_ = self.site_page_;
  } else if (action == kPrevious) {
    if (self.page_) --self.page_;
  } else if (action == kNext) {
    if (self.page_ + 1 < self.page_count_) ++self.page_;
  } else if (action == kCompareSelect) {
    self.selecting_compare_ = !self.selecting_compare_;
    if (!self.selecting_compare_) self.compare_count_ = 0;
    self.dirty_ = true;
    return;
  } else if (action == kCompareOpen) {
    self.open_compare();
    return;
  } else if (action >= kPoint && action - kPoint < self.visible_points_.size()) {
    const auto *id = self.visible_points_[action - kPoint].data();
    if (self.selecting_compare_) self.toggle_compare(id);
    else self.open_detail(id);
    return;
  } else if (action >= kFilter && action - kFilter < std::size(kCategories)) {
    self.filter_ = action - kFilter;
    self.page_ = 0;
  } else if (action >= kSite && action - kSite < self.visible_sites_.size()) {
    self.site_id_ = self.visible_sites_[action - kSite];
    self.site_page_ = self.page_;
    self.filter_ = self.page_ = 0;
  }
  self.values_requested_ = false;
  self.dirty_ = true;
}

void MonitoringPage::apply_refresh_feedback(lv_obj_t *button) noexcept {
  auto *caption = lv_obj_get_child(button, 0);
  const auto &palette = context_->theme.palette();
  set_fixed_label(caption, go_text::resolve(context_->locale, TextId::monitor_refreshing));
  lv_obj_set_style_bg_color(button, lv_color_hex(palette.tonal_container), LV_STATE_DISABLED);
  lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_DISABLED);
  lv_obj_set_style_opa(button, LV_OPA_COVER, LV_STATE_DISABLED);
  lv_obj_set_style_text_color(caption, lv_color_hex(palette.on_tonal_container), 0);
  lv_obj_add_state(button, LV_STATE_DISABLED);
}

void MonitoringPage::create_refresh_button(lv_obj_t *parent) {
  const auto button = create_action(parent, context_->theme, go_text::resolve(context_->locale, TextId::monitor_refresh),
      ButtonVariant::kOutlined, on_action, this, kRefreshButtonWidth);
  if (!button) return;
  lv_obj_set_user_data(button.button, reinterpret_cast<void *>(kRefresh));
  if (refresh_feedback_ != RefreshFeedback::idle) apply_refresh_feedback(button.button);
}

void MonitoringPage::render() {
  dirty_ = false;
  last_render_ = lv_tick_get();
  lv_obj_clean(root_);
  if (detail_) {
    render_detail();
    return;
  }
  if (comparison_) {
    render_compare();
    return;
  }
  prune_compare();
  auto &theme = context_->theme;
  const auto locale = context_->locale;
  auto *data = context_->data;
  wifi_online_ = wifi_connected(context_->wifi);
  if (!wifi_online_ || !data || !data->configured()) refresh_feedback_ = RefreshFeedback::idle;
  const auto status = wifi_online_ ? connection_status(data) : TextId::monitor_status_offline;
  const bool has_cache = wifi_online_ && data && data->configured() &&
      data->catalog_status().has_data && data->latest_status().has_data &&
      data->catalog_status().error != goapi::FetchError::unauthorized &&
      data->latest_status().error != goapi::FetchError::unauthorized;
  const bool cached_after_failure = has_cache && status != TextId::monitor_status_ready &&
      status != TextId::monitor_status_auth && status != TextId::monitor_status_forbidden;
  if (status != TextId::monitor_status_ready && !cached_after_failure) {
    const bool retrying = refresh_feedback_ != RefreshFeedback::idle && data->readings_pending();
    if (!retrying && refresh_feedback_ == RefreshFeedback::pending) refresh_feedback_ = RefreshFeedback::idle;
    auto *notice = create_panel(root_, theme, PanelRole::card, {LV_PCT(100), LV_SIZE_CONTENT, 20, 12});
    if (!notice) return;
    if (!create_label(notice, theme, go_text::resolve(locale, TextId::monitor_title), TextRole::kTitle)) return;
    if (auto *body = create_paragraph(notice, theme, TextRole::kBody)) {
      const auto message = !wifi_online_ ? TextId::setup_wifi_required :
          retrying ? TextId::monitor_data_loading : status;
      set_fixed_label(body, go_text::resolve(locale, message));
    }
    if (!wifi_online_ && context_->open_wifi)
      (void)create_action(notice, theme, go_text::resolve(locale, TextId::home_setup_open_wifi),
          ButtonVariant::kFilled, [](lv_event_t *event) {
            const auto &page = *static_cast<MonitoringPage *>(lv_event_get_user_data(event));
            page.context_->open_wifi(page.context_->app);
          }, this);
    else if (wifi_online_ && (retrying || status != TextId::monitor_status_loading))
      create_refresh_button(notice);
    return;
  }
  const auto *catalog = data ? data->catalog() : nullptr;
  const auto *readings = data ? data->readings() : nullptr;
  const auto *device = context_->device;
  const auto point_shown = [&](std::size_t index) {
    return !device || !device->point_visibility || !device->point_visibility->hidden(catalog->points[index].id);
  };
  std::array<std::uint16_t, goapi::kMaxSites> shown_sites{};
  std::array<std::uint16_t, goapi::kMaxSites> site_points{};
  std::size_t shown_site_count = 0;
  std::size_t shown_point_count = 0;
  if (catalog) {
    for (std::size_t i = 0; i < catalog->site_count; ++i) {
      const auto &entry = catalog->sites[i];
      if (device && device->site_visibility && device->site_visibility->hidden(entry.id)) continue;
      for (std::size_t j = 0; j < entry.point_count; ++j) site_points[i] += point_shown(entry.first_point + j);
      if (entry.point_count && !site_points[i]) continue;
      shown_sites[shown_site_count++] = static_cast<std::uint16_t>(i);
      shown_point_count += site_points[i];
    }
  }
  const std::size_t site_index = catalog && site_id_[0] ? catalog->find_site(site_id_.data()) : goapi::kMaxSites;
  const auto sites_end = shown_sites.begin() + shown_site_count;
  const auto *site = std::find(shown_sites.begin(), sites_end, site_index) != sites_end
      ? &catalog->sites[site_index] : nullptr;
  if (!site) { site_id_[0] = 0; filter_ = 0; }
  std::array<std::uint16_t, kPageSize> visible{};
  std::array<std::uint16_t, std::size(kCategories)> totals{};
  std::size_t matching = 0;
  if (site) {
    for (std::size_t i = 0; i < site->point_count; ++i) {
      const auto point = site->first_point + i;
      if (point_shown(point)) ++totals[category(catalog->points[point])];
    }
    totals[0] = site_points[site_index];
    if (filter_ >= totals.size() || !totals[filter_]) filter_ = 0;
    matching = totals[filter_];
  } else matching = shown_site_count;
  const auto per_page = site ? kPageSize : kSitePageSize;
  page_count_ = std::max<std::size_t>(1U, (matching + per_page - 1) / per_page);
  page_ = std::min(page_, page_count_ - 1);
  const bool readings_pending = data->readings_pending();
  const auto &value_status = data->values_status();
  const bool other_values_pending = value_status.state == goapi::FetchState::loading ||
                                    value_status.state == goapi::FetchState::waiting_network;
  bool value_targets = false;
  if (site) {
    std::size_t offset = 0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < site->point_count && count < visible.size(); ++i) {
      const auto point = site->first_point + i;
      if (point_shown(point) && (!filter_ || category(catalog->points[point]) == filter_) &&
          offset++ >= page_ * kPageSize) {
        visible[count++] = static_cast<std::uint16_t>(point);
        value_targets |= catalog->points[point].kind != goapi::PointKind::unknown;
      }
    }
    // 화면을 바꿔도 이전 묶음의 완료를 기다린 뒤 새 목록을 요청한다.
    if (!cached_after_failure && !values_requested_ && value_targets && !readings_pending && !other_values_pending &&
        data->latest_status().state == goapi::FetchState::ready)
      values_requested_ = data->request_values(visible.data(), count);
  }
  const bool values_pending = !cached_after_failure && value_targets && (!values_requested_ ||
      value_status.state == goapi::FetchState::loading ||
      value_status.state == goapi::FetchState::waiting_network);
  const bool values_failed = value_targets && values_requested_ &&
      value_status.state == goapi::FetchState::failed;
  const bool fetching = readings_pending || values_pending;
  if (!fetching && refresh_feedback_ == RefreshFeedback::pending) refresh_feedback_ = RefreshFeedback::idle;
  const bool loading = fetching || refresh_feedback_ == RefreshFeedback::minimum;

  const auto fixed = [&](lv_obj_t *parent, TextId id, TextRole role = TextRole::kBody) {
    return create_label(parent, theme, go_text::resolve(locale, id), role);
  };
  const auto action = [&](lv_obj_t *parent, TextId id, std::uintptr_t code) {
    const auto item = create_action(parent, theme, go_text::resolve(locale, id),
        ButtonVariant::kOutlined, on_action, this);
    if (item) lv_obj_set_user_data(item.button, reinterpret_cast<void *>(code));
    return item;
  };
  const auto dynamic = [&](lv_obj_t *parent, const char *text, TextRole role) {
    auto *label = create_label(parent, text, theme, role);
    if (label) lv_obj_set_style_text_font(label, font_.get(), 0);
    return label;
  };
  const auto meta = [&](lv_obj_t *parent, const char *text,
                        const lv_font_t *font = &hmi_go_monitor_14_regular) {
    return create_label(parent, theme, {text, font}, TextRole::kMuted);
  };
  const auto row = [&](lv_obj_t *parent, PanelRole role, lv_coord_t height, lv_coord_t padding = 0) {
    return create_panel(parent, theme, role, {LV_PCT(100), height, padding, 8, LV_FLEX_FLOW_ROW,
        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  };
  auto *bar = row(root_, PanelRole::header, 64, 7);
  if (!bar) return;
  action(bar, site ? TextId::monitor_sites_back : TextId::common_back, kBack);
  auto *title = site ? dynamic(bar, name_or_id(site->name, site->id), TextRole::kTitle)
                     : fixed(bar, TextId::monitor_title, TextRole::kTitle);
  if (title) {
    if (site) {
      lv_obj_set_style_max_width(title, 146, 0);
    }
  }
  const auto shown_status = loading ? TextId::monitor_data_loading :
      cached_after_failure ? TextId::monitor_stale : values_failed ? TextId::monitor_status_error : status;
  if (loading) {
    if (auto *spinner = create_spinner(bar, theme, 15)) {
      lv_obj_set_style_arc_width(spinner, 2, LV_PART_MAIN);
      lv_obj_set_style_arc_width(spinner, 2, LV_PART_INDICATOR);
    }
  }
  status_color(fixed(bar, shown_status), theme, shown_status);
  goapi::KstSeconds now = 0;
  if (data) (void)data->server_now(now);
  if (catalog && data->catalog_status().has_data && !(site && selecting_compare_ && page_count_ > 1)) {
    char stamp[12];
    if (!(site && selecting_compare_) && data->latest_status().has_data && data->latest_completed_at()) {
      time_text(data->latest_completed_at(), stamp);
      meta(bar, stamp, &hmi_go_settings_status_16_regular);
    }
    char buffer[96]{};
    if (site) {
      const auto count = i18n::FormatArgument::number("count", site_points[site_index]);
      i18n::format_to(generated::text(locale, TextId::monitor_site_count), &count, 1, buffer, sizeof(buffer));
    } else {
      const i18n::FormatArgument args[] = {i18n::FormatArgument::number("sites", shown_site_count),
                                          i18n::FormatArgument::number("points", shown_point_count)};
      i18n::format_to(generated::text(locale, TextId::monitor_counts), args, 2, buffer, sizeof(buffer));
    }
    meta(bar, buffer, &hmi_go_settings_status_16_regular);
  }
  const auto grow_space = [&](lv_obj_t *parent) {
    return create_panel(parent, theme, PanelRole::plain, {0, 0, 0, 0, LV_FLEX_FLOW_ROW,
        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  };
  if (!grow_space(bar)) return;
  if (page_count_ > 1) {
    auto previous = action(bar, TextId::monitor_previous, kPrevious);
    if (previous && page_ == 0) lv_obj_add_state(previous.button, LV_STATE_DISABLED);
    char pages[20];
    std::snprintf(pages, sizeof(pages), "%u / %u", unsigned(page_ + 1), unsigned(page_count_));
    meta(bar, pages);
    auto next = action(bar, TextId::monitor_next, kNext);
    if (next && page_ + 1 == page_count_) lv_obj_add_state(next.button, LV_STATE_DISABLED);
  }
  if (site) add_compare_controls(bar);
  if (!site || !selecting_compare_) create_refresh_button(bar);

  if (!matching) {
    auto *empty = create_panel(root_, theme, PanelRole::card, {LV_PCT(100), LV_SIZE_CONTENT, 20, 10});
    fixed(empty, TextId::monitor_empty_title, TextRole::kTitle);
    auto *body = create_paragraph(empty, theme, TextRole::kMuted);
    if (body) set_fixed_label(body, go_text::resolve(locale, status == TextId::monitor_status_setup ||
        status == TextId::monitor_status_offline ? TextId::monitor_connection_body : TextId::monitor_empty_body));
    return;
  }
  if (site) {
    auto *filter_row = row(root_, PanelRole::plain, LV_SIZE_CONTENT);
    if (!filter_row) return;
    auto *filters = create_segmented_group(filter_row, theme);
    if (!filters) return;
    lv_obj_set_flex_grow(filters, 1);
    lv_obj_t *selected = nullptr;
    for (std::size_t i = 0; i < totals.size(); ++i) {
      if (!totals[i]) continue;
      const auto text = go_text::resolve(locale, kCategories[i]);
      char caption[80];
      std::snprintf(caption, sizeof(caption), "%s %u", text.text, unsigned(totals[i]));
      const auto button = create_segment(filters, theme, {caption, text.font}, filter_ == i, on_action, this);
      if (button) {
        lv_obj_set_user_data(button.button, reinterpret_cast<void *>(kFilter + i));
        if (filter_ == i) selected = button.button;
      }
    }
    if (selected && filter_ != 0) lv_obj_scroll_to_view(selected, LV_ANIM_OFF);
    if (selecting_compare_) {
      auto *hint = fixed(filter_row, TextId::monitor_compare_hint, TextRole::kMuted);
      if (hint) {
        lv_obj_set_width(hint, lv_disp_get_hor_res(lv_obj_get_disp(root_)) >= 1200 ? 350 : 310);
        lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_RIGHT, 0);
      }
    }
  } else fixed(root_, TextId::monitor_sites, TextRole::kTitle);

  auto *grid = create_panel(root_, theme, PanelRole::plain, {LV_PCT(100), 0, 0, 10,
      LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  if (!grid) return;
  const auto shown = std::min(per_page, matching - page_ * per_page);
  const auto row_count = site ? kPointRows : (shown + kColumns - 1) / kColumns;
  for (std::size_t y = 0; y < row_count; ++y) {
    auto *line = row(grid, PanelRole::plain, site ? 0 : 182);
    if (!line) return;
    if (site) lv_obj_set_flex_grow(line, 1);
    // 빈 행도 레이아웃에 남겨 필터나 마지막 페이지에서 카드 높이를 유지한다.
    if (y * kColumns >= shown) continue;
    for (std::size_t x = 0; x < kColumns; ++x) {
      const auto slot = y * kColumns + x;
      const lv_coord_t padding = site ? 8 : 14;
      const lv_coord_t spacing = site ? 3 : 8;
      auto *card = create_panel(line, theme, slot < shown ? PanelRole::card : PanelRole::plain,
          {0, LV_PCT(100), padding, spacing, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
      if (!card) return;
      if (slot >= shown) continue;
      if (!site) {
        const auto index = shown_sites[page_ * per_page + slot];
        const auto &entry = catalog->sites[index];
        std::snprintf(visible_sites_[slot].data(), visible_sites_[slot].size(), "%s", entry.id);
        auto *name = dynamic(card, name_or_id(entry.name, entry.id), TextRole::kTitle);
        if (name) { lv_obj_set_width(name, LV_PCT(100)); lv_label_set_long_mode(name, LV_LABEL_LONG_DOT); }
        const auto arg = i18n::FormatArgument::number("count", site_points[index]);
        char count[64]{};
        i18n::format_to(generated::text(locale, TextId::monitor_site_count), &arg, 1, count, sizeof(count));
        meta(card, count, &hmi_go_body_18_regular);
        goapi::KstSeconds recent = 0;
        std::array<unsigned, std::size(kCategories)> summary{};
        bool needs_attention = false;
        for (std::size_t i = 0; i < entry.point_count; ++i) {
          const auto point = entry.first_point + i;
          if (!point_shown(point)) continue;
          ++summary[category(catalog->points[point])];
          if (!readings) continue;
          const auto &reading = (*readings)[point];
          recent = std::max(recent, reading.received_at);
          needs_attention |= !reading.valid || delayed(reading, now);
        }
        auto *categories = create_panel(card, theme, PanelRole::plain,
            {LV_PCT(100), LV_SIZE_CONTENT, 0, 6, LV_FLEX_FLOW_ROW_WRAP});
        if (!categories) continue;
        const bool dark = theme.mode() == ThemeMode::kDark;
        const auto category_background = lv_color_hex(dark ? 0x273C4E : 0xEDF3F8);
        std::size_t groups = 0;
        for (std::size_t i = 1; i < summary.size() && groups < 3; ++i) {
          if (!summary[i]) continue;
          char caption[48];
          std::snprintf(caption, sizeof(caption), "%s %u", generated::text(locale, kCategories[i]).data(), summary[i]);
          auto *category_label = create_label(categories, theme, {caption, &hmi_go_control_18_bold}, TextRole::kMuted);
          if (!category_label) continue;
          lv_obj_set_style_bg_color(category_label, category_background, 0);
          lv_obj_set_style_bg_opa(category_label, LV_OPA_COVER, 0);
          lv_obj_set_style_radius(category_label, 6, 0);
          lv_obj_set_style_pad_hor(category_label, 8, 0);
          lv_obj_set_style_pad_ver(category_label, 3, 0);
          ++groups;
        }
        if (!grow_space(card)) continue;
        char received[80]{};
        if (recent || !readings_pending) reception_text(locale, recent, now, received);
        auto *footer = row(card, PanelRole::plain, LV_SIZE_CONTENT);
        auto *time = meta(footer, received, &hmi_go_settings_status_16_regular);
        if (time) lv_obj_set_flex_grow(time, 1);
        const auto quality = recent ? needs_attention ? TextId::monitor_delayed : TextId::monitor_normal :
            readings_pending ? TextId::monitor_reading_loading : TextId::monitor_missing;
        status_color(fixed(footer, quality == TextId::monitor_delayed ? TextId::monitor_site_attention : quality),
                     theme, quality);
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
        require_pointer_release_inside(card);
        lv_obj_set_user_data(card, reinterpret_cast<void *>(kSite + slot));
        lv_obj_add_event_cb(card, on_action, LV_EVENT_CLICKED, this);
        continue;
      }
      const auto index = visible[slot];
      const auto &point = catalog->points[index];
      const bool chosen = selecting_compare_ && selected_slot(point.id) < compare_count_;
      const bool blocked = selecting_compare_ && !chosen &&
          (compare_count_ == kCompareSlots || !compare_compatible(point));
      if (selecting_compare_) {
        const auto &palette = theme.palette();
        lv_obj_set_style_bg_color(card, lv_color_hex(chosen ? palette.tonal_container :
            blocked ? palette.background : palette.surface), 0);
        if (chosen) {
          lv_obj_set_style_border_width(card, 2, 0);
          lv_obj_set_style_border_color(card, lv_color_hex(palette.primary), 0);
        }
      }
      if (selecting_compare_ ? !blocked : point.kind != goapi::PointKind::unknown) {
        std::memcpy(visible_points_[slot].data(), point.id, sizeof(point.id));
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
        require_pointer_release_inside(card);
        lv_obj_set_user_data(card, reinterpret_cast<void *>(kPoint + slot));
        lv_obj_add_event_cb(card, on_action, LV_EVENT_CLICKED, this);
      }
      const auto reading = readings ? (*readings)[index] : goapi::Reading{};
      const auto *values = data->values();
      const auto *daily = values ? &(*values)[index] : nullptr;
      auto *name_row = selecting_compare_ ? row(card, PanelRole::plain, 48) : card;
      auto *name = name_row ? dynamic(name_row, name_or_id(point.name, point.id), TextRole::kBody) : nullptr;
      if (name) {
        configure_multiline(name, selecting_compare_ ? 0 : LV_PCT(100), 48, 5);
        if (selecting_compare_) lv_obj_set_flex_grow(name, 1);
      }
      if (chosen && name_row) {
        auto *mark = create_label(name_row, LV_SYMBOL_OK, theme, TextRole::kBody);
        if (mark) lv_obj_set_style_text_color(mark, lv_color_hex(theme.palette().primary), 0);
      }
      const bool accumulated = point.kind == goapi::PointKind::cumulative;
      const bool daily_ready = daily && daily->has_usage && daily->today.valid;
      const bool valid = accumulated ? daily_ready : reading.valid;
      const bool pending = !valid && (readings_pending || (accumulated && values_pending));
      const bool failed = !valid && accumulated && values_failed;
      auto *measure = row(card, PanelRole::plain, 30);
      char amount[42];
      std::snprintf(amount, sizeof(amount), "%s", generated::text(locale, TextId::monitor_value_unavailable).data());
      if (valid) format_number(accumulated ? daily->today.value : reading.value, amount, sizeof(amount));
      if (accumulated && valid) fixed(measure, TextId::monitor_today, TextRole::kMuted);
      if (!create_label(measure, theme, {amount, &hmi_go_reading_30_bold}, TextRole::kDisplay)) continue;
      const auto *unit_font = &hmi_go_monitor_14_regular;
      const std::string_view unit(point.unit);
      if (unit != "A" && unit != "L" && unit != "m" && unit != "mm" && unit != "ppm" &&
          unit != "%" && unit != "°C" && unit != "t" && unit != "t/h") unit_font = font_.get();
      if (!unit.empty() && !create_label(measure, theme, {point.unit, unit_font}, TextRole::kMuted)) continue;
      if (accumulated && daily && daily->yesterday.valid) {
        char prior[42]; format_number(daily->yesterday.value, prior, sizeof(prior));
        char ref[95]; std::snprintf(ref, sizeof(ref), "%s %s %s",
            generated::text(locale, TextId::monitor_yesterday).data(), prior, point.unit);
        meta(card, ref);
      } else if (!accumulated && daily && daily->extrema_valid) {
        char minimum[24], maximum[24], ref[90];
        format_number(daily->min, minimum, sizeof(minimum));
        format_number(daily->max, maximum, sizeof(maximum));
        std::snprintf(ref, sizeof(ref), "%s %s - %s %s", generated::text(locale, TextId::monitor_today).data(),
                      minimum, maximum, point.unit);
        meta(card, ref);
      }
      if (!grow_space(card)) continue;
      auto *footer = row(card, PanelRole::plain, LV_SIZE_CONTENT);
      if (!footer) continue;
      const auto received = daily_ready ? std::max(reading.received_at, daily->today.received_at)
                                        : reading.received_at;
      char stamp[80]{};
      if (received || (!pending && !failed)) reception_text(locale, received, now, stamp);
      auto *stamp_label = meta(footer, stamp, &hmi_go_settings_status_16_regular);
      if (stamp_label) lv_obj_set_flex_grow(stamp_label, 1);
      const auto quality = pending ? TextId::monitor_reading_loading :
          failed ? TextId::monitor_reading_failed :
          !reading.valid && !daily_ready ? TextId::monitor_missing :
          accumulated && !daily_ready ? TextId::monitor_aggregate_missing :
          delayed(received, now) ? TextId::monitor_delayed : TextId::monitor_normal;
      status_color(fixed(footer, quality), theme, quality);
    }
  }
}

}  // namespace hmi::apps::go
