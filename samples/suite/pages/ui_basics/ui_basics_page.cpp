#include "ui_basics_page.hpp"

#include "hmi/ui/layout.hpp"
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

using namespace hmi::ui;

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
  root_ = create_panel(parent, *theme_, PanelRole::plain,
                       {lv_pct(100), lv_pct(100), 0, 14, LV_FLEX_FLOW_ROW});
  PanelLayout column{lv_pct(46), lv_pct(100), 18, 12};
  column.scroll = true;
  auto *controls = create_panel(root_, *theme_, PanelRole::card, column);
  column.width = 0;
  column.grow = 1;
  auto *list = create_panel(root_, *theme_, PanelRole::surface, column);
  if (!controls || !list || !mount_controls(controls) || !mount_list(list)) return false;
  set_locale(locale_);
  return true;
}

void UiBasicsPage::set_locale(Locale locale) {
  locale_ = locale;
  captions_.refresh(locale_);
  render_counts();
  if (feedback_id_ != TextId::count) suite_text::label(feedback_, locale_, feedback_id_);
  toast_.set_text(suite_text::resolve(locale_, TextId::ui_basics_status_toast_shown));
  dialog_.set_text(suite_text::resolve(locale_, TextId::ui_basics_dialog_title),
                   suite_text::resolve(locale_, TextId::ui_basics_dialog_body),
                   suite_text::resolve(locale_, TextId::ui_basics_dialog_cancel),
                   suite_text::resolve(locale_, TextId::ui_basics_dialog_confirm));
}

bool UiBasicsPage::mount_controls(lv_obj_t *parent) {
  if (!captions_.add(create_label(parent, "", *theme_, TextRole::kTitle),
                     TextId::ui_basics_controls_title)) return false;
  auto *status = create_panel(parent, *theme_, PanelRole::tonal, {lv_pct(100), 84, 14, 6});
  counts_ = create_label(status, "", *theme_, TextRole::kOnTonal);
  feedback_ = create_label(status, "", *theme_, TextRole::kOnTonal);
  const PanelLayout actions{lv_pct(100), 52, 0, 10, LV_FLEX_FLOW_ROW};
  auto *inputs = create_panel(parent, *theme_, PanelRole::plain, actions);
  auto *overlays = create_panel(parent, *theme_, PanelRole::plain, actions);
  const auto add = [&](lv_obj_t* row, TextId id, ButtonVariant variant, lv_event_code_t event,
                       lv_event_cb_t callback) {
    const auto action = create_action(row, *theme_, {""}, variant, callback, this, 0, 52, event);
    if (!action || !captions_.add(action.caption, id)) return false;
    lv_obj_set_flex_grow(action.button, 1);
    return true;
  };
  if (!add(inputs, TextId::ui_basics_action_press, ButtonVariant::kPrimary, LV_EVENT_SHORT_CLICKED, on_press) ||
      !add(inputs, TextId::ui_basics_action_hold, ButtonVariant::kSecondary, LV_EVENT_LONG_PRESSED, on_hold) ||
      !add(overlays, TextId::ui_basics_action_show_toast, ButtonVariant::kTonal, LV_EVENT_CLICKED, on_toast) ||
      !add(overlays, TextId::ui_basics_action_open_dialog, ButtonVariant::kTonal, LV_EVENT_CLICKED, on_dialog)) {
    return false;
  }
  return counts_ && feedback_;
}

bool UiBasicsPage::mount_list(lv_obj_t *parent) {
  if (!captions_.add(create_label(parent, "", *theme_, TextRole::kTitle),
                     TextId::ui_basics_list_title)) return false;
  constexpr TextId items[] = {
      TextId::ui_basics_list_item_alpha, TextId::ui_basics_list_item_bravo,
      TextId::ui_basics_list_item_charlie, TextId::ui_basics_list_item_delta,
      TextId::ui_basics_list_item_echo, TextId::ui_basics_list_item_foxtrot,
      TextId::ui_basics_list_item_golf, TextId::ui_basics_list_item_hotel,
      TextId::ui_basics_list_item_india, TextId::ui_basics_list_item_juliett,
  };
  const PanelLayout item{lv_pct(100), 64, 16, 0, LV_FLEX_FLOW_ROW,
                         LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER};
  for (TextId id : items) {
    auto *row = create_panel(parent, *theme_, PanelRole::list_item, item);
    if (!captions_.add(create_label(row, "", *theme_, TextRole::kBody), id)) return false;
  }
  return true;
}

void UiBasicsPage::render_counts() {
  const hmi::i18n::FormatArgument arguments[] = {
      hmi::i18n::FormatArgument::number("press", press_count_),
      hmi::i18n::FormatArgument::number("hold", long_press_count_)};
  char value[96]{};
  const auto result = hmi::i18n::format_to(
      generated::text(locale_, TextId::ui_basics_counts), arguments, 2, value, sizeof(value));
  if (result.status == hmi::i18n::FormatStatus::ok) {
    lv_obj_set_style_text_font(counts_, generated::fixed_font(generated::typography(TextId::ui_basics_counts)), 0);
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
  if (toast_.show(root_, *theme_, suite_text::resolve(locale_, TextId::ui_basics_status_toast_shown),
                  1200, on_toast_timeout, this)) {
    feedback_id_ = TextId::count;
    lv_label_set_text_static(feedback_, "");
  }
}

void UiBasicsPage::on_toast(lv_event_t *event) {
  static_cast<UiBasicsPage *>(lv_event_get_user_data(event))->show_toast();
}

void UiBasicsPage::on_toast_timeout(void *context) noexcept {
  auto &page = *static_cast<UiBasicsPage *>(context);
  page.feedback_id_ = TextId::ui_basics_status_toast_expired;
  suite_text::label(page.feedback_, page.locale_, page.feedback_id_);
}

void UiBasicsPage::open_dialog() {
  if (dialog_) {
    return;
  }
  toast_.dismiss();
  dialog_ = hmi::ui::show_confirmation(root_, *theme_, {
      suite_text::resolve(locale_, TextId::ui_basics_dialog_title),
      suite_text::resolve(locale_, TextId::ui_basics_dialog_body),
      suite_text::resolve(locale_, TextId::ui_basics_dialog_cancel),
      suite_text::resolve(locale_, TextId::ui_basics_dialog_confirm),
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
  page.feedback_id_ = confirmed ? TextId::ui_basics_status_dialog_confirmed
                                : TextId::ui_basics_status_dialog_cancelled;
  suite_text::label(page.feedback_, page.locale_, page.feedback_id_);
  page.dialog_.close();
}

}  // namespace hmi::samples::suite
