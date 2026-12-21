#include "appearance_page.hpp"

#include "hmi/ui/layout.hpp"

namespace hmi::apps::go {

bool AppearancePage::mount(lv_obj_t *parent, const PageContext &context) {
  using namespace hmi::ui;
  using generated::TextId;
  context_.emplace(context);
  auto &theme = context.theme;
  auto *panel = create_panel(parent, theme, PanelRole::card, {LV_PCT(100), LV_SIZE_CONTENT, 18, 10});
  if (!panel ||
      !labels_.add(create_label(panel, "", theme, TextRole::kTitle), TextId::settings_appearance) ||
      !labels_.add(create_label(panel, "", theme, TextRole::kBody), TextId::settings_theme))
    return false;
  const PanelLayout row{LV_PCT(100), LV_SIZE_CONTENT, 0, 8, LV_FLEX_FLOW_ROW};
  auto *theme_choices = create_panel(panel, theme, PanelRole::plain, row);
  if (!labels_.add(create_label(panel, "", theme, TextRole::kBody), TextId::settings_language))
    return false;
  auto *locale_choices = create_panel(panel, theme, PanelRole::plain, row);
  if (!theme_choices || !locale_choices ||
      !create_choice(theme_choices, light_, TextId::settings_light, on_theme) ||
      !create_choice(theme_choices, dark_, TextId::settings_dark, on_theme) ||
      !create_choice(locale_choices, english_, TextId::settings_english, on_locale) ||
      !create_choice(locale_choices, korean_, TextId::settings_korean, on_locale)) {
    return false;
  }
  if (!labels_.add(create_paragraph(panel, theme, TextRole::kMuted), TextId::settings_description))
    return false;
  set_locale(context.locale);
  theme_changed();
  return true;
}

bool AppearancePage::create_choice(lv_obj_t *row, Choice &choice, generated::TextId id,
                                   lv_event_cb_t handler) {
  auto &theme = context_->theme;
  choice.action = ui::create_action(row, theme, {""}, ui::ButtonVariant::kOutlined, handler, this, 0);
  if (!choice.action || !labels_.add(choice.action.caption, id)) return false;
  lv_obj_set_flex_grow(choice.action.button, 1);
  choice.mark = ui::create_selection_mark(choice.action.button, theme);
  if (!choice.mark) return false;
  theme.apply_selection(choice.action.button);
  lv_obj_align(choice.action.caption, LV_ALIGN_CENTER, -6, 0);
  lv_obj_align(choice.mark, LV_ALIGN_RIGHT_MID, 0, 0);
  return true;
}

void AppearancePage::Choice::select(bool selected) const noexcept {
  if (selected) lv_obj_add_state(action.button, LV_STATE_CHECKED);
  else lv_obj_clear_state(action.button, LV_STATE_CHECKED);
  ui::set_selection_mark(mark, selected);
}

void AppearancePage::on_theme(lv_event_t *event) {
  const auto &page = *static_cast<AppearancePage *>(lv_event_get_user_data(event));
  const auto &context = *page.context_;
  const auto id = lv_event_get_target(event) == page.dark_.action.button ? ui::kDarkTheme : ui::kLightTheme;
  context.set_theme(context.app, id);
}

void AppearancePage::on_locale(lv_event_t *event) {
  const auto &page = *static_cast<AppearancePage *>(lv_event_get_user_data(event));
  const auto &context = *page.context_;
  const auto locale = lv_event_get_target(event) == page.korean_.action.button ? i18n::Locale::ko_kr
                                                                            : i18n::Locale::en_us;
  context.set_locale(context.app, locale);
}

void AppearancePage::set_locale(i18n::Locale locale) noexcept {
  labels_.refresh(locale);
  english_.select(locale == i18n::Locale::en_us);
  korean_.select(locale == i18n::Locale::ko_kr);
}

void AppearancePage::theme_changed() noexcept {
  const auto id = context_->theme.theme_id();
  light_.select(id == ui::kLightTheme);
  dark_.select(id == ui::kDarkTheme);
}

}  // namespace hmi::apps::go
