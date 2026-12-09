#include "ui_basics_page.hpp"

#include "hmi/i18n/format.hpp"
#include "samples/suite/i18n/catalog.hpp"

namespace hmi::samples::suite {
namespace {

// 7인치판의 samples/suite/pages/ui_basics/ui_basics_page.cpp에서 버튼·목록·오버레이 사례를 가져왔다.
// 공통 Dashboard 셸이 헤더와 복귀를 맡고, 이 페이지는 내용과 타이머 수명만 관리한다.
using generated::TextId;
using hmi::i18n::Locale;

using hmi::ui::ButtonVariant;
using hmi::ui::TextRole;
using hmi::ui::UiTheme;

lv_obj_t *make_label(lv_obj_t *parent, UiTheme &theme, Locale locale, TextId id,
                     TextRole role = TextRole::kBody) {
  auto *label = lv_label_create(parent);
  theme.apply_label(label, role);
  suite_text::label(label, locale, id);
  return label;
}

lv_obj_t *make_panel(lv_obj_t *parent, UiTheme &theme) {
  auto *panel = lv_obj_create(parent);
  lv_obj_remove_style_all(panel);
  theme.apply_surface(panel);
  lv_obj_add_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_height(panel, lv_pct(100));
  lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scroll_dir(panel, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_pad_all(panel, 18, 0);
  lv_obj_set_style_pad_row(panel, 12, 0);
  return panel;
}

lv_obj_t *make_action_row(lv_obj_t *parent) {
  auto *row = lv_obj_create(parent);
  lv_obj_remove_style_all(row);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(row, lv_pct(100), 52);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, 10, 0);
  return row;
}

void add_action(lv_obj_t *parent, UiTheme &theme, Locale locale, TextId id,
                ButtonVariant variant, lv_event_code_t code, lv_event_cb_t callback,
                void *context) {
  auto *button = lv_btn_create(parent);
  lv_obj_remove_style_all(button);
  theme.apply_button(button, variant);
  lv_obj_set_height(button, lv_pct(100));
  lv_obj_set_flex_grow(button, 1);
  lv_obj_add_event_cb(button, callback, code, context);
  const auto role = variant == ButtonVariant::kPrimary ? TextRole::kInverse : TextRole::kBody;
  lv_obj_center(make_label(button, theme, locale, id, role));
}

hmi::ui::OverlayText overlay_text(Locale locale, TextId id) {
  return {generated::text(locale, id).data(), generated::fixed_font(generated::typography(id))};
}

}  // namespace

UiBasicsPage::~UiBasicsPage() {
  toast_.dismiss();
  dialog_.close();
  if (root_) {
    lv_obj_del(root_);
  }
}

bool UiBasicsPage::mount(lv_obj_t *parent, const PageContext &context) {
  locale_ = context.locale;
  theme_ = context.theme;
  root_ = lv_obj_create(parent);
  lv_obj_remove_style_all(root_);
  lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(root_, 14, 0);
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);

  auto *controls = make_panel(root_, *theme_);
  lv_obj_set_width(controls, lv_pct(46));
  mount_controls(controls);

  auto *list = make_panel(root_, *theme_);
  lv_obj_set_flex_grow(list, 1);
  mount_list(list);
  return true;
}

void UiBasicsPage::set_locale(Locale locale) {
  // 언어를 바꿔도 카운터와 목록의 스크롤 위치를 유지한다.
  auto *parent = lv_obj_get_parent(root_);
  auto scroll = lv_obj_get_scroll_y(lv_obj_get_child(root_, 1));
  toast_.dismiss();
  dialog_.close();
  lv_obj_del(root_);
  mount(parent, {locale, theme_});
  lv_obj_update_layout(root_);
  lv_obj_scroll_to_y(lv_obj_get_child(root_, 1), scroll, LV_ANIM_OFF);
}

