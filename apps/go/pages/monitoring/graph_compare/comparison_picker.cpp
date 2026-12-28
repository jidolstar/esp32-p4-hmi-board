#include "graph_comparison.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <string_view>

#include "hmi/i18n/format.hpp"
#include "hmi/ui/layout.hpp"
#include "i18n/catalog.hpp"
#include "monitor/point_category.hpp"
#include "pages/device_settings_page.hpp"

namespace hmi::apps::go {
namespace {
using generated::TextId;
using namespace ui;
using goapi::PointKind;
constexpr char kRecentKey[] = "go_compare_v1";
constexpr std::size_t kRecentBytes = 2800;
constexpr std::size_t kRecentPageSize = 5;
constexpr lv_coord_t kItemHeight = 54, kKindHeight = 62;

std::size_t items_per_page(bool kinds, bool wide) noexcept {
  return kinds ? 12 : wide ? 27 : 18;
}

std::string_view take(std::string_view &text, char separator) noexcept {
  const auto end = text.find(separator);
  const auto head = text.substr(0, end);
  text.remove_prefix(end == text.npos ? text.size() : end + 1);
  return head;
}

bool safe_field(std::string_view value) noexcept {
  return value.find_first_of("\t\r\n") == value.npos;
}
}  // namespace

bool GraphComparison::visible(const goapi::Point &point) const noexcept {
  const auto *device = context_->device;
  return point.kind != PointKind::unknown &&
      (!device || !device->point_visibility || !device->point_visibility->hidden(point.id));
}

bool GraphComparison::item_matches(const goapi::Point &point) const noexcept {
  return point.kind == picker_->kind && std::strcmp(point.unit, picker_->unit.data()) == 0;
}

std::size_t GraphComparison::selected_slot(const char *id) const noexcept {
  for (std::size_t i = 0; i < compare_count_; ++i)
    if (std::strcmp(compare_ids_[i].data(), id) == 0) return i;
  return compare_count_;
}

void GraphComparison::prune_compare() noexcept {
  const auto *catalog = context_->data->catalog();
  const auto site = catalog ? catalog->find_site(site_id_.data()) : goapi::kMaxSites;
  std::size_t kept = 0;
  for (std::size_t i = 0; catalog && i < compare_count_; ++i) {
    const auto index = catalog->find_point(compare_ids_[i].data());
    if (index >= catalog->point_count) continue;
    const auto &point = catalog->points[index];
    if (point.site == site && item_matches(point) && visible(point)) compare_ids_[kept++] = compare_ids_[i];
  }
  compare_count_ = kept;
}

void GraphComparison::refresh_picker() noexcept {
  auto &p = *picker_;
  p.recent_count = 0;
  p.values_requested = false;
  p.group_count = p.item_count = p.valid_groups = 0;
  p.group = goapi::kMaxPoints;
  p.catalog_revision = context_->data->catalog_status().revision;
  const auto *catalog = context_->data->catalog();
  if (!catalog) return;
  const auto index = catalog->find_site(site_id_.data());
  if (index >= catalog->site_count) return;
  const auto &site = catalog->sites[index];
  for (std::size_t offset = 0; offset < site.point_count; ++offset) {
    const auto point_index = static_cast<std::uint16_t>(site.first_point + offset);
    const auto &point = catalog->points[point_index];
    if (!visible(point)) continue;
    std::size_t group = 0;
    for (; group < p.group_count; ++group) {
      const auto &sample = catalog->points[p.groups[group].point];
      if (point.kind == sample.kind && std::strcmp(point.unit, sample.unit) == 0) break;
    }
    if (group == p.group_count) p.groups[p.group_count++] = {point_index, 0};
    if (++p.groups[group].count == 2) ++p.valid_groups;
    if (item_matches(point)) {
      p.group = group;
      p.items[p.item_count++] = point_index;
    }
  }
  load_recent();
}

void GraphComparison::choose_group(std::size_t group, bool restore) noexcept {
  auto &p = *picker_;
  if (group >= p.group_count || p.groups[group].count < 2) return;
  const auto &sample = context_->data->catalog()->points[p.groups[group].point];
  p.kind = sample.kind;
  std::memcpy(p.unit.data(), sample.unit, p.unit.size());
  p.page = 0;
  compare_count_ = 0;
  refresh_picker();
  if (restore) {
    for (std::size_t i = 0; i < p.recent_count; ++i) {
      if (p.recent[i].group != group) continue;
      apply_recent(p.recent[i]);
      break;
    }
  }
  stage_ = Stage::items;
  dirty_ = true;
}

void GraphComparison::load_recent() noexcept {
  if (!context_->device) return;
  const auto &port = context_->device->text_settings;
  std::unique_ptr<char[]> buffer(new (std::nothrow) char[kRecentBytes]{});
  if (!buffer || !port.valid() || !port.load(port.context, kRecentKey, buffer.get(), kRecentBytes)) return;
  const auto *catalog = context_->data->catalog();
  if (!catalog) return;
  auto &p = *picker_;
  const auto site = catalog->find_site(site_id_.data());
  std::string_view records(buffer.get());
  while (!records.empty() && p.recent_count < kRecentLimit) {
    auto record = take(records, '\n');
    const auto id = take(record, '\t');
    const auto kind = take(record, '\t');
    const auto unit = take(record, '\t');
    if (id != site_id_.data() || kind.size() != 1) continue;
    std::size_t group = 0;
    for (; group < p.group_count; ++group) {
      const auto &sample = catalog->points[p.groups[group].point];
      if (p.groups[group].count >= 2 && kind.front() == '0' + int(sample.kind) && unit == sample.unit) break;
    }
    if (group == p.group_count) continue;
    const auto &sample = catalog->points[p.groups[group].point];
    Recent entry{};
    entry.group = group;
    std::size_t count = 0;
    while (!record.empty() && count < kCompareSlots) {
      const auto saved = take(record, '\t');
      const auto index = catalog->find_point(saved);
      if (index >= catalog->point_count) continue;
      const auto &point = catalog->points[index];
      if (point.site != site || point.kind != sample.kind || unit != point.unit || !visible(point)) continue;
      const auto end = entry.points.begin() + count;
      if (std::find(entry.points.begin(), end, index) != end) continue;
      entry.points[count++] = static_cast<std::uint16_t>(index);
    }
    if (count < 2) continue;
    entry.count = count;
    const auto end = p.recent.begin() + p.recent_count;
    if (std::any_of(p.recent.begin(), end, [&](const Recent &old) {
          return old.count == count && std::is_permutation(entry.points.begin(), entry.points.begin() + count,
                                                          old.points.begin());
        })) continue;
    p.recent[p.recent_count++] = entry;
  }
}

void GraphComparison::apply_recent(const Recent &entry) noexcept {
  const auto &catalog = *context_->data->catalog();
  compare_count_ = entry.count;
  for (std::size_t i = 0; i < entry.count; ++i)
    std::memcpy(compare_ids_[i].data(), catalog.points[entry.points[i]].id, goapi::kIdCapacity);
}

void GraphComparison::remember() noexcept {
  if (!context_->device || !safe_field(site_id_.data()) || !safe_field(picker_->unit.data())) return;
  const auto &port = context_->device->text_settings;
  if (!port.valid()) return;
  for (std::size_t i = 0; i < compare_count_; ++i)
    if (!safe_field(compare_ids_[i].data())) return;
  std::unique_ptr<char[]> old(new (std::nothrow) char[kRecentBytes]{});
  std::unique_ptr<char[]> out(new (std::nothrow) char[kRecentBytes]{});
  if (!old || !out) return;
  port.load(port.context, kRecentKey, old.get(), kRecentBytes);
  const auto kind = static_cast<char>('0' + int(picker_->kind));
  auto used = static_cast<std::size_t>(std::snprintf(out.get(), kRecentBytes, "%s\t%c\t%s",
      site_id_.data(), kind, picker_->unit.data()));
  for (std::size_t i = 0; i < compare_count_; ++i)
    used += static_cast<std::size_t>(std::snprintf(out.get() + used, kRecentBytes - used, "\t%s", compare_ids_[i].data()));
  out[used++] = '\n';
  std::string_view remaining(old.get());
  for (std::size_t kept = 1; kept < kRecentLimit && !remaining.empty();) {
    const auto line = take(remaining, '\n');
    auto fields = line;
    const auto site = take(fields, '\t'), type = take(fields, '\t'), unit = take(fields, '\t');
    if (site == site_id_.data() && type.size() == 1 && type.front() == kind && unit == picker_->unit.data()) {
      // 선택 순서가 달라도 같은 조합이면 최신 순서로 한 번만 저장한다.
      std::size_t matched = 0;
      while (!fields.empty()) {
        const auto saved = take(fields, '\t');
        const auto end = compare_ids_.begin() + compare_count_;
        if (std::none_of(compare_ids_.begin(), end, [&](const PointId &id) { return saved == id.data(); })) {
          matched = 0;
          break;
        }
        ++matched;
      }
      if (matched == compare_count_ && fields.empty()) continue;
    }
    if (used + line.size() + 1 >= kRecentBytes) break;
    std::memcpy(out.get() + used, line.data(), line.size());
    used += line.size();
    out[used++] = '\n';
    ++kept;
  }
  if (std::strcmp(out.get(), old.get()) != 0 && port.save(port.context, kRecentKey, out.get())) {
    picker_->recent_count = 0;
    load_recent();
  }
}

void GraphComparison::toggle_compare(std::size_t index) noexcept {
  const auto *catalog = context_->data->catalog();
  if (!catalog || index >= catalog->point_count) return;
  const auto &point = catalog->points[index];
  if (point.site != catalog->find_site(site_id_.data()) || !item_matches(point) || !visible(point)) return;
  const auto slot = selected_slot(point.id);
  if (slot < compare_count_) {
    for (auto i = slot; i + 1 < compare_count_; ++i) compare_ids_[i] = compare_ids_[i + 1];
    --compare_count_;
  } else if (compare_count_ < kCompareSlots) {
    std::memcpy(compare_ids_[compare_count_++].data(), point.id, sizeof(point.id));
  }
  dirty_ = true;
}

void GraphComparison::render_actions(lv_obj_t *parent, const char *site_id) {
  std::snprintf(launch_site_.data(), launch_site_.size(), "%s", site_id);
  const auto button = create_action(parent, context_->theme,
      go_text::resolve(context_->locale, TextId::monitor_compare_select), ButtonVariant::kOutlined, on_action, this);
  if (button) lv_obj_set_user_data(button.button, reinterpret_cast<void *>(kLaunch));
}

void GraphComparison::launch() {
  if (scrim_ || !context_->data) return;
  picker_.reset(new (std::nothrow) Picker{});
  if (!picker_) return;
  scrim_ = create_modal_scrim(root_, context_->theme);
  if (!scrim_) { picker_.reset(); return; }
  auto *display = lv_obj_get_disp(root_);
  const bool wide = lv_disp_get_hor_res(display) >= 1200;
  panel_ = create_modal_panel(scrim_, context_->theme,
      wide ? 1136 : lv_disp_get_hor_res(display) - 48,
      lv_disp_get_ver_res(display) - (wide ? 52 : 36));
  if (!panel_) { close_modal(); return; }
  lv_obj_set_style_pad_all(panel_, wide ? 19 : 15, 0);
  lv_obj_set_style_pad_row(panel_, 7, 0);
  lv_obj_set_flex_flow(panel_, LV_FLEX_FLOW_COLUMN);
  site_id_ = launch_site_;
  compare_count_ = 0;
  compare_range_ = 2;
  stage_ = Stage::notice;
  refresh_picker();
  if (picker_->valid_groups) {
    stage_ = Stage::kinds;
    if (picker_->group_count == 1) choose_group(0);
  }
  render();
}

void GraphComparison::close_modal() noexcept {
  close_compare();
  if (scrim_) lv_obj_del(scrim_);
  scrim_ = panel_ = nullptr;
  picker_.reset();
  compare_count_ = 0;
  dirty_ = false;
}

void GraphComparison::tick() noexcept {
  if (!scrim_) return;
  const auto &data = *context_->data;
  if (picker_->catalog_revision != data.catalog_status().revision) {
    refresh_picker();
    prune_compare();
    if (!picker_->valid_groups) {
      close_compare();
      stage_ = Stage::notice;
    } else if (stage_ == Stage::notice || (stage_ == Stage::items && picker_->item_count < 2)) {
      stage_ = Stage::kinds;
      if (picker_->group_count == 1) choose_group(0);
    }
    dirty_ = true;
  }
  if (stage_ == Stage::recent && !picker_->recent_count) stage_ = Stage::kinds;
  if (comparison_) sync_compare();
  if (stage_ == Stage::items && picker_->kind == PointKind::cumulative) {
    auto &p = *picker_;
    const auto &status = data.values_status();
    if (p.values_revision != status.revision) {
      p.values_revision = status.revision;
      dirty_ = true;
    }
    // 기존 모니터링 요청을 덮어쓰지 않고 현재 페이지의 집계만 한 번 요청한다.
    const auto size = items_per_page(false, lv_disp_get_hor_res(lv_obj_get_disp(panel_)) >= 1200);
    const auto first = p.page * size;
    if (!p.values_requested && first < p.item_count && wifi_connected(context_->wifi) &&
        status.state != goapi::FetchState::loading && status.state != goapi::FetchState::waiting_network)
      p.values_requested = context_->data->request_values(p.items.data() + first, std::min(size, p.item_count - first));
  }
  if (stage_ == Stage::items && picker_->latest_revision != data.latest_status().revision) {
    picker_->latest_revision = data.latest_status().revision;
    dirty_ = true;
  }
  if (dirty_) render();
}

void GraphComparison::on_action(lv_event_t *event) {
  auto &self = *static_cast<GraphComparison *>(lv_event_get_user_data(event));
  const auto action = reinterpret_cast<std::uintptr_t>(lv_obj_get_user_data(lv_event_get_current_target(event)));
  if (action == kLaunch) { self.launch(); return; }
  if (!self.scrim_) return;
  if (action == kClose) { self.close_modal(); return; }
  auto &p = *self.picker_;
  if (p.catalog_revision != self.context_->data->catalog_status().revision) {
    self.dirty_ = true;
    return;
  }
  if (self.comparison_) {
    if (action == kBack) self.close_compare();
    else if (action == kRefresh) self.request_compare(true);
    else if (action == kCompareMode) {
      self.comparison_->total = !self.comparison_->total;
      self.dirty_ = true;
      self.sync_compare();
    } else if (action >= kCompareRange && action < kCompareRange + 4 && self.compare_range_ != action - kCompareRange) {
      self.compare_range_ = action - kCompareRange;
      self.request_compare();
    }
    return;
  }
  auto &page = self.stage_ == Stage::recent ? p.recent_page : self.stage_ == Stage::kinds ? p.kind_page : p.page;
  if (action == kPrevious || action == kNext) p.values_requested = false;
  if (action == kPrevious && page) --page;
  else if (action == kNext && page + 1 < p.pages) ++page;
  else if (action == kBack) self.stage_ = self.stage_ == Stage::recent ? p.previous : Stage::kinds;
  else if (action == kRecent && p.recent_count) {
    p.previous = self.stage_;
    p.recent_page = 0;
    self.stage_ = Stage::recent;
  } else if (self.stage_ == Stage::recent && action >= kReplay && action - kReplay < p.recent_count) {
    const auto entry = p.recent[action - kReplay];
    self.choose_group(entry.group, false);
    self.apply_recent(entry);
    self.open_compare();
  } else if (action == kCompareOpen) self.open_compare();
  else if (action >= kGroup && action - kGroup < p.group_count) self.choose_group(action - kGroup);
  else if (action >= kItem && action - kItem < goapi::kMaxPoints) self.toggle_compare(action - kItem);
  self.dirty_ = true;
}

void GraphComparison::render() {
  if (!panel_) return;
  auto *display = lv_obj_get_disp(panel_);
  const bool wide = lv_disp_get_hor_res(display) >= 1200;
  const auto maximum = lv_disp_get_ver_res(display) - (wide ? 52 : 36);
  auto height = maximum;
  if (stage_ == Stage::notice) height = 176;
  else if (stage_ == Stage::recent)
    height = 188 + 69 * std::min(kRecentPageSize, picker_->recent_count);
  else if (stage_ == Stage::kinds || stage_ == Stage::items) {
    const bool kinds = stage_ == Stage::kinds;
    const auto count = kinds ? picker_->group_count : picker_->item_count;
    if (count <= items_per_page(kinds, wide)) {
      const auto rows = static_cast<int>((count + 2) / 3);
      height = std::min<int>(maximum, (wide ? 38 : 30) + 50 + 24 + 51 +
          rows * (kinds ? kKindHeight : kItemHeight) + 7 * (rows + 4) + 8);
    }
  }
  lv_obj_set_height(panel_, static_cast<lv_coord_t>(height));
  lv_obj_center(panel_);
  dirty_ = false;
  lv_obj_clean(panel_);
  if (comparison_) render_content();
  else render_picker();
}

void GraphComparison::render_picker() {
  auto &p = *picker_;
  auto &theme = context_->theme;
  const auto locale = context_->locale;
  const auto fixed = [&](lv_obj_t *parent, TextId id, TextRole role = TextRole::kBody) {
    return create_label(parent, theme, go_text::resolve(locale, id), role);
  };
  const auto action = [&](lv_obj_t *parent, TextId id, std::uintptr_t code,
                          ButtonVariant look = ButtonVariant::kOutlined) {
    auto button = create_action(parent, theme, go_text::resolve(locale, id), look, on_action, this);
    if (button) lv_obj_set_user_data(button.button, reinterpret_cast<void *>(code));
    return button.button;
  };
  const auto row = [&](lv_obj_t *parent, lv_coord_t height) {
    return create_panel(parent, theme, PanelRole::plain, {LV_PCT(100), height, 0, 7,
        LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  };
  const auto spacer = [&](lv_obj_t *parent) {
    return create_panel(parent, theme, PanelRole::plain, {0, 0, 0, 0,
        LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  };
  const bool kinds = stage_ == Stage::kinds;
  const bool recent = stage_ == Stage::recent;
  auto *header = row(panel_, 50);
  if (!header) return;
  if (recent || (stage_ == Stage::items && p.group_count > 1)) action(header, TextId::common_back, kBack);
  fixed(header, stage_ == Stage::notice ? TextId::monitor_compare_select :
      recent ? TextId::monitor_compare_recent : kinds ? TextId::monitor_compare_kind : TextId::monitor_compare_items, TextRole::kTitle);
  spacer(header);
  if (!recent && stage_ != Stage::notice && p.recent_count)
    action(header, TextId::monitor_compare_recent, kRecent);
  action(header, TextId::monitor_compare_close, kClose);

  const auto *catalog = context_->data->catalog();
  const auto site_index = catalog ? catalog->find_site(site_id_.data()) : goapi::kMaxSites;
  if (!catalog || site_index >= catalog->site_count || stage_ == Stage::notice) {
    auto *notice = row(panel_, 52);
    if (notice) fixed(notice, TextId::monitor_compare_unavailable);
    return;
  }
  const auto &site = catalog->sites[site_index];
  const auto count = recent ? p.recent_count : kinds ? p.group_count : p.item_count;
  auto *metadata = row(panel_, 24);
  if (metadata) {
    char detail[150]{};
    char category[48]{};
    if (!kinds && !recent) monitor::category_label(locale, p.unit.data(), p.kind, category, sizeof(category));
    char size[36]{};
    const auto arg = i18n::FormatArgument::number("count", static_cast<std::uint32_t>(count));
    i18n::format_to(generated::text(locale, TextId::monitor_compare_count), &arg, 1, size, sizeof(size));
    std::snprintf(detail, sizeof(detail), "%s%s%s%s%s%s / %s", *site.name ? site.name : site.id,
        kinds || recent ? "" : " / ", category, !kinds && !recent && p.unit[0] ? " (" : "", kinds || recent ? "" : p.unit.data(),
        !kinds && !recent && p.unit[0] ? ")" : "", size);
    auto *info = create_label(metadata, theme, {detail, font_->get()}, TextRole::kMuted);
    if (stage_ == Stage::items && p.kind == PointKind::cumulative) {
      if (info) {
        lv_obj_set_style_max_width(info, LV_PCT(75), 0);
        lv_label_set_long_mode(info, LV_LABEL_LONG_DOT);
      }
      spacer(metadata);
      fixed(metadata, TextId::monitor_compare_today_usage, TextRole::kMuted);
    }
  }

  const bool wide = lv_disp_get_hor_res(lv_obj_get_disp(panel_)) >= 1200;
  constexpr std::size_t columns = 3;
  const auto page_size = recent ? kRecentPageSize : items_per_page(kinds, wide);
  auto &page = recent ? p.recent_page : kinds ? p.kind_page : p.page;
  p.pages = std::max<std::size_t>(1, (count + page_size - 1) / page_size);
  page = std::min(page, p.pages - 1);
  const auto first = page * page_size, end = std::min(count, first + page_size);
  const auto *readings = context_->data->readings();
  const auto *values = context_->data->values();
  for (auto index = first; index < end;) {
    if (recent) {
      const auto &entry = p.recent[index];
      auto *tile = create_panel(panel_, theme, PanelRole::card, {LV_PCT(100), kKindHeight, 12, 12,
          LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
      if (!tile) return;
      const auto &sample = catalog->points[entry.points[0]];
      char category[48]{}, title[80]{};
      monitor::category_label(locale, sample.unit, sample.kind, category, sizeof(category));
      std::snprintf(title, sizeof(title), "%u. %s  %s", unsigned(index + 1), category, sample.unit);
      auto *label = create_label(tile, theme, {title, font_->get()}, TextRole::kMuted);
      if (label) {
        lv_obj_set_width(label, LV_PCT(23));
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
      }
      for (std::size_t i = 0; i < entry.count; ++i) {
        const auto &point = catalog->points[entry.points[i]];
        auto *name = create_label(tile, theme, {*point.name ? point.name : point.id, font_->get()}, TextRole::kBody);
        if (!name) continue;
        lv_obj_set_width(name, 0);
        lv_obj_set_flex_grow(name, 1);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
      }
      lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
      require_pointer_release_inside(tile);
      lv_obj_set_user_data(tile, reinterpret_cast<void *>(kReplay + index));
      lv_obj_add_event_cb(tile, on_action, LV_EVENT_CLICKED, this);
      ++index;
      continue;
    }
    auto *line = row(panel_, kinds ? kKindHeight : kItemHeight);
    if (!line) break;
    for (std::size_t column = 0; column < columns; ++column, ++index) {
      auto *tile = create_panel(line, theme, index < end ? PanelRole::card : PanelRole::plain,
          {0, LV_PCT(100), 8, 7, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 1});
      if (!tile) return;
      if (index >= end) continue;
      const auto point_index = kinds ? p.groups[index].point : p.items[index];
      const auto &point = catalog->points[point_index];
      const bool chosen = !kinds && selected_slot(point.id) < compare_count_;
      const bool blocked = kinds ? p.groups[index].count < 2 : !chosen && compare_count_ == kCompareSlots;
      char title[goapi::kNameCapacity + goapi::kUnitCapacity + 4]{};
      if (kinds) {
        char category[48]{};
        monitor::category_label(locale, point.unit, point.kind, category, sizeof(category));
        std::snprintf(title, sizeof(title), "%s%s%s%s", category, *point.unit ? " (" : "",
            point.unit, *point.unit ? ")" : "");
        const bool shared_unit = std::any_of(p.groups.begin(), p.groups.begin() + p.group_count,
            [&](const Group &group) {
              const auto &other = catalog->points[group.point];
              return other.kind != point.kind && std::strcmp(other.unit, point.unit) == 0;
            });
        if (shared_unit) {
          const auto kind = point.kind == PointKind::cumulative ? TextId::monitor_compare_total :
              point.kind == PointKind::state ? TextId::monitor_state : TextId::monitor_detail_average;
          const auto used = std::strlen(title);
          std::snprintf(title + used, sizeof(title) - used, " · %s", generated::text(locale, kind).data());
        }
      } else std::snprintf(title, sizeof(title), "%s", *point.name ? point.name : point.id);
      auto *name = create_label(tile, theme, {title, font_->get()}, TextRole::kBody);
      if (name) {
        lv_obj_set_width(name, 0);
        lv_obj_set_style_max_height(name, 36, 0);
        lv_obj_set_flex_grow(name, 1);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
      }
      char amount[56] = "--";
      if (kinds) {
        const auto arg = i18n::FormatArgument::number("count", p.groups[index].count);
        i18n::format_to(generated::text(locale, TextId::monitor_compare_count), &arg, 1, amount, sizeof(amount));
      } else if (point.kind == PointKind::cumulative
                     ? values && (*values)[point_index].has_usage && (*values)[point_index].today.valid
                     : readings && (*readings)[point_index].valid) {
        format_number(point.kind == PointKind::cumulative ? (*values)[point_index].today.value
                                                         : (*readings)[point_index].value, amount, sizeof(amount));
        const auto used = std::strlen(amount);
        std::snprintf(amount + used, sizeof(amount) - used, "%s%s", *point.unit ? " " : "", point.unit);
      }
      (void)create_label(tile, theme, {amount, font_->get()}, TextRole::kBody);
      if (chosen) {
        lv_obj_set_style_border_width(tile, 2, 0);
        lv_obj_set_style_border_color(tile, theme.accent_color(), 0);
        lv_obj_set_style_bg_color(tile, lv_color_hex(theme.palette().tonal_container), 0);
        (void)create_label(tile, LV_SYMBOL_OK, theme, TextRole::kBody);
      }
      if (blocked) {
        lv_obj_clear_flag(tile, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(tile, lv_color_hex(theme.palette().background), 0);
      }
      else {
        lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
        require_pointer_release_inside(tile);
        lv_obj_set_user_data(tile, reinterpret_cast<void *>(kinds ? kGroup + index : kItem + point_index));
        lv_obj_add_event_cb(tile, on_action, LV_EVENT_CLICKED, this);
      }
    }
  }
  auto *space = row(panel_, 0);
  if (space) lv_obj_set_flex_grow(space, 1);
  auto *footer = row(panel_, 51);
  if (!footer) return;
  if (!kinds && !recent) {
    char selected[64]{};
    const auto arg = i18n::FormatArgument::number("count", static_cast<std::uint32_t>(compare_count_));
    const auto caption = go_text::resolve(locale, TextId::monitor_compare_selected);
    i18n::format_to(caption.text, &arg, 1, selected, sizeof(selected));
    (void)create_label(footer, theme, {selected, caption.font}, TextRole::kBody);
  }
  spacer(footer);
  if (p.pages > 1) {
    auto *prev = action(footer, TextId::monitor_previous, kPrevious);
    if (prev && !page) lv_obj_add_state(prev, LV_STATE_DISABLED);
    char label[24]{};
    std::snprintf(label, sizeof(label), "%u / %u", unsigned(page + 1), unsigned(p.pages));
    (void)create_label(footer, theme, {label, &hmi_go_settings_status_16_regular}, TextRole::kMuted);
    auto *next = action(footer, TextId::monitor_next, kNext);
    if (next && page + 1 == p.pages) lv_obj_add_state(next, LV_STATE_DISABLED);
  }
  if (!kinds && !recent) {
    auto *compare = action(footer, TextId::monitor_compare_open, kCompareOpen, ButtonVariant::kFilled);
    if (compare && compare_count_ < 2) lv_obj_add_state(compare, LV_STATE_DISABLED);
  }
}

}  // namespace hmi::apps::go
