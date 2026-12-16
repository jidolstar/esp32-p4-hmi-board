#include "dashboard_page.hpp"

#include <string_view>

#include "i18n/catalog.hpp"
#include "hmi/ui/components.hpp"
#include "hmi/ui/layout.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;
constexpr TextId kSectionTitles[] = {TextId::dashboard_section_demos, TextId::dashboard_section_settings};
constexpr const char *kSectionIcons[] = {LV_SYMBOL_PLAY, LV_SYMBOL_SETTINGS};

const char *page_icon(std::string_view id) noexcept {
  constexpr struct {
    std::string_view id;
    const char *symbol;
  } icons[] = {
      {"basic", LV_SYMBOL_PLUS}, {"ui-basics", LV_SYMBOL_LIST}, {"text-input", LV_SYMBOL_KEYBOARD},
      {"mqtt-data", LV_SYMBOL_UPLOAD}, {"wav-sounds", LV_SYMBOL_AUDIO}, {"camera-gallery", LV_SYMBOL_IMAGE},
      {"wifi", LV_SYMBOL_WIFI}, {"wifi-ap-web", LV_SYMBOL_WIFI}, {"display-audio", LV_SYMBOL_VIDEO},
      {"power-saving", LV_SYMBOL_POWER}, {"sd-storage", LV_SYMBOL_SD_CARD},
      {"date-time", LV_SYMBOL_BELL}, {"interfaces-info", LV_SYMBOL_USB},
  };
  for (const auto &icon : icons) {
    if (id == icon.id) return icon.symbol;
  }
  return LV_SYMBOL_FILE;
}

}  // namespace

DashboardPage::~DashboardPage() { unmount(); }

void DashboardPage::unmount() {
  if (root_) {
    lv_obj_del(root_);
    root_ = nullptr;
    sections_ = {};
  }
}

bool DashboardPage::mount(lv_obj_t *parent, hmi::i18n::Locale locale,
                          hmi::ui::UiTheme &theme, const PageDescriptor *pages,
                          std::size_t count, Select select, void *context) {
  for (std::size_t index = 0; index < count; ++index) {
    if (generated::text(locale, pages[index].dashboard_title_key).empty() ||
        generated::text(locale, pages[index].title_key).empty() ||
        generated::text(locale, pages[index].description_key).empty()) {
      return false;
    }
  }

  select_ = select;
  context_ = context;
  using namespace hmi::ui;
  PanelLayout viewport{lv_pct(100), 0, 0, 18, LV_FLEX_FLOW_ROW};
  viewport.grow = 1;
  viewport.scroll = true;
  root_ = create_panel(parent, theme, PanelRole::plain, viewport);
  if (!root_) return false;
  scroll_reuse_.attach(root_);

  PanelLayout column_layout{0, LV_SIZE_CONTENT, 0, 5};
  column_layout.grow = 1;
  for (std::size_t index = 0; index < sections_.size(); ++index) {
    auto &section = sections_[index];
    section.column = create_panel(root_, theme, PanelRole::plain, column_layout);
    section.heading = create_section_heading(section.column, theme, kSectionIcons[index]);
    if (!section.heading) {
      unmount();
      return false;
    }
  }

  for (std::size_t index = 0; index < count; ++index) {
    const auto &page = pages[index];
    auto *column = sections_[page.section == PageSection::kSettings ? 1 : 0].column;
    auto *row = create_navigation_row(column, theme, page_icon(page.id), on_select, this);
    if (!row) {
      unmount();
      return false;
    }
    // 생성된 디스크립터 배열은 탐색 행보다 오래 유지된다.
    lv_obj_set_user_data(row, const_cast<PageDescriptor *>(&page));
  }
  set_locale(locale);
  return true;
}

void DashboardPage::set_locale(hmi::i18n::Locale locale) {
  if (!root_) return;
  for (std::size_t index = 0; index < sections_.size(); ++index) {
    const auto &section = sections_[index];
    suite_text::label(section.heading, locale, kSectionTitles[index]);
    const auto child_count = lv_obj_get_child_cnt(section.column);
    for (std::uint32_t child = 1; child < child_count; ++child) {
      auto *row = lv_obj_get_child(section.column, child);
      const auto &page = *static_cast<const PageDescriptor *>(lv_obj_get_user_data(row));
      hmi::ui::set_navigation_row_text(row,
          suite_text::resolve(locale, generated::text_id(page.dashboard_title_key)),
          suite_text::resolve(locale, generated::text_id(page.description_key)));
    }
  }
}

void DashboardPage::set_visible(bool visible) {
  if (visible) {
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
  }
}

void DashboardPage::on_select(lv_event_t *event) {
  auto &dashboard = *static_cast<DashboardPage *>(lv_event_get_user_data(event));
  const auto &page = *static_cast<const PageDescriptor *>(
      lv_obj_get_user_data(lv_event_get_current_target(event)));
  dashboard.select_(dashboard.context_, page);
}

}  // namespace hmi::samples::suite