void UiBasicsPage::mount_controls(lv_obj_t *parent) {
  make_label(parent, *theme_, locale_, TextId::ui_basics_controls_title, TextRole::kTitle);
  auto *input_row = make_action_row(parent);
  add_action(input_row, *theme_, locale_, TextId::ui_basics_action_press, ButtonVariant::kPrimary,
             LV_EVENT_SHORT_CLICKED, on_press, this);
  add_action(input_row, *theme_, locale_, TextId::ui_basics_action_hold, ButtonVariant::kSecondary,
             LV_EVENT_LONG_PRESSED, on_hold, this);

  auto *overlay_row = make_action_row(parent);
  add_action(overlay_row, *theme_, locale_, TextId::ui_basics_action_show_toast, ButtonVariant::kSecondary,
             LV_EVENT_CLICKED, on_toast, this);
  add_action(overlay_row, *theme_, locale_, TextId::ui_basics_action_open_dialog, ButtonVariant::kSecondary,
             LV_EVENT_CLICKED, on_dialog, this);

  auto *status = lv_obj_create(parent);
  lv_obj_remove_style_all(status);
  theme_->apply_status(status);
  lv_obj_clear_flag(status, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(status, lv_pct(100), 84);
  lv_obj_set_style_pad_all(status, 14, 0);
  lv_obj_set_style_pad_row(status, 6, 0);
  lv_obj_set_flex_flow(status, LV_FLEX_FLOW_COLUMN);
  counts_ = lv_label_create(status);
  theme_->apply_label(counts_, TextRole::kBody);
  feedback_ = lv_label_create(status);
  theme_->apply_label(feedback_, TextRole::kAccent);
  lv_label_set_text_static(feedback_, "");
  lv_obj_set_style_text_font(counts_,
      generated::fixed_font(generated::typography(TextId::ui_basics_counts)), 0);
  render_counts();
}

void UiBasicsPage::mount_list(lv_obj_t *parent) {
  make_label(parent, *theme_, locale_, TextId::ui_basics_list_title, TextRole::kTitle);
  constexpr TextId items[] = {
      TextId::ui_basics_list_item_alpha,
      TextId::ui_basics_list_item_bravo,
      TextId::ui_basics_list_item_charlie,
      TextId::ui_basics_list_item_delta,
      TextId::ui_basics_list_item_echo,
      TextId::ui_basics_list_item_foxtrot,
      TextId::ui_basics_list_item_golf,
      TextId::ui_basics_list_item_hotel,
      TextId::ui_basics_list_item_india,
      TextId::ui_basics_list_item_juliett,
  };
  for (TextId id : items) {
    auto *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    theme_->apply_list_item(row);
    lv_obj_set_size(row, lv_pct(100), 64);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(make_label(row, *theme_, locale_, id), LV_ALIGN_LEFT_MID, 16, 0);
  }
}

void UiBasicsPage::render_counts() {
  const hmi::i18n::FormatArgument arguments[] = {
      hmi::i18n::FormatArgument::number("press", press_count_),
      hmi::i18n::FormatArgument::number("hold", long_press_count_)};
  char value[96]{};
  const auto result = hmi::i18n::format_to(
      generated::text(locale_, TextId::ui_basics_counts), arguments, 2, value, sizeof(value));
  if (result.status == hmi::i18n::FormatStatus::ok) {
    lv_label_set_text(counts_, value);
  }
}

void UiBasicsPage::on_press(lv_event_t *event) {
  auto &page = *static_cast<UiBasicsPage *>(lv_event_get_user_data(event));
  ++page.press_count_;
  page.render_counts();
}

void UiBasicsPage::on_hold(lv_event_t *event) {
  auto &page = *static_cast<UiBasicsPage *>(lv_event_get_user_data(event));
  ++page.long_press_count_;
  page.render_counts();
}

void UiBasicsPage::show_toast() {
  if (toast_.show(root_, *theme_, overlay_text(locale_, TextId::ui_basics_status_toast_shown),
                  1200, on_toast_timeout, this)) {
    lv_label_set_text_static(feedback_, "");
  }
}

void UiBasicsPage::on_toast(lv_event_t *event) {
  static_cast<UiBasicsPage *>(lv_event_get_user_data(event))->show_toast();
}

void UiBasicsPage::on_toast_timeout(void *context) noexcept {
  auto &page = *static_cast<UiBasicsPage *>(context);
  suite_text::label(page.feedback_, page.locale_, TextId::ui_basics_status_toast_expired);
}

void UiBasicsPage::open_dialog() {
  if (dialog_) {
    return;
  }
  toast_.dismiss();
  dialog_ = hmi::ui::show_confirmation(root_, *theme_, {
      overlay_text(locale_, TextId::ui_basics_dialog_title),
      overlay_text(locale_, TextId::ui_basics_dialog_body),
      overlay_text(locale_, TextId::ui_basics_dialog_cancel),
      overlay_text(locale_, TextId::ui_basics_dialog_confirm),
      on_dialog_choice, on_dialog_choice, this});
}

void UiBasicsPage::on_dialog(lv_event_t *event) {
  static_cast<UiBasicsPage *>(lv_event_get_user_data(event))->open_dialog();
}

void UiBasicsPage::on_dialog_choice(lv_event_t *event) {
  // 공통 버튼은 레이아웃·삭제 이벤트도 전달하므로 실제 눌렀다 뗀 선택에만 반응한다.
  if (lv_event_get_code(event) != LV_EVENT_SHORT_CLICKED) {
    return;
  }
  auto &page = *static_cast<UiBasicsPage *>(lv_event_get_user_data(event));
  const bool confirmed = lv_event_get_current_target(event) == page.dialog_.confirm;
  suite_text::label(page.feedback_, page.locale_, confirmed
      ? TextId::ui_basics_status_dialog_confirmed : TextId::ui_basics_status_dialog_cancelled);
  page.dialog_.close();
}

}  // namespace hmi::samples::suite
