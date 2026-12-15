#include "pages/interfaces_info/interfaces_info_page.hpp"

#include "hmi/ui/components.hpp"
#include "i18n/catalog.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;
using hmi::ui::TextRole;
using hmi::ui::UiTheme;

void configure_column(lv_obj_t* object, lv_coord_t gap) {
  lv_obj_set_flex_flow(object, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(object, gap, 0);
  lv_obj_set_width(object, lv_pct(100));
}

lv_obj_t* make_scroll_view(lv_obj_t* parent, UiTheme& theme, const lv_coord_t gap) {
  auto* view = lv_obj_create(parent);
  lv_obj_remove_style_all(view);
  theme.apply_transparent(view);
  configure_column(view, gap);
  lv_obj_set_height(view, lv_pct(100));
  lv_obj_set_style_pad_right(view, 8, 0);
  lv_obj_set_scroll_dir(view, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(view, LV_SCROLLBAR_MODE_AUTO);
  return view;
}

lv_obj_t* make_text(lv_obj_t* parent, UiTheme& theme, TextRole role) {
  auto* label = lv_label_create(parent);
  theme.apply_label(label, role);
  hmi::ui::configure_multiline(label, lv_pct(100), LV_SIZE_CONTENT, 6, LV_TEXT_ALIGN_LEFT);
  return label;
}

lv_obj_t* make_detail_card(lv_obj_t* parent, UiTheme& theme) {
  auto* card = lv_obj_create(parent);
  lv_obj_remove_style_all(card);
  theme.apply_card(card);
  configure_column(card, 10);
  lv_obj_set_height(card, LV_SIZE_CONTENT);
  lv_obj_set_style_pad_all(card, 20, 0);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  return card;
}

}  // namespace

InterfacesInfoPage::~InterfacesInfoPage() {
  if (root_) {
    lv_obj_del(root_);
  }
}

bool InterfacesInfoPage::mount(lv_obj_t* parent, const PageContext& context) {
  if (root_ || !parent || !context.theme) {
    return false;
  }
  auto& theme = *context.theme;
  model_.set_board(context.board_id);
  root_ = lv_obj_create(parent);
  lv_obj_remove_style_all(root_);
  lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);

  list_ = make_scroll_view(root_, theme, 10);
  introduction_ = make_text(list_, theme, TextRole::kMuted);
  auto* buttons = lv_obj_create(list_);
  lv_obj_remove_style_all(buttons);
  theme.apply_transparent(buttons);
  configure_column(buttons, 8);
  lv_obj_set_height(buttons, LV_SIZE_CONTENT);
  lv_obj_clear_flag(buttons, LV_OBJ_FLAG_SCROLLABLE);
  for (std::size_t index = 0; index < model_.topic_count(); ++index) {
    auto* button = lv_btn_create(buttons);
    lv_obj_remove_style_all(button);
    // 스크롤 중 바탕 위에 행 전체를 다시 채우지 않도록 구분선만 그린다.
    // 눌린 항목의 배경과 테마 색은 공통 버튼 스타일을 사용한다.
    theme.apply_button(button, hmi::ui::ButtonVariant::kGhost);
    lv_obj_set_style_radius(button, 0, 0);
    lv_obj_set_style_border_side(button, LV_BORDER_SIDE_BOTTOM, 0);
    configure_column(button, 3);
    lv_obj_set_height(button, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(button, 16, 0);
    lv_obj_set_style_pad_ver(button, 10, 0);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(button, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_add_event_cb(button, on_topic, LV_EVENT_CLICKED, this);
    rows_[index] = {make_text(button, theme, TextRole::kTitle),
           make_text(button, theme, TextRole::kMuted)};
  }

  detail_ = make_scroll_view(root_, theme, 14);
  detail_title_ = make_text(detail_, theme, TextRole::kTitle);
  auto* connection_card = make_detail_card(detail_, theme);
  connection_ = {make_text(connection_card, theme, TextRole::kTitle),
                 make_text(connection_card, theme, TextRole::kBody)};
  auto* usage_card = make_detail_card(detail_, theme);
  usage_ = {make_text(usage_card, theme, TextRole::kTitle),
            make_text(usage_card, theme, TextRole::kBody)};
  lv_obj_add_flag(detail_, LV_OBJ_FLAG_HIDDEN);
  set_locale(context.locale);
  return true;
}

void InterfacesInfoPage::set_locale(const hmi::i18n::Locale locale) {
  locale_ = locale;
  suite_text::label(introduction_, locale_, model_.intro());
  suite_text::label(connection_.title, locale_, TextId::interfaces_connection);
  suite_text::label(usage_.title, locale_, TextId::interfaces_usage);
  for (std::size_t index = 0; index < model_.topic_count(); ++index) {
    const auto& topic = model_.topic(index);
    suite_text::label(rows_[index].title, locale_, topic.title);
    suite_text::label(rows_[index].body, locale_, topic.summary);
  }
  if (const auto* topic = model_.selected()) {
    refresh_detail(*topic);
  }
}

bool InterfacesInfoPage::handle_back() noexcept {
  if (!model_.back_to_list()) {
    return false;
  }
  lv_obj_add_flag(detail_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(list_, LV_OBJ_FLAG_HIDDEN);
  return true;
}

void InterfacesInfoPage::refresh_detail(const InterfaceTopic& topic) {
  suite_text::label(detail_title_, locale_, topic.title);
  suite_text::label(connection_.body, locale_, topic.connection);
  suite_text::label(usage_.body, locale_, topic.usage);
}

void InterfacesInfoPage::on_topic(lv_event_t* event) {
  auto& page = *static_cast<InterfacesInfoPage*>(lv_event_get_user_data(event));
  // 버튼 컨테이너의 자식 순서는 정적 항목과 같다. 목록을 보존해 뒤로 갈 때 스크롤을 복원한다.
  const auto index = lv_obj_get_index(lv_event_get_current_target(event));
  if (page.model_.open(index)) {
    page.refresh_detail(*page.model_.selected());
    lv_obj_add_flag(page.list_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(page.detail_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_scroll_to_y(page.detail_, 0, LV_ANIM_OFF);
  }
}

}  // namespace hmi::samples::suite
