#include "pages/display_data/display_data_page.hpp"

#include <cstdio>

#include "generated/fixed_fonts.hpp"
#include "generated/user_font_manifest.hpp"
#include "generated/fonts/embedded_user_fonts.h"
#include "hmi/i18n/format.hpp"
#include "hmi/ui/components.hpp"
#include "monitor/point_category.hpp"
#include "monitor_status.hpp"

namespace hmi::apps::go {
namespace {

using hmi::goapi::Catalog;
using hmi::goapi::FetchState;
using hmi::goapi::GoDataService;
using hmi::i18n::FormatArgument;
using TextId = generated::TextId;

constexpr std::uint32_t kTimerPeriodMs = 200U;
// 왼쪽 사이트 목록 폭이다. 내용 영역 908 px = 사이트 300 + 간격 12 + 측정 항목 596.
constexpr lv_coord_t kSitePanelWidth = 300;
constexpr lv_coord_t kNameLineSpacing = 5;
constexpr lv_coord_t kNameMetaGap = 3;

void apply_fixed_font(lv_obj_t *label, TextId id) noexcept {
  if (label != nullptr) {
    lv_obj_set_style_text_font(
        label, generated::fixed_font(generated::typography(id)), 0);
  }
}

void set_formatted(lv_obj_t *label, hmi::i18n::Locale locale, TextId id,
                   const FormatArgument *arguments, std::size_t count) noexcept {
  if (label == nullptr) {
    return;
  }
  char text[160]{};
  if (hmi::i18n::format_to(generated::text(locale, id), arguments, count, text,
                           sizeof(text))
          .status != hmi::i18n::FormatStatus::ok) {
    text[0] = '\0';
  }
  lv_label_set_text(label, text);
}

std::size_t page_count(std::size_t total) noexcept {
  return total == 0U ? 1U
                     : (total + DisplayDataPage::kPointsPerPage - 1U) /
                           DisplayDataPage::kPointsPerPage;
}

}  // namespace

DisplayDataPage::~DisplayDataPage() { destroy(); }

bool DisplayDataPage::create(lv_obj_t *parent, const DevicePageContext &context) {
  if (parent == nullptr || root_ != nullptr || context.theme == nullptr ||
      !context.theme->initialized()) {
    return false;
  }
  context_ = context;
  root_ = lv_obj_create(parent);
  if (root_ == nullptr) {
    destroy();
    return false;
  }
  configure_settings_body(root_, *context_.theme);
  content_ = create_box(root_, LV_FLEX_FLOW_ROW);
  if (content_ == nullptr) {
    destroy();
    return false;
  }
  lv_obj_set_width(content_, LV_PCT(100));
  lv_obj_set_flex_grow(content_, 1);
  lv_obj_set_style_pad_column(content_, 12, 0);
  load_user_font();

  wifi_online_ = wifi_connected(context_.wifi);
  timer_ = lv_timer_create(&DisplayDataPage::handle_timer, kTimerPeriodMs, this);
  if (timer_ == nullptr) {
    destroy();
    return false;
  }
  render();
  return true;
}

void DisplayDataPage::load_user_font() noexcept {
  fonts_ready_ = false;
  if (!fonts_.initialize(generated::kUserFontManifest, {nullptr,
      [](void *, const char *path, std::uint32_t bytes, std::uint32_t crc) noexcept {
        return hmi::ui::load_embedded_font(
            {hmi_go_embedded_user_fonts, HMI_GO_EMBEDDED_USER_FONTS_COUNT}, path, bytes, crc);
      }, [](void *, lv_font_t *font) noexcept { lv_font_free(font); }})) return;
  fonts_ready_ = fonts_.resolve(0xAC00U).status == hmi::ui::FontResolveStatus::ok;
}

lv_obj_t *DisplayDataPage::create_text(lv_obj_t *parent, TextId id,
                                       hmi::ui::TextRole role) noexcept {
  lv_obj_t *label = hmi::ui::create_label(
      parent, generated::text(context_.locale, id).data(), *context_.theme, role);
  apply_fixed_font(label, id);
  return label;
}

lv_obj_t *DisplayDataPage::create_button(lv_obj_t *parent, TextId id,
                                         hmi::ui::ButtonVariant variant) noexcept {
  lv_obj_t *button = hmi::ui::create_button(
      parent, generated::text(context_.locale, id).data(), *context_.theme, variant,
      &DisplayDataPage::handle_event, this);
  if (button != nullptr) {
    apply_fixed_font(lv_obj_get_child(button, 0), id);
    lv_obj_set_height(button, 44);
  }
  return button;
}

lv_obj_t *DisplayDataPage::create_box(lv_obj_t *parent, lv_flex_flow_t flow) noexcept {
  if (parent == nullptr) {
    return nullptr;
  }
  lv_obj_t *box = lv_obj_create(parent);
  if (box == nullptr) {
    return nullptr;
  }
  context_.theme->apply_transparent(box);
  lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_pad_all(box, 0, 0);
  lv_obj_set_flex_flow(box, flow);
  return box;
}

lv_obj_t *DisplayDataPage::create_switch(lv_obj_t *parent, bool checked,
                                         bool clickable) noexcept {
  lv_obj_t *toggle = lv_switch_create(parent);
  if (toggle == nullptr) {
    return nullptr;
  }
  lv_obj_remove_style_all(toggle);
  lv_obj_set_size(toggle, 60, 32);
  lv_obj_set_style_bg_opa(toggle, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(toggle, lv_color_hex(0x748293), LV_PART_MAIN);
  lv_obj_set_style_bg_color(toggle, context_.theme->accent_color(), LV_STATE_CHECKED);
  lv_obj_set_style_radius(toggle, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(toggle, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_bg_color(toggle, lv_color_white(), LV_PART_KNOB);
  lv_obj_set_style_radius(toggle, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_pad_all(toggle, -4, LV_PART_KNOB);
  if (checked) {
    lv_obj_add_state(toggle, LV_STATE_CHECKED);
  }
  if (!clickable) {
    // 측정 항목 스위치는 표시만 한다. 카드 전체를 눌러 바꾸므로 입력은 카드가 받는다.
    lv_obj_clear_flag(toggle, LV_OBJ_FLAG_CLICKABLE);
  } else {
    hmi::ui::require_pointer_release_inside(toggle);
  }
  return toggle;
}

bool DisplayDataPage::create_name(lv_obj_t *parent, const char *name, const char *fallback,
                                  bool wraps) noexcept {
  const bool use_name = fonts_ready_ && name[0] != '\0';
  lv_obj_t *label = hmi::ui::create_label(parent, use_name ? name : fallback,
                                          *context_.theme, hmi::ui::TextRole::kBody);
  if (label == nullptr) {
    return false;
  }
  if (use_name) lv_obj_set_style_text_font(label, name_font_.get(), 0);
  else apply_fixed_font(label, TextId::display_data_summary);
  const auto line_height = lv_font_get_line_height(lv_obj_get_style_text_font(label, LV_PART_MAIN));
  // 한 줄 이름은 보조 문구를 밀지 않고, 긴 포인트명은 최대 두 줄까지 펼친다.
  lv_obj_set_style_text_line_space(label, kNameLineSpacing, 0);
  lv_obj_set_style_max_height(label, wraps ? 2 * line_height + kNameLineSpacing : line_height, 0);
  lv_obj_set_size(label, LV_PCT(100), LV_SIZE_CONTENT);
  lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
  lv_obj_add_flag(label, LV_OBJ_FLAG_EVENT_BUBBLE);
  return true;
}

const Catalog *DisplayDataPage::catalog() const noexcept {
  const GoDataService *service = context_.go_data;
  if (service == nullptr || !service->catalog_status().has_data) {
    return nullptr;
  }
  return service->catalog();
}

bool DisplayDataPage::site_shown(std::size_t site) const noexcept {
  const Catalog *data = catalog();
  return data != nullptr && site < data->site_count &&
         (context_.site_visibility == nullptr ||
          !context_.site_visibility->hidden(data->sites[site].id));
}

std::uint32_t DisplayDataPage::shown_points(std::size_t site) const noexcept {
  const Catalog *data = catalog();
  if (data == nullptr || site >= data->site_count) {
    return 0U;
  }
  const hmi::goapi::Site &value = data->sites[site];
  std::uint32_t shown = 0U;
  for (std::size_t offset = 0U; offset < value.point_count; ++offset) {
    if (!context_.point_visibility->hidden(data->points[value.first_point + offset].id)) {
      ++shown;
    }
  }
  return shown;
}

void DisplayDataPage::render() noexcept {
  render_pending_ = false;
  if (content_ == nullptr) {
    return;
  }
  lv_obj_clean(content_);
  show_all_ = hide_all_ = page_prev_ = page_next_ = nullptr;
  summary_label_ = status_label_ = points_box_ = nullptr;
  site_rows_.fill(nullptr);
  site_switches_.fill(nullptr);
  site_counts_.fill(nullptr);
  cards_.fill(nullptr);
  switches_.fill(nullptr);

  const GoDataService *service = context_.go_data;
  connection_status_ = wifi_online_ ? connection_status(service) : TextId::monitor_status_offline;
  if (service != nullptr) {
    rendered_catalog_revision_ = service->catalog_status().revision;
  }
  if (!wifi_online_) {
    auto *notice = hmi::ui::create_panel(content_, *context_.theme, hmi::ui::PanelRole::card,
        {LV_PCT(100), LV_SIZE_CONTENT, 20, 12});
    if (!notice) return;
    auto *message = hmi::ui::create_paragraph(notice, *context_.theme, hmi::ui::TextRole::kBody);
    if (message)
      hmi::ui::set_fixed_label(message, go_text::resolve(context_.locale, TextId::setup_wifi_required));
    if (context_.open_wifi)
      (void)hmi::ui::create_action(notice, *context_.theme,
          go_text::resolve(context_.locale, TextId::home_setup_open_wifi), hmi::ui::ButtonVariant::kFilled,
          [](lv_event_t *event) {
            const auto &page = *static_cast<DisplayDataPage *>(lv_event_get_user_data(event));
            page.context_.open_wifi(page.context_.app);
          }, this);
    return;
  }
  if (service == nullptr || context_.point_visibility == nullptr ||
      context_.site_visibility == nullptr) {
    build_message(content_, TextId::display_data_unavailable);
    return;
  }
  if (connection_status_ == TextId::monitor_status_setup) {
    build_message(content_, TextId::display_data_not_configured);
    return;
  }
  if (connection_status_ == TextId::monitor_status_auth) {
    build_message(content_, TextId::home_setup_auth);
    return;
  }
  if (connection_status_ != TextId::monitor_status_ready) {
    build_message(content_, connection_status_);
    return;
  }
  const Catalog *data = catalog();
  if (data == nullptr) {
    build_message(content_, service->catalog_status().state == FetchState::failed
                                ? TextId::display_data_failed
                                : TextId::display_data_loading);
    return;
  }
  if (data->site_count == 0U) {
    build_message(content_, TextId::display_data_empty);
    return;
  }
  if (site_ >= data->site_count) {
    site_ = 0U;
  }
  if (!build_sites(content_, *data) || !build_points(content_, *data)) {
    return;
  }
  refresh_counts();
  refresh_status();
}

bool DisplayDataPage::build_message(lv_obj_t *parent, TextId id) noexcept {
  lv_obj_t *label = create_text(parent, id, hmi::ui::TextRole::kMuted);
  if (label == nullptr) {
    return false;
  }
  lv_obj_set_width(label, LV_PCT(100));
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_top(label, 80, 0);
  return true;
}

bool DisplayDataPage::build_sites(lv_obj_t *parent, const Catalog &data) noexcept {
  lv_obj_t *panel = lv_obj_create(parent);
  if (panel == nullptr) {
    return false;
  }
  context_.theme->apply_surface(panel);
  lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(panel, kSitePanelWidth, LV_PCT(100));
  lv_obj_set_style_pad_all(panel, 12, 0);
  lv_obj_set_style_pad_row(panel, 8, 0);
  lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
  if (create_text(panel, TextId::display_data_sites_title, hmi::ui::TextRole::kTitle) ==
      nullptr) {
    return false;
  }
  lv_obj_t *list = create_box(panel, LV_FLEX_FLOW_COLUMN);
  if (list == nullptr) {
    return false;
  }
  lv_obj_set_width(list, LV_PCT(100));
  lv_obj_set_flex_grow(list, 1);
  lv_obj_set_style_pad_row(list, 8, 0);
  // API 키에 따라 사이트가 많을 수 있어 목록만 세로로 넘긴다.
  lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);

  for (std::size_t index = 0U; index < data.site_count && index < kMaxSiteRows; ++index) {
    const hmi::goapi::Site &site = data.sites[index];
    lv_obj_t *row = lv_obj_create(list);
    if (row == nullptr) {
      return false;
    }
    context_.theme->apply_list_item(row);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(row, LV_PCT(100), 68);
    lv_obj_set_style_pad_hor(row, 10, 0);
    lv_obj_set_style_pad_ver(row, 6, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    hmi::ui::require_pointer_release_inside(row);
    lv_obj_add_event_cb(row, &DisplayDataPage::handle_event, LV_EVENT_SHORT_CLICKED, this);
    if (index == site_) {
      // 오른쪽에 열린 사이트는 강조 테두리로 표시한다.
      lv_obj_set_style_border_width(row, 2, 0);
      lv_obj_set_style_border_color(row, context_.theme->accent_color(), 0);
    }
    lv_obj_t *texts = create_box(row, LV_FLEX_FLOW_COLUMN);
    if (texts == nullptr) {
      return false;
    }
    lv_obj_set_height(texts, LV_SIZE_CONTENT);
    lv_obj_set_width(texts, 0);
    lv_obj_set_flex_grow(texts, 1);
    lv_obj_set_style_pad_row(texts, kNameMetaGap, 0);
    char fallback[32]{};
    std::snprintf(fallback, sizeof(fallback), "%s", site.id);
    if (!create_name(texts, site.name, fallback)) {
      return false;
    }
    site_counts_[index] = create_text(texts, TextId::display_data_site_meta,
                                      hmi::ui::TextRole::kMuted);
    auto *divider = create_box(row, LV_FLEX_FLOW_COLUMN);
    if (!divider) return false;
    lv_obj_set_size(divider, 1, 38);
    lv_obj_set_style_bg_color(divider, lv_color_hex(context_.theme->palette().border), 0);
    lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, 0);
    lv_obj_t *toggle = create_switch(row, site_shown(index), true);
    if (site_counts_[index] == nullptr || toggle == nullptr) {
      return false;
    }
    lv_obj_add_flag(site_counts_[index], LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_user_data(toggle, reinterpret_cast<void *>(index));
    lv_obj_add_event_cb(toggle, &DisplayDataPage::handle_site_switch,
                        LV_EVENT_VALUE_CHANGED, this);
    site_rows_[index] = row;
    site_switches_[index] = toggle;
  }
  return true;
}

bool DisplayDataPage::build_points(lv_obj_t *parent, const Catalog &data) noexcept {
  const hmi::goapi::Site &site = data.sites[site_];
  const std::size_t pages = page_count(site.point_count);
  if (page_ >= pages) {
    page_ = static_cast<std::uint16_t>(pages - 1U);
  }
  lv_obj_t *right = create_box(parent, LV_FLEX_FLOW_COLUMN);
  if (right == nullptr) {
    return false;
  }
  lv_obj_set_height(right, LV_PCT(100));
  lv_obj_set_width(right, 0);
  lv_obj_set_flex_grow(right, 1);
  lv_obj_set_style_pad_row(right, 8, 0);

  // 1행: 사이트 이름 / 표시 n / 전체 m ........ [모두 표시] [모두 숨김]
  lv_obj_t *toolbar = create_box(right, LV_FLEX_FLOW_ROW);
  if (toolbar == nullptr) {
    return false;
  }
  lv_obj_set_size(toolbar, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_column(toolbar, 10, 0);
  lv_obj_set_flex_align(toolbar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_t *title = create_box(toolbar, LV_FLEX_FLOW_COLUMN);
  if (title == nullptr) {
    return false;
  }
  lv_obj_set_height(title, LV_SIZE_CONTENT);
  lv_obj_set_width(title, 0);
  lv_obj_set_flex_grow(title, 1);
  lv_obj_set_style_pad_row(title, kNameMetaGap, 0);
  char fallback[32]{};
  std::snprintf(fallback, sizeof(fallback), "%s", site.id);
  if (!create_name(title, site.name, fallback)) {
    return false;
  }
  summary_label_ = create_text(title, TextId::display_data_summary, hmi::ui::TextRole::kMuted);
  show_all_ = create_button(toolbar, TextId::display_data_show_all,
                            hmi::ui::ButtonVariant::kSecondary);
  hide_all_ = create_button(toolbar, TextId::display_data_hide_all,
                            hmi::ui::ButtonVariant::kSecondary);
  status_label_ = create_text(right, TextId::display_data_hint, hmi::ui::TextRole::kMuted);
  points_box_ = create_box(right, LV_FLEX_FLOW_COLUMN);
  if (summary_label_ == nullptr || show_all_ == nullptr || hide_all_ == nullptr ||
      status_label_ == nullptr || points_box_ == nullptr) {
    return false;
  }
  lv_obj_set_width(points_box_, LV_PCT(100));
  lv_obj_set_flex_grow(points_box_, 1);
  lv_obj_set_style_pad_row(points_box_, 8, 0);
  if (site.point_count == 0U) {
    return build_message(points_box_, TextId::display_data_empty);
  }

  // 2열 5행 측정 항목 카드 [이름 / 항목 이름 ....... 스위치]
  const std::size_t first = static_cast<std::size_t>(page_) * kPointsPerPage;
  for (std::size_t row = 0U; row < kRows; ++row) {
    lv_obj_t *line = create_box(points_box_, LV_FLEX_FLOW_ROW);
    if (line == nullptr) {
      return false;
    }
    lv_obj_set_width(line, LV_PCT(100));
    lv_obj_set_flex_grow(line, 1);
    lv_obj_set_style_pad_column(line, 10, 0);
    for (std::size_t column = 0U; column < kColumns; ++column) {
      const std::size_t slot = row * kColumns + column;
      lv_obj_t *card = lv_obj_create(line);
      if (card == nullptr) {
        return false;
      }
      context_.theme->apply_card(card);
      lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_set_height(card, LV_PCT(100));
      lv_obj_set_width(card, 0);
      lv_obj_set_flex_grow(card, 1);
      lv_obj_set_style_pad_hor(card, 12, 0);
      lv_obj_set_style_pad_ver(card, 2, 0);
      lv_obj_set_style_pad_column(card, 8, 0);
      lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
      lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                            LV_FLEX_ALIGN_CENTER);
      const std::size_t offset = first + slot;
      if (offset >= site.point_count) {
        // 빈 칸도 같은 크기로 두어 카드 폭을 맞춘다.
        lv_obj_set_style_opa(card, LV_OPA_TRANSP, 0);
        continue;
      }
      const std::uint16_t point_index =
          static_cast<std::uint16_t>(site.first_point + offset);
      const hmi::goapi::Point &point = data.points[point_index];
      cards_[slot] = card;
      card_points_[slot] = point_index;
      lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
      hmi::ui::require_pointer_release_inside(card);
      lv_obj_add_event_cb(card, &DisplayDataPage::handle_event, LV_EVENT_SHORT_CLICKED,
                          this);
      lv_obj_t *texts = create_box(card, LV_FLEX_FLOW_COLUMN);
      if (texts == nullptr) {
        return false;
      }
      lv_obj_set_height(texts, LV_SIZE_CONTENT);
      lv_obj_set_width(texts, 0);
      lv_obj_set_flex_grow(texts, 1);
      lv_obj_set_style_pad_row(texts, kNameMetaGap, 0);
      char name_fallback[48]{};
      std::snprintf(name_fallback, sizeof(name_fallback), "%s", point.id);
      if (!create_name(texts, point.name, name_fallback, true)) {
        return false;
      }
      // 장치 번호·종류 대신 항목 이름(습도·온도·유량·스위치 등)만 보인다.
      char category[32]{};
      monitor::category_label(context_.locale, point.unit, point.kind, category,
                              sizeof(category));
      lv_obj_t *meta = hmi::ui::create_label(texts, category, *context_.theme,
                                             hmi::ui::TextRole::kMuted);
      lv_obj_t *toggle =
          create_switch(card, !context_.point_visibility->hidden(point.id), false);
      if (meta == nullptr || toggle == nullptr) {
        return false;
      }
      apply_fixed_font(meta, monitor::kCategoryFontText);
      lv_obj_add_flag(meta, LV_OBJ_FLAG_EVENT_BUBBLE);
      switches_[slot] = toggle;
      style_card(slot, !context_.point_visibility->hidden(point.id));
    }
  }

  if (pages > 1U) {
    lv_obj_t *pager = create_box(right, LV_FLEX_FLOW_ROW);
    if (pager == nullptr) {
      return false;
    }
    lv_obj_set_size(pager, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(pager, 12, 0);
    lv_obj_set_flex_align(pager, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    page_prev_ = create_button(pager, TextId::display_data_prev,
                               hmi::ui::ButtonVariant::kSecondary);
    lv_obj_t *page_label = create_text(pager, TextId::display_data_page,
                                       hmi::ui::TextRole::kMuted);
    page_next_ = create_button(pager, TextId::display_data_next,
                               hmi::ui::ButtonVariant::kSecondary);
    if (page_prev_ == nullptr || page_label == nullptr || page_next_ == nullptr) {
      return false;
    }
    const std::array<FormatArgument, 2U> arguments = {
        FormatArgument::number("page", static_cast<std::uint32_t>(page_ + 1U)),
        FormatArgument::number("pages", static_cast<std::uint32_t>(pages))};
    set_formatted(page_label, context_.locale, TextId::display_data_page,
                  arguments.data(), arguments.size());
    if (page_ == 0U) {
      lv_obj_add_state(page_prev_, LV_STATE_DISABLED);
    }
    if (page_ + 1U >= pages) {
      lv_obj_add_state(page_next_, LV_STATE_DISABLED);
    }
  }
  return true;
}

void DisplayDataPage::style_card(std::size_t slot, bool shown) noexcept {
  if (slot >= cards_.size() || cards_[slot] == nullptr || switches_[slot] == nullptr) {
    return;
  }
  if (shown) {
    lv_obj_add_state(switches_[slot], LV_STATE_CHECKED);
  } else {
    lv_obj_clear_state(switches_[slot], LV_STATE_CHECKED);
  }
  // 숨긴 항목은 흐리게 보여 표시 중인 항목과 구분한다.
  lv_obj_set_style_opa(cards_[slot], shown ? LV_OPA_COVER : LV_OPA_60, 0);
}

void DisplayDataPage::refresh_counts() noexcept {
  const Catalog *data = catalog();
  if (data == nullptr) {
    return;
  }
  for (std::size_t index = 0U; index < data->site_count && index < kMaxSiteRows; ++index) {
    const std::array<FormatArgument, 2U> arguments = {
        FormatArgument::number("shown", shown_points(index)),
        FormatArgument::number("total", data->sites[index].point_count)};
    set_formatted(site_counts_[index], context_.locale, TextId::display_data_site_meta,
                  arguments.data(), arguments.size());
  }
  if (site_ < data->site_count) {
    const std::array<FormatArgument, 2U> arguments = {
        FormatArgument::number("shown", shown_points(site_)),
        FormatArgument::number("total", data->sites[site_].point_count)};
    set_formatted(summary_label_, context_.locale, TextId::display_data_summary,
                  arguments.data(), arguments.size());
  }
}

void DisplayDataPage::refresh_status() noexcept {
  if (status_label_ == nullptr) {
    return;
  }
  const bool shown = site_shown(site_);
  TextId id = TextId::display_data_hint;
  lv_color_t color = lv_color_hex(context_.theme->palette().muted);
  if (save_state_ == SaveState::kFailed) {
    id = TextId::display_data_save_failed;
    color = lv_color_hex(context_.theme->palette().error);
  } else if (!shown) {
    // 사이트를 끄면 측정 항목 선택과 관계없이 모니터링에 보이지 않는다.
    id = TextId::display_data_site_hidden;
    color = lv_color_hex(0x946027);
  } else if (save_state_ == SaveState::kSaved) {
    id = TextId::display_data_saved;
    color = context_.theme->accent_color();
  }
  lv_label_set_text(status_label_, generated::text(context_.locale, id).data());
  apply_fixed_font(status_label_, id);
  lv_obj_set_style_text_color(status_label_, color, 0);
  if (points_box_ != nullptr) {
    lv_obj_set_style_opa(points_box_, shown ? LV_OPA_COVER : LV_OPA_50, 0);
  }
}

void DisplayDataPage::save_points() noexcept {
  const Catalog *data = catalog();
  // 저장하지 못해도 메모리 선택은 이미 바뀌었으므로 모니터링 화면에는 바로 반영된다.
  save_state_ = data != nullptr &&
                        context_.point_visibility->save_points(context_.text_settings, *data)
                    ? SaveState::kSaved
                    : SaveState::kFailed;
}

void DisplayDataPage::save_sites() noexcept {
  const Catalog *data = catalog();
  save_state_ = data != nullptr &&
                        context_.site_visibility->save_sites(context_.text_settings, *data)
                    ? SaveState::kSaved
                    : SaveState::kFailed;
}

void DisplayDataPage::toggle_point(std::size_t slot) noexcept {
  if (!wifi_connected(context_.wifi) || connection_status(context_.go_data) != TextId::monitor_status_ready) return;
  const Catalog *data = catalog();
  if (data == nullptr || slot >= cards_.size() || cards_[slot] == nullptr) {
    return;
  }
  const hmi::goapi::Point &point = data->points[card_points_[slot]];
  const bool hide = !context_.point_visibility->hidden(point.id);
  if (!context_.point_visibility->set_hidden(point.id, hide)) {
    save_state_ = SaveState::kFailed;
  } else {
    style_card(slot, !hide);
    save_points();
  }
  refresh_counts();
  refresh_status();
}

void DisplayDataPage::toggle_site(std::size_t row, bool shown) noexcept {
  if (!wifi_connected(context_.wifi) || connection_status(context_.go_data) != TextId::monitor_status_ready) return;
  const Catalog *data = catalog();
  if (data == nullptr || row >= data->site_count) {
    return;
  }
  if (!context_.site_visibility->set_hidden(data->sites[row].id, !shown)) {
    save_state_ = SaveState::kFailed;
  } else {
    save_sites();
  }
  refresh_status();
}

void DisplayDataPage::set_site_points_hidden(bool hidden) noexcept {
  if (!wifi_connected(context_.wifi) || connection_status(context_.go_data) != TextId::monitor_status_ready) return;
  const Catalog *data = catalog();
  if (data == nullptr || site_ >= data->site_count) {
    return;
  }
  const hmi::goapi::Site &site = data->sites[site_];
  bool ok = true;
  for (std::size_t offset = 0U; offset < site.point_count; ++offset) {
    ok = context_.point_visibility->set_hidden(data->points[site.first_point + offset].id,
                                               hidden) &&
         ok;
  }
  for (std::size_t slot = 0U; slot < cards_.size(); ++slot) {
    if (cards_[slot] != nullptr) {
      style_card(slot, !context_.point_visibility->hidden(data->points[card_points_[slot]].id));
    }
  }
  if (ok) {
    save_points();
  } else {
    save_state_ = SaveState::kFailed;
  }
  refresh_counts();
  refresh_status();
}

void DisplayDataPage::handle_site_switch(lv_event_t *event) {
  auto *self = static_cast<DisplayDataPage *>(lv_event_get_user_data(event));
  lv_obj_t *target = lv_event_get_current_target(event);
  if (self == nullptr || target == nullptr) {
    return;
  }
  const auto row = reinterpret_cast<std::size_t>(lv_obj_get_user_data(target));
  self->toggle_site(row, lv_obj_has_state(target, LV_STATE_CHECKED));
}

void DisplayDataPage::handle_event(lv_event_t *event) {
  if (event == nullptr || lv_event_get_code(event) != LV_EVENT_SHORT_CLICKED) {
    return;
  }
  auto *self = static_cast<DisplayDataPage *>(lv_event_get_user_data(event));
  if (self == nullptr) {
    return;
  }
  lv_obj_t *target = lv_event_get_current_target(event);
  if (target == self->show_all_ || target == self->hide_all_) {
    self->set_site_points_hidden(target == self->hide_all_);
    return;
  }
  if (target == self->page_prev_ && self->page_ > 0U) {
    --self->page_;
    self->render_pending_ = true;
    return;
  }
  if (target == self->page_next_) {
    ++self->page_;
    self->render_pending_ = true;
    return;
  }
  for (std::size_t row = 0U; row < self->site_rows_.size(); ++row) {
    if (target == self->site_rows_[row]) {
      if (self->site_ != row) {
        self->site_ = static_cast<std::uint16_t>(row);
        self->page_ = 0U;
        self->render_pending_ = true;
      }
      return;
    }
  }
  for (std::size_t slot = 0U; slot < self->cards_.size(); ++slot) {
    if (target == self->cards_[slot]) {
      self->toggle_point(slot);
      return;
    }
  }
}

void DisplayDataPage::handle_timer(lv_timer_t *timer) noexcept {
  auto *self = timer == nullptr ? nullptr : static_cast<DisplayDataPage *>(timer->user_data);
  if (self == nullptr) {
    return;
  }
  const bool online = wifi_connected(self->context_.wifi);
  if (online != self->wifi_online_) {
    self->wifi_online_ = online;
    self->render_pending_ = true;
  }
  const GoDataService *service = self->context_.go_data;
  const auto status = online ? connection_status(service) : TextId::monitor_status_offline;
  if (status != self->connection_status_) self->render_pending_ = true;
  if (service != nullptr &&
      service->catalog_status().revision != self->rendered_catalog_revision_) {
    self->render_pending_ = true;
  }
  if (self->render_pending_) {
    self->render();
  }
}

void DisplayDataPage::destroy() noexcept {
  if (timer_ != nullptr) {
    lv_timer_del(timer_);
  }
  timer_ = nullptr;
  if (root_ != nullptr) {
    lv_obj_del(root_);
  }
  // 이름 label이 쓰는 글꼴은 widget을 모두 지운 뒤에 해제한다.
  root_ = nullptr;
  content_ = nullptr;
  show_all_ = hide_all_ = page_prev_ = page_next_ = nullptr;
  summary_label_ = status_label_ = points_box_ = nullptr;
  site_rows_.fill(nullptr);
  site_switches_.fill(nullptr);
  site_counts_.fill(nullptr);
  cards_.fill(nullptr);
  switches_.fill(nullptr);
  fonts_.reset();
  fonts_ready_ = false;
  render_pending_ = false;
}

}  // namespace hmi::apps::go
