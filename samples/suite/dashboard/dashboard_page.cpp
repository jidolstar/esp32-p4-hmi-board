#include "dashboard_page.hpp"

#include "i18n/catalog.hpp"
#include "hmi/ui/components.hpp"

namespace hmi::samples::suite {

DashboardPage::~DashboardPage() { unmount(); }

void DashboardPage::unmount() {
  if (root_) {
    lv_obj_del(root_);
    root_ = nullptr;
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
  root_ = lv_obj_create(parent);
  lv_obj_remove_style_all(root_);
  theme.apply_surface(root_);
  lv_obj_set_width(root_, lv_pct(100));
  lv_obj_set_flex_grow(root_, 1);
  lv_obj_set_style_pad_all(root_, 20, 0);
  lv_obj_set_style_pad_row(root_, 16, 0);
  lv_obj_set_style_pad_column(root_, 16, 0);
  lv_obj_set_scroll_dir(root_, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(root_, LV_SCROLLBAR_MODE_AUTO);
  // 7인치 Dashboard의 3열 카드 흐름을 유지한다. LVGL Flex의 행 줄바꿈 예제를 참고했다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/examples/layouts/flex/lv_example_flex_2.c
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(root_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  scroll_reuse_.attach(root_);

  for (std::size_t index = 0; index < count; ++index) {
    const PageDescriptor &page = pages[index];
    auto *card = lv_btn_create(root_);
    lv_obj_remove_style_all(card);
    theme.apply_card(card);
    lv_obj_set_size(card, lv_pct(32), LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(card, 172, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(card, 20, 0);
    lv_obj_set_style_pad_row(card, 12, 0);
    lv_obj_add_flag(card, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    // 디스크립터는 생성된 정적 배열에 있고 위젯 수명 동안 읽기만 한다.
    lv_obj_set_user_data(card, const_cast<PageDescriptor *>(&page));
    lv_obj_add_event_cb(card, on_select, LV_EVENT_CLICKED, this);

    auto *title = lv_label_create(card);
    theme.apply_label(title, hmi::ui::TextRole::kTitle);
    hmi::ui::configure_multiline(title, lv_pct(100), LV_SIZE_CONTENT, 5);

    auto *description = lv_label_create(card);
    theme.apply_label(description, hmi::ui::TextRole::kMuted);
    hmi::ui::configure_multiline(description, lv_pct(100), LV_SIZE_CONTENT, 5);
    lv_obj_set_style_min_height(description, 50, 0);

    auto *arrow = lv_label_create(card);
    theme.apply_label(arrow, hmi::ui::TextRole::kAccent);
    lv_obj_set_style_text_font(arrow, &lv_font_montserrat_24, 0);
    lv_label_set_text_static(arrow, LV_SYMBOL_RIGHT);
    lv_obj_set_width(arrow, lv_pct(100));
    lv_obj_set_style_text_align(arrow, LV_TEXT_ALIGN_RIGHT, 0);
  }
  set_locale(locale);
  return true;
}

void DashboardPage::set_locale(hmi::i18n::Locale locale) {
  const auto count = lv_obj_get_child_cnt(root_);
  for (std::uint32_t index = 0; index < count; ++index) {
    auto *card = lv_obj_get_child(root_, index);
    const auto &page = *static_cast<const PageDescriptor *>(lv_obj_get_user_data(card));
    suite_text::label(lv_obj_get_child(card, 0), locale,
                      generated::text_id(page.dashboard_title_key));
    suite_text::label(lv_obj_get_child(card, 1), locale,
                      generated::text_id(page.description_key));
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
